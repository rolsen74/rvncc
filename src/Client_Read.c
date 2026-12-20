
/*
** SPDX-License-Identifier: GPL-3.0-or-later
** Copyright (c) 2023-2024 Rene W. Olsen <renewolsen@gmail.com>
*/

// --

#include "rVNCc.h"
#include "RFB_Media.h"

#include <limits.h>
#ifdef HAVE_AMISSL
#include "RFB_TLS.h"
#endif

// --

static int myOpen_Net( struct Config *cfg, struct ClientNode *cn )
{
RFBSocket *ISocket;
int error;
int s;
int d;

	error = TRUE;

	cn->cn_Read_SocketBase = OpenLibrary( "bsdsocket.library", 4 );

	if ( cn->cn_Read_SocketBase == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error opening bsdsocket library v4" );
		goto bailout;
	}

	#ifdef __amigaos4__
	ISocket = (APTR)GetInterface ( cn->cn_Read_SocketBase, "main", 1, NULL );
#else
	ISocket = cn->cn_Read_SocketBase;
#endif

	if ( ISocket == NULL )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Error obtaining bsdsocket interface" );
		goto bailout;
	}

	cn->cn_Read_ISocket = ISocket;

	RFB_SOCKET(ISocket, SocketBaseTags, SBTM_SETVAL(SBTC_BREAKMASK), SIGBREAKF_CTRL_D|SIGBREAKF_CTRL_E,
		TAG_END
	);

	// --

	d = cn->cn_Send_DuplicateSendSocket;
	s = RFB_SOCKET(ISocket, ObtainSocket, d, AF_INET, SOCK_STREAM, 0 );

	if ( s == -1 )
	{
		Log_PrintF( cfg, LOGTYPE_Error, "Failed to obtain Socket (Sockets: %ld %ld)", s, d );
		goto bailout;
	}

	cn->cn_Send_DuplicateSendSocket = -1;
	cn->cn_Read_Socket = s;

	// --

	error = FALSE;

bailout:

	return( error );
}

// --

static void myClose_Net( struct Config *cfg UNUSED, struct ClientNode *cn )
{
RFBSocket *ISocket;

	ISocket = cn->cn_Read_ISocket;

	if ( cn->cn_Read_Socket != -1 )
	{
		RFB_SOCKET(ISocket, CloseSocket, cn->cn_Read_Socket );
		cn->cn_Read_Socket = -1;
	}

	if ( cn->cn_Read_ISocket )
	{
		#ifdef __amigaos4__
		DropInterface( (APTR) cn->cn_Read_ISocket );
#endif
		cn->cn_Read_ISocket = NULL;
	}

	if ( cn->cn_Read_SocketBase )
	{
		CloseLibrary( cn->cn_Read_SocketBase );
		cn->cn_Read_SocketBase = NULL;
	}
}

// --

static int myProcess_Init( struct Config *cfg, struct ClientNode *cn )
{
int retval;

	retval = FALSE;

	cn->cn_Read_Socket = -1;

	if ( myOpen_Net( cfg, cn ))
	{
		goto bailout;
	}

	retval = TRUE;

bailout:

	return( retval );
}

// --

static void myProcess_Free( struct Config *cfg, struct ClientNode *cn )
{
#ifdef HAVE_AMISSL
	RVNCTLSLeaveReader(cn->cn_TLS);
#endif
#ifdef __amigaos4__
	RVNCClientMediaCloseRead(cn);
#endif
	myClose_Net( cfg, cn );

}

// --

struct ReadContext
{
	struct Config *cfg;
	struct ClientNode *cn;
};

static bool read_wire(void *context, void *out, size_t length)
{
	struct ReadContext *source = context;
	return length == 0 || myNetRead(source->cfg, source->cn, out, length, MSG_WAITALL) == (int)length;
}

struct InflateInput
{
	RFBInput wire;
	z_stream *stream;
	uint32 remaining;
	uint8 compressed[4096];
	uint8 output[4096];
	size_t offset, available;
};

static bool inflate_chunk(struct InflateInput *in)
{
	z_stream *stream = in->stream;
	if (!stream->avail_in && in->remaining) {
		unsigned int size = MIN(in->remaining, sizeof(in->compressed));
		if (!in->wire.read(in->wire.context, in->compressed, size))
			return false;
		stream->next_in = in->compressed;
		stream->avail_in = size;
		in->remaining -= size;
	}

	unsigned int before = stream->avail_in;
	stream->next_out = in->output;
	stream->avail_out = sizeof(in->output);
	int status = Inflate(stream, Z_SYNC_FLUSH);
	in->offset = 0;
	in->available = sizeof(in->output) - stream->avail_out;
	return (status == Z_OK || status == Z_BUF_ERROR) &&
		(in->available || stream->avail_in < before);
}

