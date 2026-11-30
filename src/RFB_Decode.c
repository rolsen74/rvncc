/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "RFB_Decode.h"

unsigned int RFBGet16(const uint8_t *b)
{
	return ((unsigned int)b[0] << 8) | b[1];
}

uint32_t RFBGet32(const uint8_t *b)
{
	return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
	       ((uint32_t)b[2] << 8) | b[3];
}

static unsigned int smaller(unsigned int a, unsigned int b)
{
	return a < b ? a : b;
}

static RFBPixels region(RFBPixels dst, unsigned int x, unsigned int y,
			unsigned int w, unsigned int h)
{
	return (RFBPixels){dst.pixels + (size_t)y * dst.stride + x, dst.stride, w, h, dst.indexed};
}

static void fill(RFBPixels dst, uint32_t color)
{
	for (unsigned int y = 0; y < dst.height; ++y)
		for (unsigned int x = 0; x < dst.width; ++x)
			dst.pixels[(size_t)y * dst.stride + x] = color;
}

static unsigned int wire_pixel_size(RFBPixels dst, bool compact)
{
	return dst.indexed ? 1 : compact ? 3 : 4;
}

static uint32_t get_color(const uint8_t *bytes, unsigned int size)
{
	switch (size) {
		case 1: return bytes[0];
		case 3: return ((uint32_t)bytes[0] << 16) | ((uint32_t)bytes[1] << 8) | bytes[2];
		default: return RFBGet32(bytes);
	}
}

static bool read_color(RFBInput in, uint32_t *color, unsigned int size)
{
	uint8_t bytes[4];
	if (!in.read(in.context, bytes, size))
		return false;
	*color = get_color(bytes, size);
	return true;
}

static bool read_raw(RFBInput in, RFBPixels dst, bool compact)
{
	uint8_t row[1024];
	unsigned int size = wire_pixel_size(dst, compact);
	for (unsigned int y = 0; y < dst.height; ++y) {
		uint32_t *dest = dst.pixels + (size_t)y * dst.stride;
		for (unsigned int x = 0; x < dst.width;) {
			unsigned int count = smaller(dst.width - x, sizeof(row) / size);
			if (!in.read(in.context, row, count * size))
				return false;
			for (unsigned int n = 0; n < count; ++n)
				dest[x++] = get_color(row + n * size, size);
		}
	}
	return true;
}

bool RFBReadRaw(RFBInput in, RFBPixels dst)
{
	return read_raw(in, dst, false);
}

static bool read_rre(RFBInput in, RFBPixels dst, bool compact)
{
	uint8_t head[4], sub[8];
	uint32_t color;
	unsigned int bytes = wire_pixel_size(dst, false);
	if (!in.read(in.context, head, sizeof(head)) || !read_color(in, &color, bytes))
		return false;
	fill(dst, color);

	uint32_t count = RFBGet32(head);
	uint32_t remaining = dst.width * dst.height;
	if (count > remaining)
		return false;
	for (uint32_t i = 0; i < count; ++i) {
		if (!read_color(in, &color, bytes) || !in.read(in.context, sub, compact ? 4 : 8))
			return false;
		unsigned int x = compact ? sub[0] : RFBGet16(sub);
		unsigned int y = compact ? sub[1] : RFBGet16(sub + 2);
		unsigned int w = compact ? sub[2] : RFBGet16(sub + 4);
		unsigned int h = compact ? sub[3] : RFBGet16(sub + 6);
		if (!w || !h || x + w > dst.width || y + h > dst.height)
			return false;
		uint32_t area = w * h;
		if (area > remaining)
			return false;
		remaining -= area;
		fill(region(dst, x, y, w, h), color);
	}
	return true;
}

bool RFBReadRRE(RFBInput in, RFBPixels dst)
{
	return read_rre(in, dst, false);
}

bool RFBReadCoRRE(RFBInput in, RFBPixels dst)
{
	return read_rre(in, dst, true);
}

bool RFBReadHextile(RFBInput in, RFBPixels dst)
{
	enum { RAW = 1, BACKGROUND = 2, FOREGROUND = 4, SUBRECTS = 8, COLORED = 16 };
	uint32_t bg = 0, fg = 0;
	bool have_bg = false, have_fg = false;
	unsigned int bytes = wire_pixel_size(dst, false);
	for (unsigned int y = 0; y < dst.height; y += 16) {
		for (unsigned int x = 0; x < dst.width; x += 16) {
			uint8_t mask, count;
			RFBPixels tile = region(dst, x, y, smaller(16, dst.width - x),
						smaller(16, dst.height - y));
			if (!in.read(in.context, &mask, 1))
				return false;
			if (mask & RAW) {
				have_bg = have_fg = false;
				if (!RFBReadRaw(in, tile))
					return false;
				continue;
			}
			if (mask & BACKGROUND)
				have_bg = read_color(in, &bg, bytes);
			if (!have_bg)
				return false;
			if (mask & FOREGROUND) {
				have_fg = read_color(in, &fg, bytes);
				if (!have_fg)
					return false;
			}
			fill(tile, bg);
			if (!(mask & SUBRECTS))
				continue;
			if (!in.read(in.context, &count, 1))
				return false;
			if (mask & COLORED)
				have_fg = false;
			for (unsigned int i = 0; i < count; ++i) {
				uint32_t color = fg;
				uint8_t xywh[2];
				if ((mask & COLORED) ? !read_color(in, &color, bytes) : !have_fg)
					return false;
				if (!in.read(in.context, xywh, sizeof(xywh)))
					return false;
				unsigned int sx = xywh[0] >> 4, sy = xywh[0] & 15;
				unsigned int w = (xywh[1] >> 4) + 1, h = (xywh[1] & 15) + 1;
				if (sx + w > tile.width || sy + h > tile.height)
					return false;
				fill(region(tile, sx, sy, w, h), color);
			}
		}
	}
	return true;
}

