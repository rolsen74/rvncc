/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef RFB_MEDIA_H
#define RFB_MEDIA_H

#include <stdint.h>
#include <stddef.h>

#define RVNC_MEDIA_ENCODING (0x72564e43)
#define RVNC_MEDIA_AUDIO_STATE_ENCODING (0x72564e44)
#define RVNC_MEDIA_RELIABLE_ENCODING (0x72564e45)
#define RVNC_MEDIA_MESSAGE 200
#define RVNC_MEDIA_VERSION 1
#define RVNC_MEDIA_CHUNK 8192
#define RVNC_MEDIA_NAME 108
#define RVNC_MEDIA_PATH 512

enum {
	RVNC_SHARE = 1, RVNC_CAPTURE = 2, RVNC_PLAYBACK = 4
};

enum {
	RVNC_LIST = 1, RVNC_GET, RVNC_PUT, RVNC_FILE_DATA, RVNC_FILE_END,
	RVNC_STATUS, RVNC_ENTRY, RVNC_AUDIO_START, RVNC_AUDIO, RVNC_AUDIO_STATE, RVNC_AUDIO_STOP,
	RVNC_GET_CANCEL, RVNC_AUDIO_REPLY
};

static inline uint32_t RVNCMedia32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static inline void RVNCMediaPut32(uint8_t *p, uint32_t value)
{
	p[0] = value >> 24;
	p[1] = value >> 16;
	p[2] = value >> 8;
	p[3] = value;
}

typedef struct {
	unsigned long file;
	char destination[RVNC_MEDIA_PATH];
	char directory[RVNC_MEDIA_PATH];
	char temporary[RVNC_MEDIA_PATH];
} RVNCReceive;

int RVNCShareName(const uint8_t *name, unsigned int length);
int RVNCSharePath(char *path, const char *directory, const char *name);
int RVNCReadPathSetting(const char *name, char *path, unsigned int capacity);
int RVNCReceiveStart(RVNCReceive *receive, const char *destination);
int RVNCReceiveWrite(RVNCReceive *receive, const uint8_t *data, unsigned int size);
int RVNCReceiveFinish(RVNCReceive *receive);
void RVNCReceiveCancel(RVNCReceive *receive);

typedef struct RVNCAudio RVNCAudio;
RVNCAudio *RVNCAudioOpen(int input, unsigned int rate, unsigned int channels);
void RVNCAudioClose(RVNCAudio *audio);
unsigned int RVNCAudioRead(RVNCAudio *audio, uint8_t *packet);
int RVNCAudioPlay(RVNCAudio *audio, const uint8_t *packet, unsigned int size);
int RVNCAudioPump(RVNCAudio *audio);
int RVNCAudioFailed(const RVNCAudio *audio);
int RVNCAudioFallback(RVNCAudio **audio);

#endif