static bool read_inflated(void *context, void *out, size_t length)
{
	struct InflateInput *in = context;
	uint8 *dst = out;
	while (length) {
		if (in->offset == in->available) {
			if (!inflate_chunk(in))
				return false;
			continue;
		}
		size_t n = MIN(length, in->available - in->offset);
		memcpy(dst, in->output + in->offset, n);
		in->offset += n;
		length -= n;
		dst += n;
	}
	return true;
}

static bool finish_inflate(struct InflateInput *in, bool ok)
{
	ok = ok && in->offset == in->available;
	while (ok && (in->remaining || in->stream->avail_in))
		ok = inflate_chunk(in) && in->available == 0;
	if (ok && inflate_chunk(in))
		ok = false;
	free(in);
	return ok;
}

static bool read_compressed(RFBInput wire, struct ClientNode *cn, RFBPixels dst, bool zrle)
{
	uint8 length[4];
	if (!(zrle ? cn->cn_ZRLE : cn->cn_Zlib) || !wire.read(wire.context, length, sizeof(length)))
		return false;
	struct InflateInput *in = calloc(1, sizeof(*in));
	if (!in)
		return false;
	in->wire = wire;
	in->stream = zrle ? &cn->cn_ZRLEInflate : &cn->cn_ZlibInflate;
	in->remaining = RFBGet32(length);
	RFBInput decoded = {read_inflated, in};

	bool ok = zrle ? RFBReadTileRLE(decoded, dst, true) : RFBReadRaw(decoded, dst);
	return finish_inflate(in, ok);
}

static bool tight_length(RFBInput wire, uint32 *length)
{
	uint8 part;
	if (!wire.read(wire.context, &part, 1))
		return false;
	*length = part & 127;
	if (!(part & 128))
		return true;
	if (!wire.read(wire.context, &part, 1))
		return false;
	*length |= (uint32)(part & 127) << 7;
	if (!(part & 128))
		return true;
	if (!wire.read(wire.context, &part, 1))
		return false;
	*length |= (uint32)part << 14;
	return true;
}

static bool tight_pixel(RFBInput wire, bool indexed, uint32_t *pixel)
{
	uint8 color[4] = {0};
	unsigned int size = indexed ? 1 : 3;
	if (!wire.read(wire.context, color + 4 - size, size))
		return false;
	*pixel = RFBGet32(color);
	return true;
}

static bool read_tight(RFBInput wire, struct ClientNode *cn, RFBPixels dst, bool png)
{
	uint8 control;
	if (dst.width > 2048 || !wire.read(wire.context, &control, 1))
		return false;
	for (unsigned int i = 0; i < 4; ++i) {
		if ((control & (1U << i)) && cn->cn_TightStream[i] &&
		    InflateReset(&cn->cn_TightInflate[i]) != Z_OK)
			return false;
	}
	unsigned int mode = control >> 4;
	if (mode == 8) {
		uint32_t pixel;
		if (!tight_pixel(wire, dst.indexed, &pixel))
			return false;
		for (unsigned int y = 0; y < dst.height; ++y)
			for (unsigned int x = 0; x < dst.width; ++x)
				dst.pixels[(size_t)y * dst.stride + x] = pixel;
		return true;
	}
	if (mode == 9 || (png && mode == 10)) {
		uint32 length;
		if (dst.indexed || !tight_length(wire, &length) || !length)
			return false;
		uint8 *data = malloc(length);
		if (!data)
			return false;
		bool ok = false;
		if (wire.read(wire.context, data, length)) {
#ifdef HAVE_JPEG
			if (mode == 9)
				ok = RFBReadJPEG(data, length, dst);
#endif
#ifdef HAVE_PNG
			if (mode == 10)
				ok = RFBReadPNG(data, length, dst);
#endif
		}
		free(data);
		return ok;
	}
	bool raw = !png && (mode == 10 || mode == 14);
	if (mode > 7 && !raw)
		return false;

	uint8 filter = 0;
	if ((mode & 4) && !wire.read(wire.context, &filter, 1))
		return false;
	if (filter > 2 || (filter == 2 && dst.indexed))
		return false;

	uint32_t palette[256];
	unsigned int colors = 0;
	unsigned int row = dst.width * (dst.indexed ? 1 : 3);
	if (filter == 1) {
		uint8 count;
		if (!wire.read(wire.context, &count, 1) || !count)
			return false;
		colors = (unsigned int)count + 1;
		for (unsigned int i = 0; i < colors; ++i)
			if (!tight_pixel(wire, dst.indexed, &palette[i]))
				return false;
		row = colors == 2 ? (dst.width + 7) / 8 : dst.width;
	}
	if ((size_t)row * dst.height < 12)
		return RFBReadTightPixels(wire, dst, filter, palette, colors);

	uint32 length;
	if (!tight_length(wire, &length) || !length)
		return false;
	if (raw)
		return length == (size_t)row * dst.height &&
			RFBReadTightPixels(wire, dst, filter, palette, colors);
	if (!RFBZLibAvailable())
		return false;
	unsigned int stream = mode & 3;
	if (!cn->cn_TightStream[stream]) {
		if (InflateInit(&cn->cn_TightInflate[stream]) != Z_OK)
			return false;
		cn->cn_TightStream[stream] = true;
	}
	struct InflateInput *in = calloc(1, sizeof(*in));
	if (!in)
		return false;
	in->wire = wire;
	in->stream = &cn->cn_TightInflate[stream];
	in->remaining = length;
	RFBInput decoded = {read_inflated, in};
	return finish_inflate(in, RFBReadTightPixels(decoded, dst, filter, palette, colors));
}

