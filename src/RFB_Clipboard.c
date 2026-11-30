/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "rVNCc.h"
#include <libraries/iffparse.h>

#define ID_FTXT MAKE_ID('F','T','X','T')
#define ID_CHRS MAKE_ID('C','H','R','S')

static struct IFFHandle *open_clipboard(struct ClipboardHandle **clip, int mode)
{
	if (!IIFFParse)
		return NULL;
	struct IFFHandle *iff = AllocIFF();
	if (!iff)
		return NULL;

	*clip = OpenClipboard(0);
	if (*clip) {
		iff->iff_Stream = (ULONG)*clip;
		InitIFFasClip(iff);
		if (OpenIFF(iff, mode) == 0)
			return iff;
		CloseClipboard(*clip);
	}
	FreeIFF(iff);
	return NULL;
}

static void close_clipboard(struct IFFHandle *iff, struct ClipboardHandle *clip)
{
	CloseIFF(iff);
	CloseClipboard(clip);
	FreeIFF(iff);
}

void RFBWriteClipboard(const char *text, uint32 length)
{
	struct ClipboardHandle *clip;
	struct IFFHandle *iff = open_clipboard(&clip, IFFF_WRITE);
	if (!iff)
		return;

	if (PushChunk(iff, ID_FTXT, ID_FORM, IFFSIZE_UNKNOWN) == 0 &&
	    PushChunk(iff, 0, ID_CHRS, length) == 0 &&
	    (!length || WriteChunkBytes(iff, text, length) == (int32)length)) {
		if (PopChunk(iff) == 0)
			PopChunk(iff);
	}
	close_clipboard(iff, clip);
}

char *RFBReadClipboard(uint32 *length)
{
	struct ClipboardHandle *clip;
	struct IFFHandle *iff = open_clipboard(&clip, IFFF_READ);
	if (!iff)
		return NULL;

	char *text = NULL;
	uint32 total = 0;
	int32 status = StopChunk(iff, ID_FTXT, ID_CHRS);
	while (status == 0 && (status = ParseIFF(iff, IFFPARSE_SCAN)) == 0) {
		const struct ContextNode *chunk = CurrentChunk(iff);
		if (!chunk || chunk->cn_Size < 0 || (uint32)chunk->cn_Size > RFB_CLIPBOARD_LIMIT - total)
			break;
		uint32 len = chunk->cn_Size;
		char *next = realloc(text, total + len + 1);
		if (!next)
			break;

		text = next;
		if (len && ReadChunkBytes(iff, text + total, len) != (int32)len)
			break;
		total += len;
	}
	close_clipboard(iff, clip);

	if (status != IFFERR_EOF) {
		free(text);
		return NULL;
	}
	*length = total;
	return text;
}

enum {
	CLIP_TEXT = 1,
	CLIP_CAPS = 1 << 24,
	CLIP_REQUEST = 1 << 25,
	CLIP_PEEK = 1 << 26,
	CLIP_NOTIFY = 1 << 27,
	CLIP_PROVIDE = 1 << 28
};

static bool inflate_text(const uint8 *data, uint32 length, bool other_formats)
{
	uint8 size[4], extra;
	z_stream stream = {0};
	char *text = NULL;
	bool ok = false;
	if (InflateInit(&stream) != Z_OK)
		return false;

	stream.next_in = (uint8 *)data;
	stream.avail_in = length;
	stream.next_out = size;
	stream.avail_out = sizeof(size);
	if (Inflate(&stream, Z_NO_FLUSH) != Z_OK || stream.avail_out)
		goto done;
	uint32 bytes = RFBGet32(size);
	if (!bytes || bytes > RFB_CLIPBOARD_LIMIT || !(text = malloc(bytes)))
		goto done;
	stream.next_out = (uint8 *)text;
	stream.avail_out = bytes;
	int result = Inflate(&stream, Z_NO_FLUSH);
	if (stream.avail_out || (result != Z_OK && result != Z_STREAM_END) || text[bytes - 1])
		goto done;
	if (!other_formats) {
		if (result != Z_STREAM_END) {
			stream.next_out = &extra;
			stream.avail_out = 1;
			if (Inflate(&stream, Z_FINISH) != Z_STREAM_END || !stream.avail_out)
				goto done;
		}
		if (stream.avail_in)
			goto done;
	}

	uint32 out = 0;
	for (uint32 i = 0; i < bytes - 1; ++i) {
		uint8 ch = text[i];
		if (ch == '\r' && text[i+1] == '\n')
			continue;
		if (ch >= 128) {
			uint8 next = text[i+1];
			if ((ch == 0xc2 || ch == 0xc3) && (next & 0xc0) == 0x80) {
				ch = ((ch & 3) << 6) | (next & 63);
				++i;
			} else {
				ch = '?';
				while (((uint8)text[i+1] & 0xc0) == 0x80)
					++i;
			}
		}
		text[out++] = ch;
	}
	RFBWriteClipboard(text, out);
	ok = true;
done:
	free(text);
	InflateEnd(&stream);
	return ok;
}

