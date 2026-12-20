/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "rVNCc.h"
#include "RFB_Media.h"

struct RVNCClientMedia {
	char get[RVNC_MEDIA_NAME], put[RVNC_MEDIA_PATH], downloadDir[RVNC_MEDIA_PATH];
	int list, sendAudio, receiveAudio, started, capabilities, uploadAccepted;
	int getRequested, putRequested, getActive, playing, listing, showListing;
	unsigned int audioRequested;
	bool audioPending, listingTruncated, putFinished;
	unsigned long long uploaded, downloaded;
	unsigned int directional, reliable, stopAudio, drops;
	bool getCancelQueued, getCancelPending;
	BPTR upload;
	RVNCReceive download;
	RVNCAudio *capture, *output;
	uint8_t sendBuffer[RVNC_MEDIA_CHUNK], readBuffer[RVNC_MEDIA_CHUNK];
};

static int setting(const char *name)
{
	char value[8];
	return GetVar(name, value, sizeof(value), 0) == 1 && value[0] == '1';
}

static int path_setting(struct ClientNode *cn, const char *name, char *path, unsigned int size)
{
	int length = RVNCReadPathSetting(name, path, size);
	if (length < 0) {
		snprintf(cn->cn_MediaStatus, sizeof(cn->cn_MediaStatus), "Invalid %s path setting.", name);
		Log_PrintF(cn->cn_Config, LOGTYPE_Warning, "%s", cn->cn_MediaStatus);
	}
	return length;
}

int RVNCClientMediaInit(struct ClientNode *cn)
{
	struct RVNCClientMedia *media = calloc(1, sizeof(*media));
	if (!media)
		return 0;
	path_setting(cn, "RVNCC_GET", media->get, sizeof(media->get));
	path_setting(cn, "RVNCC_PUT", media->put, sizeof(media->put));
	if (path_setting(cn, "RVNCC_DOWNLOAD_DIR", media->downloadDir, sizeof(media->downloadDir)) == 0)
		strcpy(media->downloadDir, "RAM:");
	media->list = setting("RVNCC_LIST");
	media->sendAudio = setting("RVNCC_AUDIO_SEND");
	media->receiveAudio = setting("RVNCC_AUDIO_RECEIVE");
	cn->cn_Media = media;
	return 1;
}

void RVNCClientMediaClose(struct ClientNode *cn)
{
	struct RVNCClientMedia *media = cn->cn_Media;
	if (!media)
		return;
	if (media->upload)
		Close(media->upload);
	RVNCReceiveCancel(&media->download);
	RVNCAudioClose(media->capture);
	free(media);
	cn->cn_Media = NULL;
}

void RVNCClientMediaCloseRead(struct ClientNode *cn)
{
	struct RVNCClientMedia *media = cn->cn_Media;
	if (media) {
		RVNCAudioClose(media->output);
		media->output = NULL;
		ObtainSemaphore(&cn->cn_Sema);
		RVNCReceiveCancel(&media->download);
		ReleaseSemaphore(&cn->cn_Sema);
	}
}

bool RVNCClientMediaOffer(struct ClientNode *cn, RFBInput input)
{
	uint8_t offer[4];
	if (!cn->cn_Media || !input.read(input.context, offer, sizeof(offer)) ||
	    (offer[0] < RVNC_MEDIA_VERSION || offer[0] > RVNC_MEDIA_VERSION + 2) || (offer[1] & ~7) || offer[2] || offer[3])
		return false;
	ObtainSemaphore(&cn->cn_Sema);
	if (!cn->cn_Media->capabilities) {
		cn->cn_Media->capabilities = offer[1];
		cn->cn_Media->directional = offer[0] > RVNC_MEDIA_VERSION;
		cn->cn_Media->reliable = offer[0] > RVNC_MEDIA_VERSION + 1;
		cn->cn_FullUpdate = TRUE;
	}
	ReleaseSemaphore(&cn->cn_Sema);
	return true;
}

static int send_message(struct Config *cfg, struct ClientNode *cn, unsigned int op,
	const void *data, unsigned int size)
{
	uint8_t header[8] = {RVNC_MEDIA_MESSAGE, op};
	RVNCMediaPut32(header + 4, size);
	return myNetSend(cfg, cn, header, sizeof(header)) != sizeof(header) ||
		(size && myNetSend(cfg, cn, (void *)data, size) != (int)size);
}