bool RFBResizeFramebuffer(struct ClientNode *cn, unsigned int width, unsigned int height)
{
	// The CyberGraphX blit takes a 16-bit pitch and signed source coordinates.
	const size_t maxPixels = 32U * 1024 * 1024 / sizeof(uint32);
	if (!width || !height || width > UINT16_MAX / sizeof(uint32) ||
	    height > INT16_MAX || width > maxPixels / height)
		return false;

	size_t size = (size_t)width * height * sizeof(uint32);
	uint8 *memory = RFBAllocShared(size, true);
	if (!memory)
		return false;

	uint8 *indices = NULL;
	if (cn->cn_Indexed) {
		indices = RFBAllocShared(size / 4, true);
		if (!indices) {
			FreeVec(memory);
			return false;
		}
	}

	ObtainSemaphore(&cn->cn_Sema);
	uint8 *old = cn->cn_GfxMemory;
	uint8 *old_indices = cn->cn_GfxIndices;
	if (old) {
		size_t copy = MIN(width, (unsigned int)cn->cn_GfxWidth);
		unsigned int rows = MIN(height, (unsigned int)cn->cn_GfxHeight);
		for (unsigned int row = 0; row < rows; ++row) {
			size_t dest = (size_t)row * width;
			size_t src = (size_t)row * cn->cn_GfxWidth;
			memcpy(memory + dest * 4, old + src * 4, copy * 4);
			if (indices && old_indices)
				memcpy(indices + dest, old_indices + src, copy);
		}
	}
	cn->cn_GfxMemory = memory;
	cn->cn_GfxIndices = indices;
	cn->cn_GfxWidth = width;
	cn->cn_GfxHeight = height;
	ReleaseSemaphore(&cn->cn_Sema);
	if (old)
		FreeVec(old);
	if (old_indices)
		FreeVec(old_indices);
	return true;
}

