/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "rVNCc.h"
#include "RFB_Media.h"

enum {
	FT_DIR_REQUEST = 1, FT_DIR_PACKET, FT_DOWNLOAD, FT_HEADER, FT_DATA,
	FT_EOF, FT_ABORT, FT_UPLOAD, FT_ACCEPT,
	FT_CHECKSUMS = 12, FT_ACCESS = 14,
	FT_DIRECTORY = 1, FT_FILE_ENTRY = 2
};

enum TransferPhase {
	FT_IDLE, FT_PERMISSION, FT_READY, FT_LISTING, FT_DOWNLOAD_HEADER,
	FT_DOWNLOAD_START, FT_RECEIVING, FT_UPLOAD_ACCEPT, FT_SENDING, FT_CANCEL
};

struct RVNCUltraDownload {
	enum TransferPhase phase;
	unsigned int op;
	bool permitted, listStarted, listTruncated;
	uint64_t remaining;
	BPTR upload;
	RVNCReceive download;
	char source[RVNC_MEDIA_PATH], remote[RVNC_MEDIA_PATH];
	char directory[RVNC_MEDIA_PATH], local[RVNC_MEDIA_PATH];
	uint8_t packet[RVNC_MEDIA_CHUNK + 1024], decoded[RVNC_MEDIA_CHUNK];
	uint8_t uploadBlock[RVNC_MEDIA_CHUNK];
};

bool RVNCUltraFileInit(struct ClientNode *cn)
{
	struct RVNCUltraDownload *ft = calloc(1, sizeof(*ft));
	if (!ft)
		return false;
	int length = RVNCReadPathSetting("RVNCC_DOWNLOAD_DIR", ft->local, sizeof(ft->local));
	if (!length)
		strcpy(ft->local, "RAM:");
	length = RVNCReadPathSetting("RVNCC_ULTRA_DIR", ft->directory, sizeof(ft->directory) - 1);
	if (!length) {
		strcpy(ft->directory, "C:\\");
	} else if (length < 3 || ft->directory[1] != ':' || ft->directory[2] != '\\') {
		ft->directory[0] = 0;
	} else if (ft->directory[length - 1] != '\\') {
		strcat(ft->directory, "\\");
	}
	cn->cn_UltraFile = ft;
	return true;
}

static void finish_transfer(struct RVNCUltraDownload *ft)
{
	if (ft->upload)
		Close(ft->upload);
	ft->upload = 0;
	RVNCReceiveCancel(&ft->download);
	ft->phase = FT_IDLE;
	ft->remaining = 0;
	ft->listStarted = ft->listTruncated = false;
}

void RVNCUltraFileClose(struct ClientNode *cn)
{
	struct RVNCUltraDownload *ft = cn->cn_UltraFile;
	if (ft) {
		finish_transfer(ft);
		free(ft);
		cn->cn_UltraFile = NULL;
	}
}

static void transfer_status(struct ClientNode *cn, const char *text)
{
	snprintf(cn->cn_MediaStatus, sizeof(cn->cn_MediaStatus), "%s", text);
}

int RVNCUltraFileCommand(struct ClientNode *cn, unsigned int op, const char *path)
{
	struct RVNCUltraDownload *ft = cn->cn_UltraFile;
	const char *name = op == RVNC_PUT ? FilePart(path) : path;
	size_t length = strlen(name);

	ObtainSemaphore(&cn->cn_Sema);
	if (ft->phase != FT_IDLE) {
		transfer_status(cn, "An UltraVNC file operation is already running.");
	} else if (!ft->directory[0]) {
		transfer_status(cn, "Invalid RVNCC_ULTRA_DIR path setting.");
	} else if (op == RVNC_GET && !ft->local[0]) {
		transfer_status(cn, "Invalid RVNCC_DOWNLOAD_DIR path setting.");
	} else if (op != RVNC_LIST && (!RVNCShareName((const uint8_t *)name, length) ||
		   strpbrk(name, ",<>\"|?*") || strlen(path) >= sizeof(ft->source) ||
		   strlen(ft->directory) + length >= sizeof(ft->remote))) {
		transfer_status(cn, "Enter a valid file name.");
	} else {
		strcpy(ft->remote, ft->directory);
		if (op != RVNC_LIST)
			strcat(ft->remote, name);
		strcpy(ft->source, path);
		ft->op = op;
		ft->phase = FT_READY;
		if (op == RVNC_LIST) {
			cn->cn_SharedFiles[0] = 0;
			cn->cn_ShowSharedFiles = false;
		}
		transfer_status(cn, "Requesting UltraVNC file transfer...");
	}
	ReleaseSemaphore(&cn->cn_Sema);
	RFBNotifyRefresh(cn);
	return 0;
}

static int send_message(struct Config *cfg, struct ClientNode *cn, unsigned int type,
	unsigned int param, uint32_t size, const void *data, unsigned int length,
	bool long_size, uint32_t high)
{
	uint8_t header[12] = {7, type, param};
	RVNCMediaPut32(header + 4, size);
	RVNCMediaPut32(header + 8, length);
	high = htonl(high);
	return myNetSend(cfg, cn, header, sizeof(header)) != sizeof(header) ||
		(length && myNetSend(cfg, cn, (void *)data, length) != (int)length) ||
		(long_size && myNetSend(cfg, cn, &high, sizeof(high)) != sizeof(high));
}