static void media_status(struct ClientNode *cn, const char *text)
{
	ObtainSemaphore(&cn->cn_Sema);
	snprintf(cn->cn_MediaStatus, sizeof(cn->cn_MediaStatus), "%s", text);
	ReleaseSemaphore(&cn->cn_Sema);
	RFBNotifyRefresh(cn);
}

static int file_request(struct Config *cfg, struct ClientNode *cn, unsigned int op,
	const char *path, bool interactive)
{
	struct RVNCClientMedia *media = cn->cn_Media;
	const char *name = op == RVNC_PUT ? FilePart(path) : path;
	size_t length = strlen(name);

	if (op != RVNC_LIST && !RVNCShareName((const uint8_t *)name, length)) {
		media_status(cn, "Enter a valid file name.");
		return 0;
	}

	ObtainSemaphore(&cn->cn_Sema);
	bool busy = (op == RVNC_LIST && media->listing) ||
		(op == RVNC_GET && (media->getRequested || media->getActive || media->getCancelPending)) ||
		(op == RVNC_PUT && media->putRequested);
	if (!busy && op == RVNC_LIST) {
		media->listing = 1;
		media->showListing = interactive;
		media->listingTruncated = false;
		cn->cn_SharedFiles[0] = 0;
		cn->cn_ShowSharedFiles = false;
	}
	ReleaseSemaphore(&cn->cn_Sema);
	if (busy) {
		media_status(cn, "That file operation is already running.");
		return 0;
	}

	if (op == RVNC_GET) {
		ObtainSemaphore(&cn->cn_Sema);
		char destination[RVNC_MEDIA_PATH];
		if (!RVNCSharePath(destination, media->downloadDir, name) ||
		    !RVNCReceiveStart(&media->download, destination)) {
			ReleaseSemaphore(&cn->cn_Sema);
			media_status(cn, "Could not create a new local download file.");
			return 0;
		}
		media->getRequested = 1;
		ReleaseSemaphore(&cn->cn_Sema);
		media_status(cn, "Requesting download...");
	} else if (op == RVNC_PUT) {
		media->upload = Open(path, MODE_OLDFILE);
		if (!media->upload) {
			media_status(cn, "Could not open upload source.");
			Log_PrintF(cfg, LOGTYPE_Error, "Could not open upload source");
			return 0;
		}
		media->uploaded = 0;
		ObtainSemaphore(&cn->cn_Sema);
		media->putRequested = 1;
		media->putFinished = false;
		media->uploadAccepted = 0;
		ReleaseSemaphore(&cn->cn_Sema);
		media_status(cn, "Requesting upload...");
	} else {
		media_status(cn, "Requesting shared files...");
		return send_message(cfg, cn, op, NULL, 0);
	}
	return send_message(cfg, cn, op, name, length);
}

static int start_audio(struct Config *cfg, struct ClientNode *cn, unsigned int requested)
{
	struct RVNCClientMedia *media = cn->cn_Media;
	if ((requested & RVNC_PLAYBACK) && !media->capture) {
		media->capture = RVNCAudioOpen(1, 0, 0);
		if (!media->capture) {
			requested &= ~RVNC_PLAYBACK;
			media_status(cn, "No local audio capture endpoint.");
			Log_PrintF(cfg, LOGTYPE_Error, "No audio capture endpoint");
		}
	}
	ObtainSemaphore(&cn->cn_Sema);
	media->audioRequested = requested;
	media->audioPending = requested != 0 && media->directional;
	if (requested & RVNC_PLAYBACK)
		media->playing = 0;
	media->receiveAudio = (requested & RVNC_CAPTURE) != 0;
	ReleaseSemaphore(&cn->cn_Sema);
	uint8_t audio = requested;
	return audio && send_message(cfg, cn, RVNC_AUDIO_START, &audio, 1);
}