static bool read_cursor(RFBInput in, struct ClientNode *cn, unsigned int x, unsigned int y,
			unsigned int w, unsigned int h)
{
	// A zero-sized rectangle hides the cursor.
	uint32_t *pixels = NULL;
	uint8 *indices = NULL;
	if (w && h) {
		if (x >= w || y >= h || w > 1024 || h > 1024)
			return false;
		pixels = RFBAllocShared((size_t)w * h * sizeof(*pixels), false);
		if (cn->cn_Indexed)
			indices = RFBAllocShared((size_t)w * h, false);
		uint8 *mask = malloc((w + 7) / 8);
		if (!pixels || !mask || (cn->cn_Indexed && !indices) ||
		    !RFBReadRaw(in, (RFBPixels){pixels, w, w, h, cn->cn_Indexed})) {
			free(mask);
			FreeVec(pixels);
			FreeVec(indices);
			return false;
		}
		for (unsigned int row = 0; row < h; ++row) {
			if (!in.read(in.context, mask, (w + 7) / 8)) {
				free(mask);
				FreeVec(pixels);
				FreeVec(indices);
				return false;
			}
			for (unsigned int col = 0; col < w; ++col) {
				size_t slot = (size_t)row * w + col;
				uint32_t *pixel = pixels + slot;
				if (indices) {
					indices[slot] = *pixel;
					*pixel = cn->cn_ColorMap[indices[slot]];
				}
				*pixel = mask[col / 8] & (0x80 >> (col % 8)) ? *pixel | 0xff000000U : 0;
			}
		}
		free(mask);
	}
	ObtainSemaphore(&cn->cn_Sema);
	FreeVec(cn->cn_CursorPixels);
	FreeVec(cn->cn_CursorIndices);
	cn->cn_CursorPixels = pixels;
	cn->cn_CursorIndices = indices;
	cn->cn_CursorWidth = pixels ? w : 0;
	cn->cn_CursorHeight = pixels ? h : 0;
	cn->cn_CursorX = x;
	cn->cn_CursorY = y;
	cn->cn_CursorVersion++;
	ReleaseSemaphore(&cn->cn_Sema);
	return true;
}

static bool copy_rectangle(RFBInput in, struct ClientNode *cn, unsigned int x, unsigned int y,
			   unsigned int width, unsigned int height)
{
	uint8 source[4];
	if (!in.read(in.context, source, sizeof(source)))
		return false;
	unsigned int sx = RFBGet16(source), sy = RFBGet16(source + 2);
	if (sx + width > (unsigned int)cn->cn_GfxWidth || sy + height > (unsigned int)cn->cn_GfxHeight)
		return false;

	ObtainSemaphore(&cn->cn_Sema);
	size_t stride = cn->cn_GfxWidth;
	uint32_t *fb = (APTR)cn->cn_GfxMemory;
	for (unsigned int i = 0; i < height; ++i) {
		unsigned int row = y > sy ? height - 1 - i : i;
		size_t dest = (y + row) * stride + x;
		size_t src = (sy + row) * stride + sx;
		memmove(fb + dest, fb + src, width * sizeof(*fb));
		if (cn->cn_GfxIndices)
			memmove(cn->cn_GfxIndices + dest, cn->cn_GfxIndices + src, width);
	}
	ReleaseSemaphore(&cn->cn_Sema);
	return true;
}

static bool read_pixels(RFBInput in, struct ClientNode *cn, unsigned int x, unsigned int y,
			unsigned int w, unsigned int h, int32 encoding)
{
	if (encoding == RFB_COPYRECT)
		return copy_rectangle(in, cn, x, y, w, h);
	RFBPixels dst = {malloc((size_t)w * h * 4), w, w, h, cn->cn_Indexed};
	if (!dst.pixels)
		return false;
	bool ok;
	switch (encoding) {
		case RFB_RAW: ok = RFBReadRaw(in, dst); break;
		case RFB_RRE: ok = RFBReadRRE(in, dst); break;
		case RFB_CORRE: ok = RFBReadCoRRE(in, dst); break;
		case RFB_HEXTILE: ok = RFBReadHextile(in, dst); break;
		case RFB_TRLE: ok = RFBReadTileRLE(in, dst, false); break;
		case RFB_TIGHT: ok = read_tight(in, cn, dst, false); break;
		case RFB_TIGHT_PNG: ok = read_tight(in, cn, dst, true); break;
		case RFB_ZLIB: ok = read_compressed(in, cn, dst, false); break;
		case RFB_ZRLE: ok = read_compressed(in, cn, dst, true); break;
		default: ok = false; break;
	}
	if (ok) {
		ObtainSemaphore(&cn->cn_Sema);
		uint32_t *fb = (APTR)cn->cn_GfxMemory;
		for (unsigned int row = 0; row < h; ++row) {
			size_t dest = (size_t)(row + y) * cn->cn_GfxWidth + x;
			const uint32_t *src = dst.pixels + (size_t)row * w;
			if (cn->cn_GfxIndices) {
				for (unsigned int col = 0; col < w; ++col) {
					cn->cn_GfxIndices[dest + col] = src[col];
					fb[dest + col] = cn->cn_ColorMap[src[col]];
				}
			} else {
				memcpy(fb + dest, src, w * 4);
			}
		}
		ReleaseSemaphore(&cn->cn_Sema);
	}
	free(dst.pixels);
	return ok;
}

