/*
 * examples/repack.c
 *
 * Demonstrates Atrac9Repack on a synthetic 12-frame dual-mono ATRAC9 stream
 * built with task_support/fixture.h (six original superframes of 2 frames,
 * original config SuperframeIndex=1 / FrameBytes=128).
 *
 * Usage:
 *   repack-example <output.at9> <output.pcm> [target_superframe_index]
 *
 *   <output.at9>   receives the 4-byte output config prefix followed by the
 *                  regrouped compressed superframe packets.
 *   <output.pcm>   receives the 12 decoded frames as interleaved 16-bit
 *                  little-endian PCM (12 * 64 samples * 2 channels * 2 bytes
 *                  = 3072 bytes).
 *   target index   optional 0..3 (1/2/4/8 frames per output superframe),
 *                  default 0 (one frame per superframe; every frame becomes a
 *                  new-superframe first frame and loses time prediction).
 *
 * The regrouped stream is decoded back through the original public LibAtrac9
 * decoder so the written PCM is the sample-identical reconstruction.
 * Only C and the system C library are used.
 */

#include "C/src/libatrac9.h"
#include "task_support/fixture.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FRAME_COUNT 12
#define CHANNELS 2
#define FRAME_SAMPLES 64
#define ORIG_FRAME_BYTES_CONFIG 128 /* fixture_config writes raw 127 -> 128 */
#define ORIG_FRAMES_PER_SF 2
#define ORIG_SUPERFRAME_BYTES (ORIG_FRAME_BYTES_CONFIG * ORIG_FRAMES_PER_SF)
#define SOURCE_SUPERFRAME_COUNT (FRAME_COUNT / ORIG_FRAMES_PER_SF)