static bool read_packed(RFBInput in, RFBPixels tile, const uint32_t *palette,
			unsigned int count)
{
	if (count < 2 || count > 16)
		return false;
	unsigned int bits = count <= 2 ? 1 : count <= 4 ? 2 : 4;
	unsigned int row_size = (tile.width * bits + 7) / 8;
	unsigned int mask = (1U << bits) - 1;
	uint8_t row[32];
	for (unsigned int y = 0; y < tile.height; ++y) {
		if (!in.read(in.context, row, row_size))
			return false;
		for (unsigned int x = 0; x < tile.width; ++x) {
			unsigned int pos = x * bits;
			unsigned int index = (row[pos / 8] >> (8 - bits - pos % 8)) & mask;
			if (index >= count)
				return false;
			tile.pixels[(size_t)y * tile.stride + x] = palette[index];
		}
	}
	return true;
}

static bool read_run_length(RFBInput in, unsigned int remaining, unsigned int *length)
{
	uint8_t part;
	do {
		if (!in.read(in.context, &part, 1) || part > remaining - *length)
			return false;
		*length += part;
	} while (part == 255);
	return true;
}

static bool read_runs(RFBInput in, RFBPixels tile, const uint32_t *palette,
		      unsigned int count)
{
	unsigned int end = tile.width * tile.height;
	unsigned int bytes = wire_pixel_size(tile, true);
	for (unsigned int pos = 0; pos < end;) {
		uint32_t color;
		unsigned int length = 1;
		bool has_length = true;
		if (count) {
			uint8_t code;
			if (!in.read(in.context, &code, 1) || (code & 127) >= count)
				return false;
			color = palette[code & 127];
			has_length = (code & 128) != 0;
		} else if (!read_color(in, &color, bytes)) {
			return false;
		}
		if (has_length && !read_run_length(in, end - pos, &length))
			return false;
		for (unsigned int last = pos + length; pos < last; ++pos)
			tile.pixels[(size_t)(pos / tile.width) * tile.stride + pos % tile.width] = color;
	}
	return true;
}

bool RFBReadTileRLE(RFBInput in, RFBPixels dst, bool zrle)
{
	uint32_t palette[127];
	unsigned int palette_size = 0;
	unsigned int size = zrle ? 64 : 16;
	unsigned int bytes = wire_pixel_size(dst, true);
	for (unsigned int y = 0; y < dst.height; y += size) {
		for (unsigned int x = 0; x < dst.width; x += size) {
			RFBPixels tile = region(dst, x, y, smaller(size, dst.width - x),
						smaller(size, dst.height - y));
			uint8_t mode;
			if (!in.read(in.context, &mode, 1))
				return false;
			if (mode == 0) {
				if (!read_raw(in, tile, true))
					return false;
				continue;
			}
			if (mode == 128) {
				if (!read_runs(in, tile, NULL, 0))
					return false;
				continue;
			}
			if (mode == 1) {
				uint32_t color;
				if (!read_color(in, &color, bytes))
					return false;
				fill(tile, color);
				continue;
			}
			if (mode == 127 || mode == 129) {
				if (zrle || palette_size < 2)
					return false;
			} else {
				if (mode > 16 && mode < 127)
					return false;
				palette_size = mode & 127;
				for (unsigned int i = 0; i < palette_size; ++i)
					if (!read_color(in, &palette[i], bytes))
						return false;
			}
			if (mode < 128) {
				if (!read_packed(in, tile, palette, palette_size))
					return false;
			} else if (!read_runs(in, tile, palette, palette_size)) {
				return false;
			}
		}
	}
	return true;
}

bool RFBReadTightPixels(RFBInput in, RFBPixels dst, unsigned int filter,
	const uint32_t *palette, unsigned int colors)
{
	uint8_t row[2048 * 3];
	unsigned int bytes = wire_pixel_size(dst, true);
	unsigned int row_size = dst.width * (filter == 1 ? 1 : bytes);
	if (dst.width > 2048 || (filter == 2 && dst.indexed))
		return false;
	if (filter == 1 && colors == 2)
		row_size = (dst.width + 7) / 8;

	for (unsigned int y = 0; y < dst.height; ++y) {
		uint32_t *out = dst.pixels + (size_t)y * dst.stride;
		if (!in.read(in.context, row, row_size))
			return false;
		for (unsigned int x = 0; x < dst.width; ++x) {
			if (filter == 1) {
				unsigned int index = colors == 2 ? (row[x / 8] >> (7 - x % 8)) & 1 : row[x];
				if (index >= colors)
					return false;
				out[x] = palette[index];
			} else if (filter == 2) {
				uint32_t left = x ? out[x - 1] : 0;
				uint32_t above = y ? dst.pixels[(size_t)(y - 1) * dst.stride + x] : 0;
				uint32_t above_left = x && y ? dst.pixels[(size_t)(y - 1) * dst.stride + x - 1] : 0;
				uint32_t color = 0;
				for (unsigned int c = 0; c < 3; ++c) {
					unsigned int shift = 16 - c * 8;
					int predict = (int)((left >> shift) & 255) + (int)((above >> shift) & 255)
						- (int)((above_left >> shift) & 255);
					if (predict < 0)
						predict = 0;
					if (predict > 255)
						predict = 255;
					color = (color << 8) | ((predict + row[x * 3 + c]) & 255);
				}
				out[x] = color;
			} else {
				out[x] = get_color(row + x * bytes, bytes);
			}
		}
	}
	return true;
}