static bool read_desktop_layout(RFBInput in, struct ClientNode *cn,
	unsigned int status, unsigned int width, unsigned int height)
{
	uint8 header[4], screen[16];
	if (!in.read(in.context, header, sizeof(header)))
		return false;
	for (unsigned int i = 0; i < header[0]; ++i) {
		if (!in.read(in.context, screen, sizeof(screen)))
			return false;
	}
	if (status)
		return true;
	if (!header[0] || !width || !height)
		return false;
	// Some servers send the current layout before replying with pixels.
	return (width == (unsigned int)cn->cn_GfxWidth && height == (unsigned int)cn->cn_GfxHeight) ||
		RFBResizeFramebuffer(cn, width, height);
}

static bool framebuffer_update(struct ClientNode *cn, RFBInput in)
{
	uint8 header[3], rect[12];
	if (!in.read(in.context, header, sizeof(header)))
		return false;
	unsigned int count = RFBGet16(header + 1);
	bool refresh = false;
	bool full = false;
	for (unsigned int i = 0; i < count; ++i) {
		if (!in.read(in.context, rect, sizeof(rect)))
			return false;
		unsigned int x = RFBGet16(rect), y = RFBGet16(rect + 2);
		unsigned int w = RFBGet16(rect + 4), h = RFBGet16(rect + 6);
		int32 encoding = (int32)RFBGet32(rect + 8);
		if (encoding == RFB_LAST_RECT)
			break;
		switch (encoding) {
#ifdef __amigaos4__
			case RVNC_MEDIA_ENCODING:
				if (x || y || w || h || !RVNCClientMediaOffer(cn, in))
					return false;
				break;
#endif
			case RFB_EXT_DESKTOP_SIZE:
				if (!read_desktop_layout(in, cn, y, w, h))
					return false;
				break;
			case RFB_DESKTOP_SIZE:
				if (!RFBResizeFramebuffer(cn, w, h))
					return false;
				full = true;
				break;
			case RFB_CURSOR:
				if (!read_cursor(in, cn, x, y, w, h))
					return false;
				break;
			default:
				if (!w || !h || x + w > (unsigned int)cn->cn_GfxWidth ||
				    y + h > (unsigned int)cn->cn_GfxHeight ||
				    !read_pixels(in, cn, x, y, w, h, encoding)) {
					RFBSetSessionError(cn, "Invalid framebuffer rectangle (encoding %ld).", (long)encoding);
					return false;
				}
				break;
		}
		refresh = true;
	}
	if (refresh)
		RFBNotifyRefresh(cn);
	ObtainSemaphore(&cn->cn_Sema);
	cn->cn_FullUpdate |= full;
	cn->cn_GotUpdate = TRUE;
	ReleaseSemaphore(&cn->cn_Sema);
	return true;
}

static bool discard(RFBInput in, uint32 length)
{
	uint8 data[512];
	while (length) {
		unsigned int n = MIN(length, sizeof(data));
		if (!in.read(in.context, data, n))
			return false;
		length -= n;
	}
	return true;
}

static bool read_color_map(RFBInput in, struct ClientNode *cn)
{
	uint8 header[5], data[6];
	if (!in.read(in.context, header, sizeof(header)))
		return false;

	unsigned int first = RFBGet16(header + 1), count = RFBGet16(header + 3);
	if (!cn->cn_Indexed)
		return discard(in, count * 6);
	if (first + count > 256)
		return false;

	for (unsigned int i = 0; i < count; ++i) {
		if (!in.read(in.context, data, sizeof(data)))
			return false;
		unsigned int r = (RFBGet16(data) + 128) / 257;
		unsigned int g = (RFBGet16(data + 2) + 128) / 257;
		unsigned int b = (RFBGet16(data + 4) + 128) / 257;
		cn->cn_ColorMap[first + i] = (r << 16) | (g << 8) | b;
	}

	ObtainSemaphore(&cn->cn_Sema);
	uint32_t *fb = (APTR)cn->cn_GfxMemory;
	size_t size = (size_t)cn->cn_GfxWidth * cn->cn_GfxHeight;
	for (size_t i = 0; i < size; ++i)
		fb[i] = cn->cn_ColorMap[cn->cn_GfxIndices[i]];
	if (cn->cn_CursorIndices) {
		size = (size_t)cn->cn_CursorWidth * cn->cn_CursorHeight;
		for (size_t i = 0; i < size; ++i)
			if (cn->cn_CursorPixels[i] & 0xff000000U)
				cn->cn_CursorPixels[i] = 0xff000000U | cn->cn_ColorMap[cn->cn_CursorIndices[i]];
		++cn->cn_CursorVersion;
	}
	ReleaseSemaphore(&cn->cn_Sema);
	RFBNotifyRefresh(cn);
	return true;
}

