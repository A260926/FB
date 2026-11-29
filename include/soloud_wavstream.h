/*
SoLoud audio engine
Copyright (c) 2013-2018 Jari Komppa

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

   1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.

   2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.

   3. This notice may not be removed or altered from any source
   distribution.
*/

#ifndef SOLOUD_WAVSTREAM_H
#define SOLOUD_WAVSTREAM_H

#include <stdio.h>
#include "soloud.h"

struct stb_vorbis;
#ifndef dr_flac_h
struct drflac;
#endif
#ifndef dr_mp3_h
struct drmp3;
#endif
#ifndef dr_wav_h
struct drwav;
#endif

namespace SoLoud
{
	class WavStream;
	class File;

	// Bidirectional playback tuning. The per-voice PCM window never holds
	// more than DIRECTION_WINDOW_FRAMES source frames, and disk/memory reads
	// are issued in fixed DIRECTION_READ_BLOCK-frame pieces.
	enum WavStreamDirectionLimits
	{
		DIRECTION_WINDOW_FRAMES = 2048,
		DIRECTION_READ_BLOCK = 512,
		// Fractional bits of the x coordinate; matches the mixer's 20-bit
		// resampler fixed-point step.
		DIR_FRAC_BITS = 20
	};

	class WavStreamInstance : public AudioSourceInstance
	{
		WavStream *mParent;
		unsigned int mOffset;
		File *mFile;
		union codec
		{
			stb_vorbis *mOgg;
			drflac *mFlac;
			drmp3 *mMp3;
			drwav *mWav;
		} mCodec;
		unsigned int mOggFrameSize;
		unsigned int mOggFrameOffset;
		float **mOggOutputs;

		// Bidirectional playback state. Only used after a successful
		// setWavDirection(); the legacy path above is untouched until then.
		// Fixed-size PCM window (max DIRECTION_WINDOW_FRAMES source frames).
		// Interleaved float, one entry per source sample.
		float *mDirWindow;
		// Fixed-size scratch for one raw 512-frame block read from the decoder.
		unsigned char *mDirRaw;
		// Source-frame index of mDirWindow[0]; mDirWindowValid==0 means empty.
		unsigned int mDirWindowStart;
		// Number of valid frames currently held in the window.
		unsigned int mDirWindowFrames;
		int mDirWindowValid;
		// Raw bytes per PCM frame, cached from the dr_wav decoder.
		unsigned int mDirBytesPerFrame;
		// True for PCM16 (converted on load), false for native float32.
		int mDirPcm16;

		// (Re)load the window so that it covers source frame aFrame. The
		// window is read sequentially from disk/memory in fixed-size pieces;
		// callers must not seek per output frame.
		void directionReloadWindow(unsigned int aFrame);
		// Make sure source frames [aFirst, aLast] (inclusive) are resident.
		// Returns false if the window cannot be made available.
		bool directionEnsure(unsigned int aFirst, unsigned int aLast);
		// Decode the resident window's frame aFrame into per-channel floats.
		void directionSample(unsigned int aFrame, float *aOut);
	public:
		WavStreamInstance(WavStream *aParent);
		virtual unsigned int getAudio(float *aBuffer, unsigned int aSamplesToRead, unsigned int aBufferSize);
		virtual result seek(double aSeconds, float* mScratch, unsigned int mScratchSize);
		virtual result rewind();
		virtual bool hasEnded();
		virtual result setWavDirection(int aDirection);
		virtual unsigned int renderDirection(float *aScratch,
			unsigned int aSamplesToRead, unsigned int aBufferSize,
			unsigned int aStartFrame,
			float aOutputSamplerate, unsigned int aResampler);
		virtual ~WavStreamInstance();
	};

	enum WAVSTREAM_FILETYPE
	{
		WAVSTREAM_WAV = 0,
		WAVSTREAM_OGG = 1,
		WAVSTREAM_FLAC = 2,
		WAVSTREAM_MP3 = 3
	};

	class WavStream : public AudioSource
	{
		result loadwav(File *fp);
		result loadogg(File *fp);
		result loadflac(File *fp);
		result loadmp3(File *fp);
	public:
		int mFiletype;
		char *mFilename;
		File *mMemFile;
		File *mStreamFile;
		unsigned int mSampleCount;

		WavStream();
		virtual ~WavStream();
		result load(const char *aFilename);
		result loadMem(const unsigned char *aData, unsigned int aDataLen, bool aCopy = false, bool aTakeOwnership = true);
		result loadToMem(const char *aFilename);
		result loadFile(File *aFile);
		result loadFileToMem(File *aFile);		
		virtual AudioSourceInstance *createInstance();
		time getLength();

	public:
		result parse(File *aFile);
	};
};

#endif