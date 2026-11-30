/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef RVNC_RFB_DECODE_H
#define RVNC_RFB_DECODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum RFBEncoding {
	RFB_RAW = 0,
	RFB_COPYRECT = 1,
	RFB_RRE = 2,
	RFB_CORRE = 4,
	RFB_HEXTILE = 5,
	RFB_ZLIB = 6,
	RFB_TIGHT = 7,
	RFB_TIGHT_PNG = -260,
	RFB_TIGHT_NO_ZLIB = -317,
	RFB_EXT_DESKTOP_SIZE = -308,
	RFB_EXT_CLIPBOARD = (int32_t)0xc0a1e5ceU,
	RFB_JPEG_QUALITY_8 = -24,
	RFB_TRLE = 15,
	RFB_ZRLE = 16,
	RFB_CURSOR = -239,
	RFB_DESKTOP_SIZE = -223,
	RFB_LAST_RECT = -224,
};

typedef struct {
	bool (*read)(void *context, void *out, size_t length);
	void *context;
} RFBInput;

typedef struct {
	uint32_t *pixels;
	unsigned int stride, width, height;
	bool indexed;
} RFBPixels;

unsigned int RFBGet16(const uint8_t *bytes);
uint32_t RFBGet32(const uint8_t *bytes);
bool RFBReadRaw(RFBInput in, RFBPixels pixels);
bool RFBReadRRE(RFBInput in, RFBPixels pixels);
bool RFBReadCoRRE(RFBInput in, RFBPixels pixels);
#ifdef HAVE_PNG
bool RFBReadPNG(const uint8_t *data, size_t length, RFBPixels pixels);
#endif
bool RFBReadHextile(RFBInput in, RFBPixels pixels);
bool RFBReadTileRLE(RFBInput in, RFBPixels pixels, bool zrle);

bool RFBReadTightPixels(RFBInput in, RFBPixels pixels, unsigned int filter,
	const uint32_t *palette, unsigned int colors);
#ifdef HAVE_JPEG
bool RFBReadJPEG(const uint8_t *data, size_t length, RFBPixels pixels);
#endif

#endif
