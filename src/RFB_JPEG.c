/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "RFB_Decode.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <jpeglib.h>

struct JPEGDecoder {
	struct jpeg_decompress_struct jpeg;
	struct jpeg_error_mgr errors;
	jmp_buf failure;
};

static void JPEGError(j_common_ptr jpeg)
{
	struct JPEGDecoder *decoder = jpeg->client_data;
	longjmp(decoder->failure, 1);
}

bool RFBReadJPEG(const uint8_t *data, size_t length, RFBPixels dst)
{
	struct JPEGDecoder *decoder = calloc(1, sizeof(*decoder));
	if (!decoder)
		return false;
	struct jpeg_decompress_struct *jpeg = &decoder->jpeg;
	jpeg->client_data = decoder;
	jpeg->err = jpeg_std_error(&decoder->errors);
	decoder->errors.error_exit = JPEGError;
	if (setjmp(decoder->failure)) {
		jpeg_destroy_decompress(jpeg);
		free(decoder);
		return false;
	}

	bool ok = false;
	jpeg_create_decompress(jpeg);
	jpeg_mem_src(jpeg, data, length);
	if (jpeg_read_header(jpeg, TRUE) != JPEG_HEADER_OK ||
	    jpeg->image_width != dst.width || jpeg->image_height != dst.height ||
	    dst.indexed || dst.width > 2048)
		goto done;

	jpeg->out_color_space = JCS_RGB;
	jpeg_start_decompress(jpeg);
	uint8_t row[2048 * 3];
	JSAMPROW rows[] = {row};
	for (unsigned int y = 0; y < dst.height; ++y) {
		if (jpeg_read_scanlines(jpeg, rows, 1) != 1)
			goto done;
		uint32_t *pixels = dst.pixels + (size_t)y * dst.stride;
		for (unsigned int x = 0; x < dst.width; ++x)
			pixels[x] = ((uint32_t)row[3*x] << 16) | ((uint32_t)row[3*x+1] << 8) | row[3*x+2];
	}
	ok = jpeg_finish_decompress(jpeg) && !decoder->errors.num_warnings;

done:
	jpeg_destroy_decompress(jpeg);
	free(decoder);
	return ok;
}