static void receive_extended(struct ClientNode *cn, const uint8 *data, uint32 length)
{
	if (!IZ || length < 4)
		return;
	uint32 flags = RFBGet32(data);
	uint32 action = flags & 0xff000000;
	if (flags & CLIP_CAPS) {
		unsigned int formats = 0;
		for (uint32 bits = flags & 0xffff; bits; bits >>= 1)
			formats += bits & 1;
		if (length != 4 + formats * 4)
			return;
		ObtainSemaphore(&cn->cn_Sema);
		if (!cn->cn_ClipboardPeer)
			cn->cn_ClipboardPending |= CLIP_CAPS;
		cn->cn_ClipboardPeer = flags;
		ReleaseSemaphore(&cn->cn_Sema);
	} else if (action == CLIP_PROVIDE && (flags & CLIP_TEXT)) {
		inflate_text(data + 4, length - 4, (flags & 0xffff) != CLIP_TEXT);
	} else if (length == 4) {
		uint32 pending = 0;
		if (action == CLIP_NOTIFY && (flags & CLIP_TEXT))
			pending = CLIP_REQUEST;
		else if (action == CLIP_PEEK)
			pending = CLIP_NOTIFY;
		else if (action == CLIP_REQUEST && (flags & CLIP_TEXT))
			pending = CLIP_PROVIDE;

		ObtainSemaphore(&cn->cn_Sema);
		if (pending == CLIP_PROVIDE && !cn->cn_ClipboardText)
			pending = 0;
		cn->cn_ClipboardPending |= pending;
		ReleaseSemaphore(&cn->cn_Sema);
	}
}

bool RFBReceiveClipboard(struct ClientNode *cn, RFBInput in)
{
	uint8 header[7];
	if (!in.read(in.context, header, sizeof(header)))
		return false;
	uint32 length = RFBGet32(header + 3);
	bool extended = (length & 0x80000000U) != 0;
	if (extended)
		length = 0U - length;
	if (length > RFB_CLIPBOARD_LIMIT)
		return false;

	char *text = malloc(length ? length : 1);
	if (!text) {
		uint8 buffer[512];
		while (length) {
			unsigned int n = MIN(length, sizeof(buffer));
			if (!in.read(in.context, buffer, n))
				return false;
			length -= n;
		}
		return true;
	}
	bool ok = in.read(in.context, text, length);
	if (ok && extended)
		receive_extended(cn, (uint8 *)text, length);
	else if (ok)
		RFBWriteClipboard(text, length);
	free(text);
	return ok;
}

static int send_extended(struct Config *cfg, struct ClientNode *cn, uint32 flags,
	const void *data, uint32 size)
{
	uint32 header[] = {htonl(6U << 24), htonl(0U - (4 + size)), htonl(flags)};
	return myNetSend(cfg, cn, header, sizeof(header)) != sizeof(header) ||
		(size && myNetSend(cfg, cn, (void *)data, size) != (int)size);
}

static uint32 normalize_text(char *text, uint32 length)
{
	uint32 out = 0;
	for (uint32 i = 0; i < length; ++i) {
		if (text[i] == '\r') {
			text[out++] = '\n';
			if (i + 1 < length && text[i+1] == '\n')
				++i;
		} else {
			text[out++] = text[i];
		}
	}
	return out;
}