int RVNCClientMediaCommand(struct Config *cfg, struct ClientNode *cn, unsigned int op, const char *path)
{
	struct RVNCClientMedia *media = cn->cn_Media;
	bool file = op == RVNC_LIST || op == RVNC_GET || op == RVNC_PUT;
	if (file && cn->cn_UltraFile) {
		ObtainSemaphore(&cn->cn_Sema);
		bool rvnc = media && (media->capabilities & RVNC_SHARE);
		ReleaseSemaphore(&cn->cn_Sema);
		if (!rvnc)
			return RVNCUltraFileCommand(cn, op, path);
	}
	if (!media) {
		media_status(cn, "This connection does not support rVNC media.");
		return 0;
	}

	ObtainSemaphore(&cn->cn_Sema);
	unsigned int features = media->capabilities;
	unsigned int requested = media->audioRequested;
	bool directional = media->directional != 0;
	bool pending = media->audioPending;
	ReleaseSemaphore(&cn->cn_Sema);

	if (op == RVNC_LIST || op == RVNC_GET || op == RVNC_PUT) {
		if (!(features & RVNC_SHARE)) {
			media_status(cn, "The server has not offered file sharing.");
			return 0;
		}
		return file_request(cfg, cn, op, path, true);
	}

	uint8_t direction = op == CLIENT_AUDIO_SEND ? RVNC_PLAYBACK : RVNC_CAPTURE;
	if (!(features & direction) || !directional) {
		media_status(cn, "The server has not offered live control for this audio direction.");
		return 0;
	}

	if (pending) {
		media_status(cn, "Waiting for the server to confirm the audio change.");
		return 0;
	}
	if (!(requested & direction))
		return start_audio(cfg, cn, requested | direction);

	ObtainSemaphore(&cn->cn_Sema);
	media->audioRequested &= ~direction;
	media->audioPending = true;
	if (direction == RVNC_CAPTURE)
		media->receiveAudio = 0;
	ReleaseSemaphore(&cn->cn_Sema);
	if (direction == RVNC_PLAYBACK) {
		RVNCAudioClose(media->capture);
		media->capture = NULL;
	}
	return send_message(cfg, cn, RVNC_AUDIO_STOP, &direction, 1);
}

static int start_features(struct Config *cfg, struct ClientNode *cn, struct RVNCClientMedia *media,
	unsigned int features)
{
	media->started = 1;
	unsigned int audio = (media->receiveAudio ? RVNC_CAPTURE : 0) |
		(media->sendAudio ? RVNC_PLAYBACK : 0);
	if (start_audio(cfg, cn, audio & features))
		return 1;
	if (!(features & RVNC_SHARE))
		return 0;
	if (media->list && file_request(cfg, cn, RVNC_LIST, "", false))
		return 1;
	if (media->get[0]) {
		char name[RVNC_MEDIA_NAME];
		strcpy(name, media->get);
		if (file_request(cfg, cn, RVNC_GET, name, false))
			return 1;
	}
	return media->put[0] && file_request(cfg, cn, RVNC_PUT, media->put, false);
}

int RVNCClientMediaPoll(struct Config *cfg, struct ClientNode *cn)
{
	struct RVNCClientMedia *media = cn->cn_Media;
	if (!media)
		return 0;
	ObtainSemaphore(&cn->cn_Sema);
	unsigned int features = media->capabilities;
	int upload = media->uploadAccepted;
	int playing = media->playing;
	bool cancel = media->getCancelQueued;
	media->getCancelQueued = false;
	uint8_t stop = media->stopAudio;
	media->stopAudio = 0;
	ReleaseSemaphore(&cn->cn_Sema);
	if (cancel && send_message(cfg, cn, RVNC_GET_CANCEL, NULL, 0))
		return 1;
	if (features && !media->started && start_features(cfg, cn, media, features))
		return 1;
	if (RVNCAudioFailed(media->capture) && !RVNCAudioFallback(&media->capture))
		stop |= RVNC_PLAYBACK;
	if (playing < 0 || (stop & RVNC_PLAYBACK)) {
		RVNCAudioClose(media->capture);
		media->capture = NULL;
	}
	if (stop) {
		ObtainSemaphore(&cn->cn_Sema);
		media->audioRequested &= ~stop;
		ReleaseSemaphore(&cn->cn_Sema);
		if (media->directional && send_message(cfg, cn, RVNC_AUDIO_STOP, &stop, 1))
			return 1;
	}
	unsigned int size = RVNCAudioRead(media->capture, media->sendBuffer);
	if (size && send_message(cfg, cn, RVNC_AUDIO, media->sendBuffer, size))
		return 1;
	if (media->upload && upload) {
		int n = upload < 0 ? -1 : Read(media->upload, media->sendBuffer, sizeof(media->sendBuffer));
		if (n > 0) {
			char progress[96];
			media->uploaded += n;
			snprintf(progress, sizeof(progress), "Uploading: %llu bytes", media->uploaded);
			media_status(cn, progress);
			ObtainSemaphore(&cn->cn_Sema);
			media->uploadAccepted = 0;
			ReleaseSemaphore(&cn->cn_Sema);
			return send_message(cfg, cn, RVNC_FILE_DATA, media->sendBuffer, n);
		}
		Close(media->upload);
		media->upload = 0;
		ObtainSemaphore(&cn->cn_Sema);
		media->putFinished = true;
		if (upload < 0)
			media->putRequested = 0;
		ReleaseSemaphore(&cn->cn_Sema);
		if (upload > 0)
			return send_message(cfg, cn, RVNC_FILE_END, n < 0 ? "\1" : NULL, n < 0);
	}
	return 0;
}

