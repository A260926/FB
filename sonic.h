#ifndef SONIC_H_
#define SONIC_H_

/* Sonic library
   Copyright 2010
   Bill Cox
   This file is part of the Sonic Library.

   This file is licensed under the Apache 2.0 license.
*/

/*
The Sonic Library implements a new algorithm invented by Bill Cox for the
specific purpose of speeding up speech by high factors at high quality.  It
generates smooth speech at speed up factors as high as 6X, possibly more.  It is
also capable of slowing down speech, and generates high quality results
regardless of the speed up or slow down factor.  For speeding up speech by 2X or
more, the following equation is used:

    newSamples = period/(speed - 1.0)
    scale = 1.0/newSamples;

where period is the current pitch period, determined using AMDF or any other
pitch estimator, and speed is the speedup factor.  If the current position in
the input stream is pointed to by "samples", and the current output stream
position is pointed to by "out", then newSamples number of samples can be
generated with:

    out[t] = (samples[t]*(newSamples - t) + samples[t + period]*t)/newSamples;

where t = 0 to newSamples - 1.

For speed factors < 2X, the PICOLA algorithm is used.  The above
algorithm is first used to double the speed of one pitch period.  Then, enough
input is directly copied from the input to the output to achieve the desired
speed up factor, where 1.0 < speed < 2.0.  The amount of data copied is derived:

    speed = (2*period + length)/(period + length)
    speed*length + speed*period = 2*period + length
    length(speed - 1) = 2*period - speed*period
    length = period*(2 - speed)/(speed - 1)

For slowing down speech where 0.5 < speed < 1.0, a pitch period is inserted into
the output twice, and length of input is copied from the input to the output
until the output desired speed is reached.  The length of data copied is:

    length = period*(speed - 0.5)/(1 - speed)

For slow down factors below 0.5, no data is copied, and an algorithm
similar to high speed factors is used.
*/

/* Uncomment this to use sin-wav based overlap add which in theory can improve
   sound quality slightly, at the expense of lots of floating point math. */
/* #define SONIC_USE_SIN */