int RVNCUltraFilePoll(struct Config *cfg, struct ClientNode *cn)
{
	struct RVNCUltraDownload *ft = cn->cn_UltraFile;
	if (!ft)
		return 0;

	char path[RVNC_MEDIA_PATH];
	unsigned int type = 0, param = 0, size = 0, length = 0, high = 0;
	const void *data = NULL;
	bool refresh = false;

	ObtainSemaphore(&cn->cn_Sema);
	if (ft->phase == FT_READY) {
		if (!ft->permitted) {
			type = FT_ABORT;
			param = 2;
			ft->phase = FT_PERMISSION;
		} else {
			strcpy(path, ft->remote);
			length = strlen(path);
			data = path;
			if (ft->op == RVNC_LIST) {
				type = FT_DIR_REQUEST;
				param = FT_DIRECTORY;
				ft->phase = FT_LISTING;
			} else if (ft->op == RVNC_GET) {
				const char *name = strrchr(path, '\\') + 1;
				char destination[RVNC_MEDIA_PATH];
				if (RVNCSharePath(destination, ft->local, name) &&
				    RVNCReceiveStart(&ft->download, destination)) {
					type = FT_DOWNLOAD;
					size = IZ != NULL;
					ft->phase = FT_DOWNLOAD_HEADER;
				} else {
					transfer_status(cn, "Could not create a new local download file.");
					finish_transfer(ft);
					refresh = true;
				}
			} else {
				ft->upload = Open(ft->source, MODE_OLDFILE);
				int64_t total = ft->upload ? GetFileSize(ft->upload) : -1;
				if (total >= 0) {
					type = FT_UPLOAD;
					ft->remaining = total;
					size = total;
					high = (uint64_t)total >> 32;
					ft->phase = FT_UPLOAD_ACCEPT;
				} else {
					transfer_status(cn, "Could not open upload source.");
					finish_transfer(ft);
					refresh = true;
				}
			}
		}
	} else if (ft->phase == FT_DOWNLOAD_START) {
		type = FT_HEADER;
		ft->phase = FT_RECEIVING;
	} else if (ft->phase == FT_SENDING) {
		unsigned int wanted = ft->remaining < sizeof(ft->uploadBlock) ? ft->remaining : sizeof(ft->uploadBlock);
		int count = wanted ? Read(ft->upload, ft->uploadBlock, wanted) : 0;
		if (count > 0) {
			type = FT_DATA;
			data = ft->uploadBlock;
			length = count;
			ft->remaining -= count;
		} else {
			type = ft->remaining ? FT_ABORT : FT_EOF;
			transfer_status(cn, ft->remaining ? "Upload failed." : "Upload sent.");
			finish_transfer(ft);
			refresh = true;
		}
	} else if (ft->phase == FT_CANCEL) {
		type = FT_ABORT;
		finish_transfer(ft);
	}
	ReleaseSemaphore(&cn->cn_Sema);
	if (refresh)
		RFBNotifyRefresh(cn);
	return type && send_message(cfg, cn, type, param, size, data, length, type == FT_UPLOAD, high);
}

static unsigned int inflate_block(struct RVNCUltraDownload *ft, unsigned int length)
{
	z_stream stream = {0};
	if (!IZ || InflateInit(&stream) != Z_OK)
		return 0;
	stream.next_in = ft->packet;
	stream.avail_in = length;
	stream.next_out = ft->decoded;
	stream.avail_out = sizeof(ft->decoded);
	int result = Inflate(&stream, Z_FINISH);
	unsigned int bytes = result == Z_STREAM_END && !stream.avail_in ? stream.total_out : 0;
	InflateEnd(&stream);
	return bytes;
}

static bool matches_name(const char *name, const uint8_t *data, unsigned int length)
{
	unsigned int bytes = strlen(name);
	return length >= bytes && !strncasecmp(name, (const char *)data, bytes) &&
		(length == bytes || data[bytes] == ',');
}

static bool matches_upload(const char *name, const uint8_t *data, unsigned int length)
{
	static const char partial[] = "!UVNCPFT-";
	unsigned int prefix = strrchr(name, '\\') + 1 - name;
	return matches_name(name, data, length) ||
		(length >= prefix + sizeof(partial) - 1 &&
		 !strncasecmp(name, (const char *)data, prefix) &&
		 !memcmp(data + prefix, partial, sizeof(partial) - 1) &&
		 matches_name(name + prefix, data + prefix + sizeof(partial) - 1,
			length - prefix - (sizeof(partial) - 1)));
}