static int write_file(const char *path, const void *data, size_t bytes)
{
	FILE *f = fopen(path, "wb");
	if (!f) {
		fprintf(stderr, "repack-example: cannot open '%s' for writing\n", path);
		return -1;
	}
	if (bytes && fwrite(data, 1, bytes, f) != bytes) {
		fprintf(stderr, "repack-example: short write to '%s'\n", path);
		fclose(f);
		return -1;
	}
	if (fclose(f) != 0) {
		fprintf(stderr, "repack-example: close failed for '%s'\n", path);
		return -1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	const char *at9_path;
	const char *pcm_path;
	unsigned target_index = 0;
	unsigned char input_config[4];
	unsigned char output_config[4];
	unsigned char input[SOURCE_SUPERFRAME_COUNT * ORIG_SUPERFRAME_BYTES];
	unsigned char frame_buffer[1024];
	unsigned char *output = NULL;
	size_t output_capacity = 1u << 20;
	size_t output_bytes = 0;
	void *decoder = NULL;
	short pcm[CHANNELS * FRAME_SAMPLES];
	FILE *pcm_file = NULL;
	size_t pcm_written = 0;
	int frame;
	int rc = 1;

	if (argc < 3 || argc > 4) {
		fprintf(stderr,
			"Usage: %s <output.at9> <output.pcm> [target_superframe_index=0..3]\n"
			"\n"
			"ReGroups 12 frames of synthetic dual-mono ATRAC9 audio and writes\n"
			"the config-prefixed compressed stream plus 3072 bytes of decoded PCM.\n",
			argv[0]);
		return 2;
	}
	at9_path = argv[1];
	pcm_path = argv[2];
	if (argc == 4) {
		char *end = NULL;
		long v = strtol(argv[3], &end, 10);
		if (end == argv[3] || *end != '\0' || v < 0 || v > 3) {
			fprintf(stderr, "repack-example: target index must be 0..3\n");
			return 2;
		}
		target_index = (unsigned)v;
	}

	/* Build the original 12-frame dual-mono stream: even frames are
	   independent first frames, odd frames reuse bands and predict SF. */
	fixture_config(input_config, CHANNELS, 1 /* original SuperframeIndex */);
	memset(input, 0, sizeof(input));
	for (frame = 0; frame < FRAME_COUNT; ++frame) {
		unsigned char *dst = input + (size_t)(frame / ORIG_FRAMES_PER_SF)
		                         * ORIG_SUPERFRAME_BYTES;
		size_t used = 0;
		if ((frame & 1) == 0) {
			size_t n = fixture_frame(frame_buffer, CHANNELS, 1, (unsigned)frame);
			/* First frame of the source superframe sits at offset 0. */
			memcpy(dst, frame_buffer, n);
		} else {
			/* Second frame follows the first frame's actual length. The
			   first frame length is deterministic (38 bytes for this fixture
			   on this config); recompute it instead of assuming. */
			unsigned char first[1024];
			size_t first_len = fixture_frame(first, CHANNELS, 1,
			                                 (unsigned)(frame - 1));
			size_t n = fixture_predictive_frame(frame_buffer, CHANNELS,
			                                   (unsigned)frame);
			memcpy(dst + first_len, frame_buffer, n);
			used = first_len + n;
		}
		(void)used;
	}

	output = malloc(output_capacity);
	if (!output) {
		fprintf(stderr, "repack-example: out of memory\n");
		goto cleanup;
	}

	if (Atrac9Repack(input_config, input, sizeof(input), target_index,
	                 output, output_capacity, &output_bytes,
	                 output_config) != 0) {
		fprintf(stderr, "repack-example: Atrac9Repack failed for target %u\n",
		        target_index);
		goto cleanup;
	}

	/* Compressed artifact: 4-byte config prefix + raw target packets. */
	{
		unsigned char *artifact = malloc(4 + output_bytes);
		if (!artifact) {
			fprintf(stderr, "repack-example: out of memory\n");
			goto cleanup;
		}
		memcpy(artifact, output_config, 4);
		memcpy(artifact + 4, output, output_bytes);
		if (write_file(at9_path, artifact, 4 + output_bytes) != 0) {
			free(artifact);
			goto cleanup;
		}
		free(artifact);
	}

	/* Decode the regrouped stream with the original public decoder and
	   write exactly the 12 frames of interleaved PCM. */
	decoder = Atrac9GetHandle();
	if (!decoder || Atrac9InitDecoder(decoder, output_config) != 0) {
		fprintf(stderr, "repack-example: decoder init failed\n");
		goto cleanup;
	}

	pcm_file = fopen(pcm_path, "wb");
	if (!pcm_file) {
		fprintf(stderr, "repack-example: cannot open '%s' for writing\n", pcm_path);
		goto cleanup;
	}

	{
		unsigned target_frames = 1u << target_index;
		unsigned frame_bytes_field =
			((unsigned)output_config[2] << 3) | (output_config[3] >> 5);
		unsigned new_frame_bytes = frame_bytes_field + 1;
		size_t packet_bytes = (size_t)new_frame_bytes * target_frames;
		size_t packet_offset = 0;
		unsigned current_target_sf = 0;
		int g;
		for (g = 0; g < FRAME_COUNT; ++g) {
			const unsigned char *packet;
			int used_bytes = 0;
			if ((unsigned)g % target_frames == 0) {
				current_target_sf = (unsigned)g / target_frames;
				packet_offset = 0;
			}
			packet = output + (size_t)current_target_sf * packet_bytes;
			if (Atrac9Decode(decoder, packet + packet_offset, pcm,
			                 &used_bytes) != 0) {
				fprintf(stderr, "repack-example: decode frame %d failed\n", g);
				goto cleanup;
			}
			if (fwrite(pcm, sizeof(short), CHANNELS * FRAME_SAMPLES, pcm_file)
			    != CHANNELS * FRAME_SAMPLES) {
				fprintf(stderr, "repack-example: PCM write failed\n");
				goto cleanup;
			}
			pcm_written += sizeof(short) * CHANNELS * FRAME_SAMPLES;
			packet_offset += (size_t)used_bytes;
		}
	}

	if (fclose(pcm_file) != 0) {
		pcm_file = NULL;
		fprintf(stderr, "repack-example: PCM close failed\n");
		goto cleanup;
	}
	pcm_file = NULL;

	if (pcm_written != 3072) {
		fprintf(stderr, "repack-example: expected 3072 PCM bytes, wrote %zu\n",
		        pcm_written);
		goto cleanup;
	}

	printf("repack-example: 12 dual-mono frames regrouped to target_index=%u "
	       "(%u frames/superframe)\n", target_index, 1u << target_index);
	printf("repack-example: config %02x %02x %02x %02x, compressed payload %zu bytes "
	       "-> %s\n", output_config[0], output_config[1], output_config[2],
	       output_config[3], output_bytes, at9_path);
	printf("repack-example: decoded PCM %zu bytes -> %s\n", pcm_written, pcm_path);
	rc = 0;

cleanup:
	if (pcm_file) fclose(pcm_file);
	if (decoder) Atrac9ReleaseHandle(decoder);
	free(output);
	return rc;
}
