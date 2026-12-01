/*
 * Copyright (c) 2011-2019 Belledonne Communications SARL.
 *
 * This file is part of bcg729.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

/* lsf_search_demo: encode the 16 deterministic PCM frames from
 * task_support/input.h with the exact LSF search mode enabled, write the
 * G.729 bitstream (<prefix>.g729), the continuously decoded 16 bit little
 * endian PCM (<prefix>.pcm) and the per frame search statistics
 * (<prefix>.csv, LF line endings). */

#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>

#include "bcg729/encoder.h"
#include "bcg729/decoder.h"
#include "bcg729/lsfSearch.h"
#include "task_support/input.h"

#define NB_FRAMES 16
#define CSV_HEADER "frame,L0,L1,L2,L3,cost,leaf_evaluations,pruned_candidates,bound_nodes\n"

static FILE *openSuffix(const char *prefix, const char *suffix)
{
	char path[1024];
	if (snprintf(path, sizeof(path), "%s.%s", prefix, suffix)>=(int)sizeof(path)) return NULL;
	return fopen(path, "wb");
}

int main(int argc, char **argv)
{
	const char *prefix = (argc>1)?argv[1]:"lsf_search_demo";
	bcg729EncoderChannelContextStruct *encoder;
	bcg729DecoderChannelContextStruct *decoder;
	bcg729LSFSearchStats stats;
	FILE *bitStreamFile, *pcmFile, *csvFile;
	unsigned int frame, sample;
	int status = 1;

	encoder = initBcg729EncoderChannel(0); /* VAD disabled: every frame is a voice frame */
	decoder = initBcg729DecoderChannel();
	if (encoder==NULL || decoder==NULL) return 1;

	/* actually enable the exact (slow but optimal) LSF quality mode */
	if (bcg729EncoderSetLSFSearch(encoder, 1)!=0) goto end;

	bitStreamFile = openSuffix(prefix, "g729");
	pcmFile = openSuffix(prefix, "pcm");
	csvFile = openSuffix(prefix, "csv");
	if (bitStreamFile==NULL || pcmFile==NULL || csvFile==NULL) goto end;

	if (fputs(CSV_HEADER, csvFile)<0) goto end;

	for (frame=0; frame<NB_FRAMES; frame++) {
		int16_t inputFrame[80], outputFrame[80];
		uint8_t bitStream[10];
		uint8_t bitStreamLength = 0;

		task_input(frame, inputFrame);
		bcg729Encoder(encoder, inputFrame, bitStream, &bitStreamLength);
		if (bitStreamLength!=10) goto end; /* voice frames are always 80 bits */
		if (bcg729EncoderGetLSFSearchStats(encoder, &stats)!=0 || stats.valid!=1) goto end;

		/* decode the same stream continuously to produce the PCM output */
		bcg729Decoder(decoder, bitStream, bitStreamLength, 0, 0, 0, outputFrame);

		if (fwrite(bitStream, 1, 10, bitStreamFile)!=10) goto end;
		for (sample=0; sample<80; sample++) {
			uint16_t value = (uint16_t)outputFrame[sample]; /* 16 bit little endian */
			if (fputc(value&0xff, pcmFile)==EOF || fputc(value>>8, pcmFile)==EOF) goto end;
		}
		if (fprintf(csvFile, "%u,%u,%u,%u,%u,%"PRIu64",%"PRIu64",%"PRIu64",%"PRIu64"\n",
			frame, stats.parameters[0], stats.parameters[1], stats.parameters[2], stats.parameters[3],
			stats.cost, stats.leaf_evaluations, stats.pruned_candidates, stats.bound_nodes)<0) goto end;
	}

	if (fclose(bitStreamFile)!=0 || fclose(pcmFile)!=0 || fclose(csvFile)!=0) goto end;
	status = 0;
end:
	closeBcg729EncoderChannel(encoder);
	closeBcg729DecoderChannel(decoder);
	return status;
}
