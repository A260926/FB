/*
 * Example: capture two pictures with h261_rtp_capture_picture() and write
 * the RFC 2032 packets to a file.  Each packet is stored as a 4 byte
 * big-endian length followed by the RTP packet bytes.
 *
 * usage: rtp_capture <output file>
 */

#include "task_support/fixture.h"
#include "h261_rtp.h"
#include <stdio.h>
#include <stdint.h>

static FILE *g_out;
static int g_write_failed;

static void emit_packet(const uint8_t *packet, size_t bytes, void *opaque)
{
	uint8_t len[4];
	(void)opaque;
	len[0] = (uint8_t)(bytes >> 24);
	len[1] = (uint8_t)(bytes >> 16);
	len[2] = (uint8_t)(bytes >> 8);
	len[3] = (uint8_t)(bytes & 0xff);
	if (fwrite(len, 1, 4, g_out) != 4 || fwrite(packet, 1, bytes, g_out) != bytes)
		g_write_failed = 1;
}

int main(int argc, char **argv)
{
	h261_context_t *ctx;
	h261_rtp_picture_t *picture;
	uint16_t sequence;
	uint32_t ssrc = 0x26100001, timestamp = 0;
	int frame, w, h, failed = 0;

	if (argc != 2)
	{
		fprintf(stderr, "usage: %s <output file>\n", argv[0]);
		return 1;
	}
	g_out = fopen(argv[1], "wb");
	if (!g_out)
	{
		fprintf(stderr, "error: unable to open '%s' for writing\n", argv[1]);
		return 1;
	}

	ctx = make_context(H261_SOURCE_FORMAT_QCIF);
	if (!ctx)
	{
		fclose(g_out);
		return 1;
	}
	w = ctx->s_current_frame.i_width;
	h = ctx->s_current_frame.i_height;

	sequence = 0;
	for (frame = 0; frame < 2 && !failed; frame++)
	{
		prepare_picture(ctx, frame);
		picture = NULL;
		if (h261_rtp_capture_picture(ctx, &picture) || !picture)
		{
			fprintf(stderr, "error: capture failed on frame %d\n", frame);
			failed = 1;
			break;
		}
		if (h261_rtp_packetize(picture, 1400, ssrc, timestamp, &sequence, emit_packet, NULL))
		{
			fprintf(stderr, "error: packetize failed on frame %d\n", frame);
			failed = 1;
		}
		h261_rtp_picture_free(picture);
		/* keep the elementary stream writer and the reference in the
		 * classic caller state for the next picture */
		h261_bitstream_advance(&ctx->s_bitstream);
		memcpy(ctx->s_reference_frame.pui8_Y, ctx->s_reconstructed_frame.pui8_Y, (size_t)w * h);
		memcpy(ctx->s_reference_frame.pui8_Cb, ctx->s_reconstructed_frame.pui8_Cb, (size_t)w * h / 4);
		memcpy(ctx->s_reference_frame.pui8_Cr, ctx->s_reconstructed_frame.pui8_Cr, (size_t)w * h / 4);
		timestamp += 3003; /* 90 kHz clock at ~29.97 Hz */
	}

	free_context(ctx);
	if (fclose(g_out))
		failed = 1;
	if (g_write_failed)
		failed = 1;
	return failed ? 1 : 0;
}
