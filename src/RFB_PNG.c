/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "RFB_Decode.h"
#include <png.h>
#include <stdlib.h>

bool RFBReadPNG(const uint8_t *data, size_t length, RFBPixels dst)
{
	png_image image = { .version = PNG_IMAGE_VERSION };
	if (!png_image_begin_read_from_memory(&image, data, length))
		return false;

	unsigned char *rgb = NULL;
	bool ok = false;
	if (image.width == dst.width && image.height == dst.height) {
		image.format = PNG_FORMAT_RGB;
		rgb = malloc(PNG_IMAGE_SIZE(image));
		static const png_color background = {0};
		ok = rgb && png_image_finish_read(&image, &background, rgb, 0, NULL);
	}
	if (ok) {
		const unsigned char *pixel = rgb;
		for (unsigned int y = 0; y < dst.height; ++y) {
			uint32_t *row = dst.pixels + (size_t)y * dst.stride;
			for (unsigned int x = 0; x < dst.width; ++x, pixel += 3)
				row[x] = (uint32_t)pixel[0] << 16 | (uint32_t)pixel[1] << 8 | pixel[2];
		}
	}
	free(rgb);
	png_image_free(&image);
	return ok;
}