static bool status_message(struct Config *cfg, struct ClientNode *cn, struct RVNCClientMedia *media,
	const uint8_t *data, unsigned int size)
{
	if (size != 2 || data[1] > 1)
		return false;
	int ok = data[1];
	switch (data[0]) {
		case RVNC_GET: {
			ObtainSemaphore(&cn->cn_Sema);
			int requested = media->getRequested;
			if (requested && !ok)
				RVNCReceiveCancel(&media->download);
			media->getRequested = 0;
			media->getActive = ok;
			ReleaseSemaphore(&cn->cn_Sema);
			if (!requested)
				return false;
			media->downloaded = 0;
			if (!ok)
				media_status(cn, "The server declined the download.");
			else
				media_status(cn, "Download started.");
			break;
		}
		case RVNC_GET_CANCEL:
			ObtainSemaphore(&cn->cn_Sema);
			media->getCancelPending = false;
			media->getActive = 0;
			ReleaseSemaphore(&cn->cn_Sema);
			break;
		case RVNC_FILE_END:
		case RVNC_FILE_DATA:
		case RVNC_PUT: {
			ObtainSemaphore(&cn->cn_Sema);
			int requested = media->putRequested;
			if (data[0] == RVNC_PUT || data[0] == RVNC_FILE_DATA)
				media->uploadAccepted = ok ? 1 : -1;
			else if (media->putFinished)
				media->putRequested = 0;
			else
				media->uploadAccepted = -1;
			ReleaseSemaphore(&cn->cn_Sema);
			if (!requested)
				return false;
			if (data[0] == RVNC_FILE_DATA && ok)
				return true;
			if (data[0] == RVNC_FILE_END)
				media_status(cn, ok ? "Upload complete." : "Upload failed.");
			else
				media_status(cn, ok ? "Upload started." : "The server declined the upload.");
			break;
		}
		case RVNC_AUDIO:
		case RVNC_AUDIO_START:
			if (!ok) {
				ObtainSemaphore(&cn->cn_Sema);
				media->playing = -1;
				ReleaseSemaphore(&cn->cn_Sema);
			}
			break;
		case RVNC_LIST:
			ObtainSemaphore(&cn->cn_Sema);
			cn->cn_ShowSharedFiles = ok && media->showListing;
			media->listing = 0;
			ReleaseSemaphore(&cn->cn_Sema);
			media_status(cn, ok ? "Shared files received." : "Could not list shared files.");
			break;
		default:
			return false;
	}
	Log_PrintF(cfg, ok ? LOGTYPE_Info : LOGTYPE_Error, "rVNC operation %ld: %s",
		(long)data[0], ok ? "accepted" : "failed");
	return true;
}

static void RVNCClientMediaAudioFailure(struct Config *cfg, struct ClientNode *cn)
{
	struct RVNCClientMedia *media = cn->cn_Media;
	RVNCAudioClose(media->output);
	media->output = NULL;
	ObtainSemaphore(&cn->cn_Sema);
	media->receiveAudio = 0;
	media->stopAudio |= RVNC_CAPTURE;
	ReleaseSemaphore(&cn->cn_Sema);
	media_status(cn, "Local audio playback endpoint failed.");
	Log_PrintF(cfg, LOGTYPE_Error, "Audio playback endpoint failed");
}

int RVNCClientMediaPump(struct Config *cfg, struct ClientNode *cn)
{
	struct RVNCClientMedia *media = cn->cn_Media;
	if (!media || !media->output)
		return 0;
	if (!RVNCAudioPump(media->output) && !RVNCAudioFallback(&media->output))
		RVNCClientMediaAudioFailure(cfg, cn);
	return media->output != NULL;
}

