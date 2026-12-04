/*
 * gen_parity.c
 *
 * Generates one-frame legal DV clips whose even display rows are pure
 * red and whose odd display rows are pure blue.  The alternating row
 * colours make any field deinterleave mistake visible: the even field
 * and the odd field must not come out identical.
 *
 * Usage: gen_parity <isPAL 0|1> <output.dv>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libdv/dv.h>

#define W 720

int main(int argc, char **argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: %s <isPAL> <output.dv>\n", argv[0]);
		return 2;
	}
	int pal = atoi(argv[1]);
	int height = pal ? 576 : 480;
	size_t frame_size = pal ? 144000 : 120000;

	/* The scalar put_bits() in the encoder touches up to three bytes on
	 * its final call, so give dv_encode_full_frame a few bytes of slack
	 * past the logical frame; only frame_size bytes are stored. */
	uint8_t *rgb = malloc((size_t)W * height * 3);
	uint8_t *out = calloc(1, frame_size + 8);
	if (!rgb || !out)
		return 2;

	static const uint8_t red[3] = { 255, 0, 0 };
	static const uint8_t blue[3] = { 0, 0, 255 };

	for (int y = 0; y < height; ++y) {
		const uint8_t *row = (y & 1) ? blue : red;
		for (int x = 0; x < W; ++x)
			memcpy(rgb + ((size_t)y * W + x) * 3, row, 3);
	}

	dv_encoder_t *enc = dv_encoder_new(0, 0, 0);
	if (!enc)
		return 2;
	enc->isPAL = pal;
	enc->vlc_encode_passes = 3;
	enc->static_qno = 0;
	enc->force_dct = DV_DCT_AUTO;

	uint8_t *in[1] = { rgb };
	if (dv_encode_full_frame(enc, in, e_dv_color_rgb, out) < 0) {
		fprintf(stderr, "encode failed\n");
		return 1;
	}

	FILE *f = fopen(argv[2], "wb");
	if (!f) {
		perror(argv[2]);
		return 2;
	}
	if (fwrite(out, 1, frame_size, f) != frame_size) {
		fprintf(stderr, "short write\n");
		return 1;
	}
	fclose(f);

	dv_encoder_free(enc);
	free(rgb);
	free(out);
	fprintf(stderr, "wrote %s (%s, %zu bytes)\n", argv[2],
	        pal ? "PAL 4:2:0" : "NTSC 4:1:1", frame_size);
	return 0;
}