#ifdef __cplusplus
extern "C" {
#endif

#ifdef SONIC_INTERNAL
/* The following #define's are used to change the names of the routines defined
 * here so that a new library (i.e. speedy) can reuse these names, and then call
 * the original names.  We do this for two reasons: 1) we don't want to change
 * the original API, and 2) we want to add a shim, using the original names and
 * still call these routines.
 *
 * Original users of this API and the libsonic library need to do nothing.  The
 * original behavior remains.
 *
 * A new user that add some additional functionality above this library (a shim)
 * should #define SONIC_INTERNAL before including this file, undefine all these
 * symbols and call the sonicIntXXX functions directly.
 */
#define sonicCreateStream sonicIntCreateStream
#define sonicDestroyStream sonicIntDestroyStream
#define sonicWriteFloatToStream sonicIntWriteFloatToStream
#define sonicWriteShortToStream sonicIntWriteShortToStream
#define sonicWriteUnsignedCharToStream sonicIntWriteUnsignedCharToStream
#define sonicReadFloatFromStream sonicIntReadFloatFromStream
#define sonicReadShortFromStream sonicIntReadShortFromStream
#define sonicReadUnsignedCharFromStream sonicIntReadUnsignedCharFromStream
#define sonicFlushStream sonicIntFlushStream
#define sonicSamplesAvailable sonicIntSamplesAvailable
#define sonicGetSpeed sonicIntGetSpeed
#define sonicSetSpeed sonicIntSetSpeed
#define sonicGetPitch sonicIntGetPitch
#define sonicSetPitch sonicIntSetPitch
#define sonicGetRate sonicIntGetRate
#define sonicSetRate sonicIntSetRate
#define sonicGetVolume sonicIntGetVolume
#define sonicSetVolume sonicIntSetVolume
#define sonicGetQuality sonicIntGetQuality
#define sonicSetQuality sonicIntSetQuality
#define sonicGetSampleRate sonicIntGetSampleRate
#define sonicSetSampleRate sonicIntSetSampleRate
#define sonicGetNumChannels sonicIntGetNumChannels
#define sonicGetUserData sonicIntGetUserData
#define sonicSetUserData sonicIntSetUserData
#define sonicSetNumChannels sonicIntSetNumChannels
#define sonicChangeFloatSpeed sonicIntChangeFloatSpeed
#define sonicChangeShortSpeed sonicIntChangeShortSpeed
#define sonicEnableNonlinearSpeedup sonicIntEnableNonlinearSpeedup
#define sonicSetDurationFeedbackStrength sonicIntSetDurationFeedbackStrength
#define sonicComputeSpectrogram sonicIntComputeSpectrogram
#define sonicGetSpectrogram sonicIntGetSpectrogram
#define sonicFixedBegin sonicIntFixedBegin
#define sonicFixedFinish sonicIntFixedFinish
#define sonicFixedGetStatus sonicIntFixedGetStatus
#define sonicFixedTargetFrames sonicIntFixedTargetFrames
#define sonicFixedMaxSilenceFrames sonicIntFixedMaxSilenceFrames
#define sonicFixedSentFrames sonicIntFixedSentFrames
#define sonicFixedPendingFrames sonicIntFixedPendingFrames
#define sonicFixedActualFrames sonicIntFixedActualFrames
#define sonicFixedPaddingFrames sonicIntFixedPaddingFrames
#define sonicFixedTruncatedFrames sonicIntFixedTruncatedFrames
#define sonicFixedIsFinished sonicIntFixedIsFinished

#endif /* SONIC_INTERNAL */

/* This specifies the range of voice pitches we try to match.
   Note that if we go lower than 65, we could overflow in findPitchInRange */
#ifndef SONIC_MIN_PITCH
#define SONIC_MIN_PITCH 65
#endif  /* SONIC_MIN_PITCH */
#ifndef SONIC_MAX_PITCH
#define SONIC_MAX_PITCH 400
#endif  /* SONIC_MAX_PITCH */

/* The following values are used to clamp inputs such as speed to sane values.
 */
#define SONIC_MIN_VOLUME 0.01f
#define SONIC_MAX_VOLUME 100.0f
#define SONIC_MIN_SPEED 0.05f
#define SONIC_MAX_SPEED 20.0f
#define SONIC_MIN_PITCH_SETTING 0.05f
#define SONIC_MAX_PITCH_SETTING 20.0f
#define SONIC_MIN_RATE 0.05f
#define SONIC_MAX_RATE 20.0f
#define SONIC_MIN_SAMPLE_RATE 1000
#define SONIC_MAX_SAMPLE_RATE 500000
#define SONIC_MIN_CHANNELS 1
#define SONIC_MAX_CHANNELS 32

/* These are used to down-sample some inputs to improve speed */
#define SONIC_AMDF_FREQ 4000

struct sonicStreamStruct;
typedef struct sonicStreamStruct* sonicStream;

/* For all of the following functions, numChannels is multiplied by numSamples
   to determine the actual number of values read or returned. */

/* Create a sonic stream.  Return NULL only if we are out of memory and cannot
  allocate the stream. Set numChannels to 1 for mono, and 2 for stereo. */
sonicStream sonicCreateStream(int sampleRate, int numChannels);
/* Destroy the sonic stream. */
void sonicDestroyStream(sonicStream stream);
/* Attach user data to the stream. */
void sonicSetUserData(sonicStream stream, void *userData);
/* Retrieve user data attached to the stream. */
void *sonicGetUserData(sonicStream stream);
/* Use this to write floating point data to be speed up or down into the stream.
   Values must be between -1 and 1.  Return 0 if memory realloc failed,
   otherwise 1 */
int sonicWriteFloatToStream(sonicStream stream, const float* samples, int numSamples);
/* Use this to write 16-bit data to be speed up or down into the stream.
   Return 0 if memory realloc failed, otherwise 1 */
int sonicWriteShortToStream(sonicStream stream, const short* samples, int numSamples);
/* Use this to write 8-bit unsigned data to be speed up or down into the stream.
   Return 0 if memory realloc failed, otherwise 1 */
int sonicWriteUnsignedCharToStream(sonicStream stream, const unsigned char* samples,
                                   int numSamples);
/* Use this to read floating point data out of the stream.  Sometimes no data
   will be available, and zero is returned, which is not an error condition. */
int sonicReadFloatFromStream(sonicStream stream, float* samples,
                             int maxSamples);
/* Use this to read 16-bit data out of the stream.  Sometimes no data will
   be available, and zero is returned, which is not an error condition. */
int sonicReadShortFromStream(sonicStream stream, short* samples,
                             int maxSamples);
/* Use this to read 8-bit unsigned data out of the stream.  Sometimes no data
   will be available, and zero is returned, which is not an error condition. */
int sonicReadUnsignedCharFromStream(sonicStream stream, unsigned char* samples,
                                    int maxSamples);
/* Force the sonic stream to generate output using whatever data it currently
   has.  No extra delay will be added to the output, but flushing in the middle
   of words could introduce distortion. */
int sonicFlushStream(sonicStream stream);
/* Return the number of samples in the output buffer */
int sonicSamplesAvailable(sonicStream stream);

/* -----------------------------------------------------------------------
 * Optional fixed-length export mode
 *
 * When Sonic is used to fit voice-over into a picture whose last frame is
 * locked, the exported PCM must end on exactly one committed frame count.
 * In the default streaming mode the final length is only known after
 * sonicFlushStream, and frames already read out of the stream cannot be
 * taken back.  Fixed-length mode turns a Sonic stream into a length-capped
 * export sink:
 *
 *   1. Call sonicFixedBegin() once, before any non-empty write, committing
 *      targetFrames (the editor's last frame, inclusive count) and
 *      maxSilenceFrames (the largest tail of silence the finish may append
 *      when Sonic's natural output is short).
 *   2. Write with the usual sonicWrite{Short,Float,UnsignedChar}ToStream()
 *      calls, in any chunking.  Tempo/pitch/rate/volume/sample-rate/channel
 *      settings made before or after begin are untouched.
 *   3. Read with the usual sonicRead{Short,Float,UnsignedChar}FromStream()
 *      calls, as many times as needed.  While the export is open, reads are
 *      budget-aware: cumulative delivered frames never exceed targetFrames,
 *      so no frame that the tail resolution would cut is ever released.
 *   4. Call sonicFixedFinish() once the input is complete.  It flushes
 *      Sonic's tail and resolves the end exactly:
 *        - natural output longer than target: the surplus is cut and the
 *          pending output is trimmed to the frames still owed;
 *        - natural output shorter by at most maxSilenceFrames: the gap is
 *          filled with zero (silence) frames;
 *        - the shortfall exceeds maxSilenceFrames: the finish fails with
 *          SONIC_FIXED_STATUS_TOO_SHORT and reports Sonic's actual length
 *          via sonicFixedActualFrames(); no padded "success" file exists.
 *   5. Drain the remaining frames with the normal read calls.  On success the
 *      total number of frames delivered by reads is exactly targetFrames.
 *
 * All counts in this API are *frames*: one frame is one time instant across
 * all channels, i.e. numChannels interleaved values, exactly like the
 * numSamples argument of the write/read functions.
 *
 * sonicFixedFinish() is idempotent: repeated calls return the cached status
 * and never flush or pad twice.  Reads after finish behave like normal reads
 * of the sealed tail; once targetFrames have been delivered they return 0,
 * and further reads also return 0.  In fixed mode sonicFlushStream() before
 * finish performs the ordinary Sonic flush (its tail is then reused by
 * finish); after a sealed finish it is a no-op.
 *
 * A stream that never calls sonicFixedBegin() behaves exactly as before.
 * ----------------------------------------------------------------------- */

/* Detailed outcome of sonicFixedFinish() / sonicFixedGetStatus(). */
enum sonicFixedStatus {
  /* Finish has not been called yet. */
  SONIC_FIXED_STATUS_NOT_FINISHED = -1,
  /* Sonic's natural output was already exactly targetFrames. */
  SONIC_FIXED_STATUS_OK = 0,
  /* Natural output was longer; (actual - target) surplus frames were cut. */
  SONIC_FIXED_STATUS_TRUNCATED = 1,
  /* Natural output was shorter; the deficit (<= maxSilenceFrames) was
     filled with silence.  sonicFixedPaddingFrames() gives the count. */
  SONIC_FIXED_STATUS_PADDED = 2,
  /* Natural output was shorter and the deficit exceeds maxSilenceFrames.
     The export is NOT complete; sonicFixedActualFrames() reports the real
     Sonic length and sonicFixedTargetFrames() the demanded length. */
  SONIC_FIXED_STATUS_TOO_SHORT = 3,
  /* API misuse: NULL stream, stream not in fixed mode, or invalid arguments. */
  SONIC_FIXED_STATUS_INVALID = 4,
  /* Buffer allocation failed while flushing or padding. */
  SONIC_FIXED_STATUS_IO_ERROR = 5
};

/* Enable fixed-length export on a fresh, never-written stream.
   targetFrames must be positive and maxSilenceFrames non-negative.
   Returns 1 on success, 0 if the arguments are invalid, fixed mode is
   already enabled, or a non-empty write has already been accepted. */
int sonicFixedBegin(sonicStream stream, int targetFrames,
                    int maxSilenceFrames);
/* Flush Sonic and resolve the tail to exactly the committed frame count.
   Returns one of the SONIC_FIXED_STATUS_* codes.  Idempotent. */
int sonicFixedFinish(sonicStream stream);
/* Return the cached finish status (SONIC_FIXED_STATUS_NOT_FINISHED before
   the first finish call, SONIC_FIXED_STATUS_INVALID for a NULL stream). */
int sonicFixedGetStatus(sonicStream stream);
/* Committed final frame count (the picture's frame budget). */
int sonicFixedTargetFrames(sonicStream stream);
/* Caller-provided maximum number of silence frames finish may append. */
int sonicFixedMaxSilenceFrames(sonicStream stream);
/* Frames already handed to the caller by read calls (all read formats
   counted together). */
int sonicFixedSentFrames(sonicStream stream);
/* Frames the budgeted read path can still deliver now: the smaller of the
   frames buffered in Sonic's output buffer and targetFrames - sentFrames.
   Unlike sonicSamplesAvailable(), this never counts surplus frames that a
   truncating finish will discard. */
int sonicFixedPendingFrames(sonicStream stream);
/* Sonic's natural total output length in frames after the final flush,
   i.e. sent + buffered before tail resolution.  Valid after finish. */
int sonicFixedActualFrames(sonicStream stream);
/* Silence frames appended by a successful padded finish. */
int sonicFixedPaddingFrames(sonicStream stream);
/* Surplus frames removed by a successful truncating finish. */
int sonicFixedTruncatedFrames(sonicStream stream);
/* Non-zero once sonicFixedFinish() has run (success or terminal failure). */
int sonicFixedIsFinished(sonicStream stream);
/* Get the speed of the stream. */
float sonicGetSpeed(sonicStream stream);
/* Set the speed of the stream. */
void sonicSetSpeed(sonicStream stream, float speed);
/* Get the pitch of the stream. */
float sonicGetPitch(sonicStream stream);
/* Set the pitch of the stream. */
void sonicSetPitch(sonicStream stream, float pitch);
/* Get the rate of the stream. */
float sonicGetRate(sonicStream stream);
/* Set the rate of the stream. */
void sonicSetRate(sonicStream stream, float rate);
/* Get the scaling factor of the stream. */
float sonicGetVolume(sonicStream stream);
/* Set the scaling factor of the stream. */
void sonicSetVolume(sonicStream stream, float volume);
/* Chord pitch is DEPRECATED.  AFAIK, it was never used by anyone.  These
   functions still exist to avoid breaking existing code. */
/* Get the chord pitch setting. */
int sonicGetChordPitch(sonicStream stream);
/* Set chord pitch mode on or off.  Default is off.  See the documentation
   page for a description of this feature. */
void sonicSetChordPitch(sonicStream stream, int useChordPitch);
/* Get the quality setting. */
int sonicGetQuality(sonicStream stream);
/* Set the "quality".  Default 0 is virtually as good as 1, but very much
 * faster. */
void sonicSetQuality(sonicStream stream, int quality);
/* Get the sample rate of the stream. */
int sonicGetSampleRate(sonicStream stream);
/* Set the sample rate of the stream.  This will drop any samples that have not
 * been read. */
void sonicSetSampleRate(sonicStream stream, int sampleRate);
/* Get the number of channels. */
int sonicGetNumChannels(sonicStream stream);
/* Set the number of channels.  This will drop any samples that have not been
 * read. */
void sonicSetNumChannels(sonicStream stream, int numChannels);
/* This is a non-stream oriented interface to just change the speed of a sound
   sample.  It works in-place on the sample array, so there must be at least
   speed*numSamples available space in the array. Returns the new number of
   samples. */
int sonicChangeFloatSpeed(float* samples, int numSamples, float speed,
                          float pitch, float rate, float volume,
                          int useChordPitch, int sampleRate, int numChannels);
/* This is a non-stream oriented interface to just change the speed of a sound
   sample.  It works in-place on the sample array, so there must be at least
   speed*numSamples available space in the array. Returns the new number of
   samples. */
int sonicChangeShortSpeed(short* samples, int numSamples, float speed,
                          float pitch, float rate, float volume,
                          int useChordPitch, int sampleRate, int numChannels);

#ifdef SONIC_SPECTROGRAM
/*
This code generates high quality spectrograms from sound samples, using
Time-Aliased-FFTs as described at:

    https://github.com/waywardgeek/spectrogram

Basically, two adjacent pitch periods are overlap-added to create a sound
sample that accurately represents the speech sound at that moment in time.
This set of samples is converted to a spetral line using an FFT, and the result
is saved as a single spectral line at that moment in time.  The resulting
spectral lines vary in resolution (it is equal to the number of samples in the
pitch period), and the spacing of spectral lines also varies (proportional to
the numver of samples in the pitch period).

To generate a bitmap, linear interpolation is used to render the grayscale
value at any particular point in time and frequency.
*/

#define SONIC_MAX_SPECTRUM_FREQ 5000

struct sonicSpectrogramStruct;
struct sonicBitmapStruct;
typedef struct sonicSpectrogramStruct* sonicSpectrogram;
typedef struct sonicBitmapStruct* sonicBitmap;

/* sonicBitmap objects represent spectrograms as grayscale bitmaps where each
   pixel is from 0 (black) to 255 (white).  Bitmaps are rows*cols in size.
   Rows are indexed top to bottom and columns are indexed left to right */
struct sonicBitmapStruct {
  unsigned char* data;
  int numRows;
  int numCols;
};

/* Enable coomputation of a spectrogram on the fly. */
void sonicComputeSpectrogram(sonicStream stream);

/* Get the spectrogram. */
sonicSpectrogram sonicGetSpectrogram(sonicStream stream);

/* Create an empty spectrogram. Called automatically if sonicComputeSpectrogram
   has been called. */
sonicSpectrogram sonicCreateSpectrogram(int sampleRate);

/* Destroy the spectrotram.  This is called automatically when calling
   sonicDestroyStream. */
void sonicDestroySpectrogram(sonicSpectrogram spectrogram);

/* Convert the spectrogram to a bitmap. Caller must destroy bitmap when done. */
sonicBitmap sonicConvertSpectrogramToBitmap(sonicSpectrogram spectrogram,
                                            int numRows, int numCols);

/* Destroy a bitmap returned by sonicConvertSpectrogramToBitmap. */
void sonicDestroyBitmap(sonicBitmap bitmap);

int sonicWritePGM(sonicBitmap bitmap, char* fileName);

/* Add two pitch periods worth of samples to the spectrogram.  There must be
   2*period samples.  Time should advance one pitch period for each call to
   this function. */
void sonicAddPitchPeriodToSpectrogram(sonicSpectrogram spectrogram,
                                      short* samples, int numSamples,
                                      int numChannels);
#endif  /* SONIC_SPECTROGRAM */

#ifdef __cplusplus
}
#endif

#endif  /* SONIC_H_ */