static int myHandleServerMessage(struct Config *cfg, struct ClientNode *cn)
{
	RFBStartReceiveDeadline(cn, RFB_MESSAGE_IDLE_SECONDS);
	struct ReadContext context = {cfg, cn};
	RFBInput in = {read_wire, &context};
	uint8 type;
	if (!in.read(in.context, &type, 1))
		return TRUE;

	bool ok;
	switch (type) {
		case 0: ok = framebuffer_update(cn, in); break;
		case 1: ok = read_color_map(in, cn); break;
		case 2:
			DisplayBeep(NULL);
			return FALSE;
		case 3: ok = RFBReceiveClipboard(cn, in); break;
#ifdef __amigaos4__
		case 7: ok = RVNCUltraFileRead(cn, in); break;
		case RVNC_MEDIA_MESSAGE: ok = RVNCClientMediaRead(cfg, cn, in); break;
#endif
		default:
			RFBSetSessionError(cn, "Unsupported server message %u.", type);
			return TRUE;
	}
	if (!ok)
		RFBSetSessionError(cn, "Invalid server message %u.", type);
	return !ok;
}

static void myProcess_Main(struct Config *cfg, struct ClientNode *cn)
{
	RFBSocket *socket = cn->cn_Read_ISocket;
	cn->cn_Read_Running = TRUE;

	while (cn->cn_Read_Running && !cn->cn_Read_Stop) {
		if (cn->cn_Read_Idle) {
			Delay(2);
			continue;
		}

		fd_set readfd;
		FD_ZERO(&readfd);
		FD_SET(cn->cn_Read_Socket, &readfd);
		ULONG signal = SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E;
		APTR timeout = NULL;
#ifdef __amigaos4__
		RFBSocketTimeval audioTimeout = {0, 10000};
		if (RVNCClientMediaPump(cfg, cn))
			timeout = &audioTimeout;
#endif
		int ready;
#ifdef HAVE_AMISSL
		if (cn->cn_TLS && RVNCTLSPending(cn->cn_TLS))
			ready = 1;
		else
#endif
			ready = RFB_SOCKET(socket, WaitSelect, cn->cn_Read_Socket + 1, &readfd, NULL, NULL,
				timeout, &signal);
		if (cn->cn_Read_Stop)
			break;
		if (ready < 0) {
			RFBSetSessionError(cn, "Socket wait failed (%d).", RFB_SOCKET_ERROR(socket));
			break;
		}
		if (ready && FD_ISSET(cn->cn_Read_Socket, &readfd) && myHandleServerMessage(cfg, cn))
			break;
	}

	ObtainSemaphore(&cn->cn_Sema);
	cn->cn_Send_Running = FALSE;
	ReleaseSemaphore(&cn->cn_Sema);
}

// --

static void myClientProcess(void)
{
	struct Task *self = FindTask(NULL);
	struct StartMessage *start = RFBGetWorkerStart(self);
	struct Config *cfg = start->Config;
	struct ClientNode *cn = start->Client;
	bool started = myProcess_Init(cfg, cn);
	if (started) {
		cn->cn_Read_TaskAdr = self;
		cn->cn_Read_Status = PROCESS_Running;
		RFBReplyWorkerStart(start, true);
		myProcess_Main(cfg, cn);
	}

	Forbid();
	cn->cn_Read_Status = PROCESS_Stopping;
	cn->cn_Read_TaskAdr = NULL;
	Permit();

	myProcess_Free(cfg, cn);

	Forbid();
	cn->cn_Read_Status = PROCESS_Stopped;
	if (!started)
		RFBReplyWorkerStart(start, false);
	Permit();
}

int myStart_Client_Read(struct Config *cfg, struct ClientNode *cn)
{
	return RFBStartWorker(cfg, cn, &cn->cn_Read_Status, &cn->cn_Read_Stop,
		"Client Read Process", myClientProcess);
}

void myStop_Client_Read(struct Config *cfg UNUSED, struct ClientNode *cn)
{
	RFBStopWorker(&cn->cn_Read_Status, &cn->cn_Read_TaskAdr, &cn->cn_Read_Stop);
}

// --
