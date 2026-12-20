/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "RFB_Media.h"

#define __USE_INLINE__
#include <proto/exec.h>
#include <devices/ahi.h>
#include <stdlib.h>
#include <string.h>

/* usb2audio.device's legacy PCM16 ABI. */
#define USB2_AUDIO_NAME "usb2audio.device"
#define USB2_QUERY 0x8000
#define USB2_SET_RATE 0x8001
#define USB2_FIRST_OUTPUT 0xfffffffdU
#define USB2_PCM16LE 1
#define PCM_BYTES (RVNC_MEDIA_CHUNK - 8)
// A mono wire packet can double in size when played through a stereo endpoint.
#define PLAYBACK_BYTES (2 * PCM_BYTES)

struct USB2Format {
	uint32_t encoding, rate, channels, bits, packetBytes, vendor, product;
};

struct RVNCAudio {
	struct MsgPort *port;
	struct AHIRequest *request;
	unsigned int rate, channels, wireChannels;
	int input, usb, pending, failed, opened;
	uint8_t samples[PLAYBACK_BYTES];
	uint8_t queued[PLAYBACK_BYTES];
	unsigned int queuedSize;
};

static struct IOStdReq *io(RVNCAudio *audio)
{
	return &audio->request->ahir_Std;
}

static int usb_format(RVNCAudio *audio, unsigned int rate)
{
	struct USB2Format format = {0};
	struct IOStdReq *request = io(audio);
	request->io_Command = USB2_QUERY;
	request->io_Data = &format;
	request->io_Length = sizeof(format);
	if (DoIO((struct IORequest *)request))
		return 0;
	if (rate && rate != format.rate) {
		uint32_t desired = rate;
		request->io_Command = USB2_SET_RATE;
		request->io_Data = &desired;
		request->io_Length = sizeof(desired);
		if (DoIO((struct IORequest *)request))
			return 0;
		request->io_Command = USB2_QUERY;
		request->io_Data = &format;
		request->io_Length = sizeof(format);
		if (DoIO((struct IORequest *)request))
			return 0;
	}
	if (format.encoding != USB2_PCM16LE || format.bits != 16 ||
	    format.rate < 8000 || format.rate > 192000 ||
	    (rate && rate != format.rate) || (format.channels != 1 && format.channels != 2))
		return 0;
	audio->rate = format.rate;
	audio->channels = format.channels;
	return 1;
}

void RVNCAudioClose(RVNCAudio *audio)
{
	if (!audio)
		return;
	if (audio->request) {
		struct IORequest *request = (struct IORequest *)audio->request;
		if (audio->pending) {
			if (!CheckIO(request))
				AbortIO(request);
			WaitIO(request);
		}
		if (audio->opened)
			CloseDevice(request);
		FreeSysObject(ASOT_IOREQUEST, request);
	}
	if (audio->port)
		FreeSysObject(ASOT_PORT, audio->port);
	free(audio);
}

static RVNCAudio *open_audio(int input, unsigned int rate, unsigned int channels, int useUSB)
{
	if ((rate && (rate < 8000 || rate > 192000)) || channels > 2)
		return NULL;
	RVNCAudio *audio = calloc(1, sizeof(*audio));
	if (!audio)
		return NULL;
	audio->input = input;
	audio->port = AllocSysObjectTags(ASOT_PORT, TAG_END);
	if (audio->port)
		audio->request = AllocSysObjectTags(ASOT_IOREQUEST, ASOIOR_Size, sizeof(*audio->request),
			ASOIOR_ReplyPort, audio->port, TAG_END);
	if (audio->request) {
		struct IORequest *request = (struct IORequest *)audio->request;
		if (useUSB && !OpenDevice(USB2_AUDIO_NAME, input ? 0 : USB2_FIRST_OUTPUT, request, 1)) {
			if (usb_format(audio, rate)) {
				audio->usb = audio->opened = 1;
				audio->wireChannels = channels ? channels : audio->channels;
				return audio;
			}
			CloseDevice(request);
		}
		audio->request->ahir_Version = 4;
		if (!OpenDevice(AHINAME, AHI_DEFAULT_UNIT, request, 0)) {
			audio->opened = 1;
			audio->rate = rate ? rate : 44100;
			audio->channels = channels ? channels : 1;
			audio->wireChannels = audio->channels;
			return audio;
		}
	}
	RVNCAudioClose(audio);
	return NULL;
}

RVNCAudio *RVNCAudioOpen(int input, unsigned int rate, unsigned int channels)
{
	return open_audio(input, rate, channels, 1);
}