static void directory_packet(struct ClientNode *cn, struct RVNCUltraDownload *ft,
	unsigned int param, unsigned int length)
{
	if (!param || (!length && !ft->listStarted)) {
		cn->cn_ShowSharedFiles = ft->listStarted;
		transfer_status(cn, ft->listStarted ? "Shared files received." : "Could not list the UltraVNC directory.");
		finish_transfer(ft);
		return;
	}
	if (!ft->listStarted) {
		ft->listStarted = true;
		return;
	}
	if (ft->listTruncated || (param != FT_DIRECTORY && param != FT_FILE_ENTRY) ||
	    length <= 44 || (ft->packet[0] & 0x10))
		return;
	const uint8_t *name = ft->packet + 44;
	size_t bytes = strnlen((const char *)name, length - 44);
	if (!RVNCShareName(name, bytes))
		return;
	size_t used = strlen(cn->cn_SharedFiles);
	if (used + bytes + 32 < sizeof(cn->cn_SharedFiles)) {
		snprintf(cn->cn_SharedFiles + used, sizeof(cn->cn_SharedFiles) - used,
			"%.*s\n", (int)bytes, (const char *)name);
	} else {
		strcpy(cn->cn_SharedFiles + used, "(More files available)\n");
		ft->listTruncated = true;
	}
}

bool RVNCUltraFileRead(struct ClientNode *cn, RFBInput in)
{
	struct RVNCUltraDownload *ft = cn->cn_UltraFile;
	uint8_t header[11], high[4] = {0};
	if (!ft || !in.read(in.context, header, sizeof(header)))
		return false;
	unsigned int type = header[0], param = header[1];
	uint32_t size = RVNCMedia32(header + 3), length = RVNCMedia32(header + 7);
	if (type == FT_CHECKSUMS) {
		// The client sends full files. Consume optional delta checksums in chunks.
		if (length > 4 * 1024 * 1024)
			return false;
		while (length) {
			unsigned int chunk = MIN(length, sizeof(ft->packet));
			if (!in.read(in.context, ft->packet, chunk))
				return false;
			length -= chunk;
		}
		return true;
	}
	bool delta = type == FT_DATA && size == 2;
	if ((length > sizeof(ft->packet)) ||
	    (!delta && length && !in.read(in.context, ft->packet, length)) ||
	    (type == FT_HEADER && !in.read(in.context, high, sizeof(high))))
		return false;

	ObtainSemaphore(&cn->cn_Sema);
	bool refresh = true;
	if (ft->phase == FT_PERMISSION && (type == FT_ACCESS || type == FT_ABORT)) {
		ft->permitted = size != UINT32_MAX;
		if (ft->permitted)
			ft->phase = FT_READY;
		else {
			transfer_status(cn, "The server declined UltraVNC file transfer.");
			finish_transfer(ft);
		}
	} else if (type == FT_ABORT && ft->phase != FT_IDLE) {
		transfer_status(cn, "The server canceled the file transfer.");
		finish_transfer(ft);
	} else if (type == FT_DIR_PACKET && ft->phase == FT_LISTING) {
		directory_packet(cn, ft, param, length);
	} else if (type == FT_HEADER && ft->phase == FT_DOWNLOAD_HEADER) {
		uint32_t upper = RVNCMedia32(high);
		bool refused = size == UINT32_MAX && upper == UINT32_MAX;
		if (refused || !matches_name(ft->remote, ft->packet, length)) {
			transfer_status(cn, "The server declined the download or returned an invalid file name.");
			if (!refused)
				ft->phase = FT_CANCEL;
			else
				finish_transfer(ft);
		} else {
			ft->remaining = (uint64_t)upper << 32 | size;
			ft->phase = FT_DOWNLOAD_START;
			transfer_status(cn, "Downloading...");
		}
	} else if (type == FT_ACCEPT && ft->phase == FT_UPLOAD_ACCEPT) {
		if (size == UINT32_MAX || !matches_upload(ft->remote, ft->packet, length)) {
			transfer_status(cn, "The server declined the upload or returned an invalid file name.");
			if (size != UINT32_MAX)
				ft->phase = FT_CANCEL;
			else
				finish_transfer(ft);
		} else {
			ft->phase = FT_SENDING;
			transfer_status(cn, "Uploading...");
		}
	} else if (type == FT_DATA && ft->phase == FT_RECEIVING) {
		const uint8_t *data = size ? ft->decoded : ft->packet;
		unsigned int bytes = size == 1 ? inflate_block(ft, length) : size ? 0 : length;
		if (!bytes || bytes > RVNC_MEDIA_CHUNK || bytes > ft->remaining ||
		    !RVNCReceiveWrite(&ft->download, data, bytes)) {
			transfer_status(cn, "Download failed.");
			ft->phase = FT_CANCEL;
		} else {
			ft->remaining -= bytes;
			refresh = false;
		}
	} else if (type == FT_EOF && ft->phase == FT_RECEIVING) {
		bool saved = !ft->remaining && RVNCReceiveFinish(&ft->download);
		transfer_status(cn, saved ? "Download complete." : "Download failed.");
		finish_transfer(ft);
	} else {
		refresh = false;
	}
	ReleaseSemaphore(&cn->cn_Sema);
	if (refresh)
		RFBNotifyRefresh(cn);
	return true;
}