bool RVNCClientMediaRead(struct Config *cfg, struct ClientNode *cn, RFBInput input)
{
	struct RVNCClientMedia *media = cn->cn_Media;
	uint8_t header[7];
	if (!media || !media->capabilities || !input.read(input.context, header, sizeof(header)))
		return false;
	uint32_t size = RVNCMedia32(header + 3);
	uint8_t *data = media->readBuffer;
	if (header[1] || header[2] || size > RVNC_MEDIA_CHUNK ||
	    (size && !input.read(input.context, data, size)))
		return false;
	switch (header[0]) {
		case RVNC_STATUS:
			return status_message(cfg, cn, media, data, size);
		case RVNC_ENTRY: {
			if (!RVNCShareName(data, size))
				return false;
			ObtainSemaphore(&cn->cn_Sema);
			bool listing = media->listing != 0;
			bool interactive = media->showListing != 0;
			if (listing && interactive && !media->listingTruncated) {
				size_t used = strlen(cn->cn_SharedFiles);
				if (used + size + 40 < sizeof(cn->cn_SharedFiles))
					snprintf(cn->cn_SharedFiles + used, sizeof(cn->cn_SharedFiles) - used,
						"%.*s\n", (int)size, (const char *)data);
				else {
					strcpy(cn->cn_SharedFiles + used, "(More files available)\n");
					media->listingTruncated = true;
				}
			}
			ReleaseSemaphore(&cn->cn_Sema);
			if (listing && !interactive)
				printf("Shared file: %.*s\n", (int)size, (const char *)data);
			return listing;
		}
		case RVNC_FILE_DATA:
			if (!media->getActive)
				return false;
			if (media->download.file && !RVNCReceiveWrite(&media->download, data, size)) {
				RVNCReceiveCancel(&media->download);
				if (media->reliable) {
					ObtainSemaphore(&cn->cn_Sema);
					media->getCancelPending = media->getCancelQueued = true;
					ReleaseSemaphore(&cn->cn_Sema);
				}
				media_status(cn, "Download write failed.");
				Log_PrintF(cfg, LOGTYPE_Error, "Download write failed");
			} else if (media->download.file) {
				char progress[96];
				media->downloaded += size;
				snprintf(progress, sizeof(progress), "Downloading: %llu bytes", media->downloaded);
				media_status(cn, progress);
			}
			return true;
		case RVNC_FILE_END: {
			if (!media->getActive || size != 1)
				return false;
			int done = data[0] == 0 && RVNCReceiveFinish(&media->download);
			RVNCReceiveCancel(&media->download);
			ObtainSemaphore(&cn->cn_Sema);
			media->getActive = 0;
			ReleaseSemaphore(&cn->cn_Sema);
			media_status(cn, done ? "Download complete." : "Download failed.");
			Log_PrintF(cfg, done ? LOGTYPE_Info : LOGTYPE_Error, "%s",
				done ? "Download complete" : "Download failed");
			return true;
		}
		case RVNC_AUDIO_REPLY:
		case RVNC_AUDIO_STATE:
			if ((header[0] == RVNC_AUDIO_REPLY && !media->reliable) || !media->directional || size != 1 || (data[0] & ~(RVNC_CAPTURE | RVNC_PLAYBACK)))
				return false;
			ObtainSemaphore(&cn->cn_Sema);
			if (media->reliable && media->audioPending && header[0] == RVNC_AUDIO_STATE) {
				ReleaseSemaphore(&cn->cn_Sema);
				return true;
			}
			media->playing = data[0] & RVNC_PLAYBACK ? 1 : -1;
			media->audioRequested &= data[0];
			media->audioPending = false;
			media->receiveAudio = (media->audioRequested & RVNC_CAPTURE) != 0;
			ReleaseSemaphore(&cn->cn_Sema);
			if (!(data[0] & RVNC_CAPTURE)) {
				RVNCAudioClose(media->output);
				media->output = NULL;
			}
			media_status(cn, data[0] == (RVNC_CAPTURE | RVNC_PLAYBACK) ? "Sending and receiving audio." :
				(data[0] & RVNC_CAPTURE) ? "Receiving audio." :
				(data[0] & RVNC_PLAYBACK) ? "Sending audio." : "Audio stopped or unavailable.");
			return true;
		case RVNC_AUDIO: {
			if (size < 10)
				return false;
			ObtainSemaphore(&cn->cn_Sema);
			bool receive = media->receiveAudio != 0;
			ReleaseSemaphore(&cn->cn_Sema);
			if (!receive)
				return true;
			if (!media->output)
				media->output = RVNCAudioOpen(0, RVNCMedia32(data), RVNCMedia32(data + 4));
			int played = RVNCAudioPlay(media->output, data, size);
			if (!played && RVNCAudioFallback(&media->output))
				played = RVNCAudioPlay(media->output, data, size);
			if (played == 2 && (media->drops++ % 32) == 0)
				Log_PrintF(cfg, LOGTYPE_Warning, "Audio playback overrun");
			if (!played)
				RVNCClientMediaAudioFailure(cfg, cn);
			return true;
		}
	}
	return false;
}