int RVNCAudioFallback(RVNCAudio **current)
{
	RVNCAudio *audio = *current;
	if (!audio || !audio->usb || !audio->failed)
		return 0;
	int input = audio->input;
	unsigned int rate = audio->rate, channels = audio->wireChannels;
	RVNCAudioClose(audio);
	*current = open_audio(input, rate, channels, 0);
	return *current != NULL;
}

static void start(RVNCAudio *audio, unsigned int size)
{
	struct AHIRequest *ahi = audio->request;
	struct IOStdReq *request = io(audio);
	request->io_Command = audio->input ? CMD_READ : CMD_WRITE;
	request->io_Data = audio->samples;
	request->io_Length = size;
	request->io_Offset = 0;
	if (!audio->usb) {
		ahi->ahir_Type = audio->channels == 2 ? AHIST_S16S : AHIST_M16S;
		ahi->ahir_Frequency = audio->rate;
		ahi->ahir_Position = 0x8000;
		ahi->ahir_Volume = 0x10000;
		ahi->ahir_Link = NULL;
	}
	SendIO((struct IORequest *)request);
	audio->pending = 1;
}

static int finish(RVNCAudio *audio)
{
	if (!audio->pending)
		return 1;
	struct IORequest *request = (struct IORequest *)audio->request;
	if (!CheckIO(request))
		return 0;
	audio->pending = 0;
	int error = WaitIO(request);
	/* USB can return a partial PCM block when an isochronous batch is lost. */
	audio->failed = error && !(audio->input && audio->usb && error == -44);
	return 1;
}

static void copy_pcm(uint8_t *to, const uint8_t *from, unsigned int size, int little)
{
	if (little) {
		memcpy(to, from, size);
		return;
	}
	for (unsigned int i = 0; i < size; i += 2) {
		to[i] = from[i + 1];
		to[i + 1] = from[i];
	}
}

unsigned int RVNCAudioRead(RVNCAudio *audio, uint8_t *packet)
{
	if (!audio || audio->failed)
		return 0;
	unsigned int size = 0;
	unsigned int frame = audio->channels * 2;
	if (audio->pending) {
		if (!finish(audio) || audio->failed)
			return 0;
		size = io(audio)->io_Actual;
		if (size > PCM_BYTES || size % frame) {
			audio->failed = 1;
			return 0;
		}
		RVNCMediaPut32(packet, audio->rate);
		RVNCMediaPut32(packet + 4, audio->channels);
		copy_pcm(packet + 8, audio->samples, size, audio->usb);
	}
	unsigned int frames = audio->rate / 25;
	start(audio, (frames < PCM_BYTES / 4 ? frames : PCM_BYTES / 4) * frame);
	return size ? size + 8 : 0;
}

int RVNCAudioPump(RVNCAudio *audio)
{
	if (!audio || !finish(audio))
		return audio != NULL;
	if (audio->failed)
		return 0;
	if (audio->queuedSize) {
		memcpy(audio->samples, audio->queued, audio->queuedSize);
		start(audio, audio->queuedSize);
		audio->queuedSize = 0;
	}
	return 1;
}

int RVNCAudioPlay(RVNCAudio *audio, const uint8_t *packet, unsigned int size)
{
	if (!audio || size <= 8 || size > RVNC_MEDIA_CHUNK ||
	    RVNCMedia32(packet) != audio->rate || RVNCMedia32(packet + 4) != audio->wireChannels ||
	    (size - 8) % (audio->wireChannels * 2))
		return 0;
	if (!RVNCAudioPump(audio))
		return 0;
	int dropped = audio->queuedSize != 0;
	uint8_t *output = audio->pending ? audio->queued : audio->samples;
	unsigned int frames = (size - 8) / (2 * audio->wireChannels);
	const uint8_t *samples = packet + 8;
	if (audio->channels == audio->wireChannels) {
		copy_pcm(output, samples, size - 8, audio->usb);
	} else if (audio->channels == 2) {
		for (unsigned int i = 0; i < frames; ++i) {
			memcpy(output + i * 4, samples + i * 2, 2);
			memcpy(output + i * 4 + 2, samples + i * 2, 2);
		}
	} else {
		for (unsigned int i = 0; i < frames; ++i) {
			const uint8_t *frame = samples + i * 4;
			int16_t left = frame[0] | (frame[1] << 8);
			int16_t right = frame[2] | (frame[3] << 8);
			uint16_t mono = ((int)left + right) / 2;
			output[i * 2] = mono;
			output[i * 2 + 1] = mono >> 8;
		}
	}
	unsigned int bytes = frames * audio->channels * 2;
	if (audio->pending)
		audio->queuedSize = bytes;
	else
		start(audio, bytes);
	return dropped ? 2 : 1;
}

int RVNCAudioFailed(const RVNCAudio *audio)
{
	return audio && audio->failed;
}
