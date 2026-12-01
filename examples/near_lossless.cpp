/*
	File:		examples/near_lossless.cpp

	Build one near-lossless ALAC packet for x[i] = (i % 3) - 1, write it to the
	file named on the command line, and print the size comparison against the
	ordinary lossless encoder plus the largest decoded error.

	The produced file is a plain ALAC mono packet: the untouched ALACDecoder
	reads it exactly as it would read a legacy packet.
*/

#include "ALACEncoder.h"
#include "ALACDecoder.h"
#include "ALACBitUtilities.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

static AudioFormatDescription pcmFormat()
{
	AudioFormatDescription f;
	memset(&f, 0, sizeof(f));
	f.mSampleRate = 16000;
	f.mFormatID = kALACFormatLinearPCM;
	f.mFormatFlags = kALACFormatFlagIsSignedInteger | kALACFormatFlagIsPacked;
	f.mBytesPerPacket = 2;
	f.mFramesPerPacket = 1;
	f.mBytesPerFrame = 2;
	f.mChannelsPerFrame = 1;
	f.mBitsPerChannel = 16;
	return f;
}

static AudioFormatDescription alacFormat()
{
	AudioFormatDescription f;
	memset(&f, 0, sizeof(f));
	f.mSampleRate = 16000;
	f.mFormatID = kALACFormatAppleLossless;
	f.mFormatFlags = 1;
	f.mFramesPerPacket = 4096;
	f.mChannelsPerFrame = 1;
	return f;
}

int main(int argc, char ** argv)
{
	if (argc != 2)
	{
		fprintf(stderr, "usage: %s <output-packet-file>\n", argv[0]);
		return 1;
	}

	const uint32_t kSamples = 4096;
	std::vector<int16_t> input(kSamples);
	for (uint32_t i = 0; i < kSamples; i++)
		input[i] = (int16_t)((int32_t)(i % 3) - 1);

	AudioFormatDescription pcm = pcmFormat();
	AudioFormatDescription alac = alacFormat();

	/* Old (lossless) encoder for reference. */
	ALACEncoder oldEncoder;
	if (oldEncoder.InitializeEncoder(alac) != ALAC_noErr)
	{
		fprintf(stderr, "old InitializeEncoder failed\n");
		return 2;
	}
	std::vector<unsigned char> oldPacket(300000, 0);
	int32_t oldBytes = (int32_t)(input.size() * 2);
	if (oldEncoder.Encode(pcm, alac, (unsigned char *)input.data(),
						  oldPacket.data(), &oldBytes) != ALAC_noErr)
	{
		fprintf(stderr, "old Encode failed\n");
		return 3;
	}

	/* Near-lossless encoder: at most one LSB per sample, 64 beam paths. */
	ALACEncoder encoder;
	if (encoder.SetNearLossless(1, 64) != ALAC_noErr)
	{
		fprintf(stderr, "SetNearLossless failed\n");
		return 4;
	}
	if (encoder.InitializeEncoder(alac) != ALAC_noErr)
	{
		fprintf(stderr, "InitializeEncoder failed\n");
		return 5;
	}

	std::vector<unsigned char> packet(300000, 0);
	int32_t bytes = (int32_t)(input.size() * 2);
	if (encoder.Encode(pcm, alac, (unsigned char *)input.data(), packet.data(), &bytes) != ALAC_noErr)
	{
		fprintf(stderr, "near lossless Encode failed\n");
		return 6;
	}
	if (bytes <= 0)
	{
		fprintf(stderr, "near lossless Encode produced no bytes\n");
		return 7;
	}

	FILE * out = fopen(argv[1], "wb");
	if (out == NULL)
	{
		fprintf(stderr, "cannot open %s\n", argv[1]);
		return 8;
	}
	if (fwrite(packet.data(), 1, (size_t)bytes, out) != (size_t)bytes)
	{
		fclose(out);
		fprintf(stderr, "short write to %s\n", argv[1]);
		return 9;
	}
	fclose(out);

	/* Decode with the untouched decoder and measure the error. */
	unsigned char cookie[256];
	uint32_t cookieSize = sizeof(cookie);
	memset(cookie, 0, sizeof(cookie));
	encoder.GetMagicCookie(cookie, &cookieSize);

	ALACDecoder decoder;
	if (decoder.Init(cookie, cookieSize) != ALAC_noErr)
	{
		fprintf(stderr, "decoder Init failed\n");
		return 10;
	}
	std::vector<int16_t> decoded(input.size() + 64, 0);
	BitBuffer bits;
	BitBufferInit(&bits, packet.data(), (uint32_t)bytes);
	uint32_t got = 0;
	if (decoder.Decode(&bits, (uint8_t *)decoded.data(), (uint32_t)input.size(), 1, &got) != ALAC_noErr ||
		got != input.size())
	{
		fprintf(stderr, "decoder failed\n");
		return 11;
	}

	unsigned worst = 0;
	for (uint32_t i = 0; i < input.size(); i++)
	{
		int d = (int)decoded[i] - (int)input[i];
		if (d < 0)
			d = -d;
		if ((unsigned)d > worst)
			worst = (unsigned)d;
	}

	printf("near_lossless frames=%u bytes=%d old_bytes=%d max_error=%u\n",
		   (unsigned)input.size(), bytes, oldBytes, worst);
	if ((unsigned)bytes >= (unsigned)oldBytes)
	{
		fprintf(stderr, "near lossless packet is not smaller than the lossless one\n");
		return 12;
	}
	if (worst > 1)
	{
		fprintf(stderr, "error bound violated: %u\n", worst);
		return 13;
	}
	return 0;
}
