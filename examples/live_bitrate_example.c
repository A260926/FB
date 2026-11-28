/* SPDX-License-Identifier: MIT */
/*
 * Live bitrate example for the VisualOn AAC-LC encoder.
 *
 * Generates interleaved stereo PCM with a fixed integer generator (no audio
 * device and no external data), switches the target bitrate at frame 32 and
 * frame 64 through VO_PID_AAC_LIVE_BITRATE, writes one continuous ADTS file
 * and reports the frames at which each new bitrate actually takes effect.
 *
 * Build (see README):
 *   sh devcheck/build.sh examples/live_bitrate_example.c \
 *       devcheck/build/live_bitrate_example
 * Run:
 *   ./devcheck/build/live_bitrate_example [out.aac]
 */
#include <voAAC.h>
#include <cmnMemory.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAMPLE_RATE   44100
#define CHANNELS      2
#define FRAME_SAMPLES 1024                       /* one AAC frame per channel */
#define TOTAL_FRAMES  96
#define BITRATE_LOW   64000
#define BITRATE_HIGH 128000

/* deterministic integer PCM source, no device or file input required */
static short next_sample(unsigned int *state)
{
	*state = 1664525u * (*state) + 1013904223u;   /* Numerical Recipes LCG */
	return (short)((int)(*state >> 17) - 16384);
}

int main(int argc, char **argv)
{
	const char *out_path = (argc > 1) ? argv[1] : "live_bitrate.aac";
	VO_AUDIO_CODECAPI api;
	VO_MEM_OPERATOR mem;
	VO_CODEC_INIT_USERDATA user;
	VO_HANDLE handle = NULL;
	AACENC_PARAM param;
	FILE *fp;
	short pcm[FRAME_SAMPLES * CHANNELS];
	unsigned char adts[8192];
	unsigned int rng = 0x13579BDFu;
	int frame;
	int current_bitrate = BITRATE_LOW;
	int last_reported = -1;

	voGetAACEncAPI(&api);
	mem.Alloc = cmnMemAlloc;
	mem.Copy = cmnMemCopy;
	mem.Free = cmnMemFree;
	mem.Set = cmnMemSet;
	mem.Check = cmnMemCheck;

	memset(&user, 0, sizeof(user));
	user.memflag = VO_IMF_USERMEMOPERATOR;
	user.memData = &mem;
	if (api.Init(&handle, VO_AUDIO_CodingAAC, &user) != VO_ERR_NONE) {
		fprintf(stderr, "encoder init failed\n");
		return 1;
	}

	memset(&param, 0, sizeof(param));
	param.sampleRate = SAMPLE_RATE;
	param.bitRate = BITRATE_LOW;
	param.nChannels = CHANNELS;
	param.adtsUsed = 1;
	if (api.SetParam(handle, VO_PID_AAC_ENCPARAM, &param) != VO_ERR_NONE) {
		fprintf(stderr, "encoder parameter setup failed\n");
		return 1;
	}

	fp = fopen(out_path, "wb");
	if (fp == NULL) {
		perror("fopen");
		return 1;
	}

	printf("writing %d ADTS frames to %s (%d Hz, %d channels)\n",
	       TOTAL_FRAMES, out_path, SAMPLE_RATE, CHANNELS);

	for (frame = 0; frame < TOTAL_FRAMES; frame++) {
		VO_CODECBUFFER in = {0};
		VO_CODECBUFFER out = {0};
		VO_AUDIO_OUTPUTINFO info;
		VO_S32 requested;
		VO_S32 effective;
		int i;

		/* 1-based frame numbers for the switch points */
		if (frame == 31)
			requested = BITRATE_HIGH;          /* takes effect at frame 32 */
		else if (frame == 63)
			requested = BITRATE_LOW;           /* takes effect at frame 64 */
		else
			requested = 0;

		if (requested != 0) {
			/* deferred: applied before the next complete frame is encoded */
			if (api.SetParam(handle, VO_PID_AAC_LIVE_BITRATE,
			                 &requested) != VO_ERR_NONE) {
				fprintf(stderr, "live bitrate request %d rejected\n",
				        (int)requested);
				return 1;
			}
			printf("frame %3d: requested %d bit/s\n",
			       frame + 1, (int)requested);
		}

		for (i = 0; i < FRAME_SAMPLES * CHANNELS; i++)
			pcm[i] = next_sample(&rng);

		in.Buffer = (unsigned char *)pcm;
		in.Length = (unsigned)sizeof(pcm);
		if (api.SetInputData(handle, &in) != VO_ERR_NONE) {
			fprintf(stderr, "SetInputData failed\n");
			return 1;
		}

		out.Buffer = adts;
		out.Length = sizeof(adts);
		memset(&info, 0, sizeof(info));
		if (api.GetOutputData(handle, &out, &info) != VO_ERR_NONE) {
			fprintf(stderr, "GetOutputData failed\n");
			return 1;
		}

		if (api.GetParam(handle, VO_PID_AAC_LIVE_BITRATE,
		                 &effective) != VO_ERR_NONE) {
			fprintf(stderr, "GetParam failed\n");
			return 1;
		}
		if ((int)effective != last_reported) {
			printf("frame %3d: effective bitrate is now %d bit/s\n",
			       frame + 1, (int)effective);
			last_reported = (int)effective;
		}
		current_bitrate = (int)effective;

		if (fwrite(adts, 1, out.Length, fp) != out.Length) {
			perror("fwrite");
			return 1;
		}
	}

	fclose(fp);
	api.Uninit(handle);

	printf("done: final effective bitrate %d bit/s\n", current_bitrate);
	return 0;
}