static int provide_text(struct Config *cfg, struct ClientNode *cn, const uint8 *text, uint32 length)
{
	uint32 bytes = 1;
	for (uint32 i = 0; i < length; ++i)
		bytes += 1 + (text[i] >= 128 || text[i] == '\n');
	if (bytes > RFB_CLIPBOARD_LIMIT)
		return 0;
	uint8 *plain = malloc(bytes + 4);
	uint32 capacity = CompressBound(bytes + 4);
	uint8 *compressed = malloc(capacity);
	int failed = 0;
	if (plain && compressed) {
		uint32 prefix = htonl(bytes);
		memcpy(plain, &prefix, sizeof(prefix));
		uint8 *out = plain + 4;
		for (uint32 i = 0; i < length; ++i) {
			uint8 ch = text[i];
			if (ch >= 128) {
				*out++ = 0xc0 | (ch >> 6);
				*out++ = 0x80 | (ch & 63);
			} else {
				if (ch == '\n')
					*out++ = '\r';
				*out++ = ch;
			}
		}
		*out = 0;
		if (Compress2(compressed, &capacity, plain, bytes + 4, Z_DEFAULT_COMPRESSION) == Z_OK &&
		    capacity <= RFB_CLIPBOARD_LIMIT - 4)
			failed = send_extended(cfg, cn, CLIP_PROVIDE | CLIP_TEXT, compressed, capacity);
	}
	free(plain);
	free(compressed);
	return failed;
}

int RFBSendClipboard(struct Config *cfg, struct ClientNode *cn, char *text, uint32 length)
{
	length = normalize_text(text, length);
	ObtainSemaphore(&cn->cn_Sema);
	uint32 peer = cn->cn_ClipboardPeer;
	ReleaseSemaphore(&cn->cn_Sema);
	if ((peer & (CLIP_NOTIFY | CLIP_TEXT)) == (CLIP_NOTIFY | CLIP_TEXT)) {
		char *snapshot = malloc(length + 1);
		if (!snapshot)
			return 0;
		memcpy(snapshot, text, length);
		ObtainSemaphore(&cn->cn_Sema);
		free(cn->cn_ClipboardText);
		cn->cn_ClipboardText = snapshot;
		cn->cn_ClipboardLength = length;
		cn->cn_ClipboardPending &= ~CLIP_PROVIDE;
		ReleaseSemaphore(&cn->cn_Sema);
		return send_extended(cfg, cn, CLIP_NOTIFY | CLIP_TEXT, NULL, 0);
	}
	uint32 header[] = {htonl(6U << 24), htonl(length)};
	return myNetSend(cfg, cn, header, sizeof(header)) != sizeof(header) ||
		(length && myNetSend(cfg, cn, text, length) != (int)length);
}

int RFBPollClipboard(struct Config *cfg, struct ClientNode *cn)
{
	ObtainSemaphore(&cn->cn_Sema);
	uint32 pending = cn->cn_ClipboardPending;
	uint32 peer = cn->cn_ClipboardPeer;
	cn->cn_ClipboardPending = 0;
	ReleaseSemaphore(&cn->cn_Sema);
	if (pending & CLIP_CAPS) {
		uint32 limit = 0;
		if (send_extended(cfg, cn, CLIP_CAPS | CLIP_REQUEST | CLIP_NOTIFY |
			CLIP_PEEK | CLIP_PROVIDE | CLIP_TEXT, &limit, sizeof(limit)))
			return 1;
	}
	pending &= peer;
	if ((pending & CLIP_REQUEST) && (peer & CLIP_TEXT) &&
	    send_extended(cfg, cn, CLIP_REQUEST | CLIP_TEXT, NULL, 0))
		return 1;
	bool approved = cn->cn_ClipboardText && (peer & CLIP_TEXT);
	if ((pending & CLIP_NOTIFY) &&
	    send_extended(cfg, cn, CLIP_NOTIFY | (approved ? CLIP_TEXT : 0), NULL, 0))
		return 1;
	if ((pending & CLIP_PROVIDE) && approved)
		return provide_text(cfg, cn, (uint8 *)cn->cn_ClipboardText, cn->cn_ClipboardLength);
	return 0;
}
