/*
 * fixed_export_check.c -- verification and numeric demonstration for the
 * optional fixed-length export mode added to Sonic.
 *
 * It does two things:
 *   1. Contract tests for sonicFixedBegin/Finish and the frame counters
 *      (validation, idempotent finish, reads after finish, TOO_SHORT
 *      reporting, all three write/read sample formats, default mode).
 *   2. A pulse-alignment comparison on locatable-pulse mono PCM and on
 *      stereo PCM whose left and right channels carry different marker
 *      trains.  Every fixed export is compared sample-for-sample against a
 *      default-mode reference run using the identical write chunk schedule,
 *      and the export length is asserted to be exactly the committed picture
 *      frame budget.
 *
 * Build (from the repository root):
 *   cc -std=c99 -O2 -Wall -Wextra task_support/fixed_export_check.c \
 *      sonic.c -lm -o /tmp/fixed_export_check && /tmp/fixed_export_check
 *
 * Exit status is 0 only if every check passes.
 */

#include "../sonic.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...)                                                      \
  do {                                                                        \
    g_checks++;                                                               \
    if (!(cond)) {                                                            \
      g_failures++;                                                           \
      printf("  FAIL %s:%d: ", __FILE__, __LINE__);                           \
      printf(__VA_ARGS__);                                                    \
      printf("\n");                                                           \
    }                                                                         \
  } while (0)

static const char* statusName(int status) {
  switch (status) {
  case SONIC_FIXED_STATUS_NOT_FINISHED: return "NOT_FINISHED(-1)";
  case SONIC_FIXED_STATUS_OK: return "OK(0)";
  case SONIC_FIXED_STATUS_TRUNCATED: return "TRUNCATED(1)";
  case SONIC_FIXED_STATUS_PADDED: return "PADDED(2)";
  case SONIC_FIXED_STATUS_TOO_SHORT: return "TOO_SHORT(3)";
  case SONIC_FIXED_STATUS_INVALID: return "INVALID(4)";
  case SONIC_FIXED_STATUS_IO_ERROR: return "IO_ERROR(5)";
  default: return "UNKNOWN";
  }
}

/* ------------------------------------------------------------------ */
/* Test signals: locatable pulses.                                     */
/* ------------------------------------------------------------------ */

#define PULSE_SR 16000
#define PULSE_N 6400

static short g_mono[PULSE_N];
static short g_stereo[PULSE_N * 2];

/* Five-frame blip with peak exactly at p and peak sample value amp. */
static void putBlip(short* buf, int frames, int channels, int frame,
                    int channel, int amp) {
  static const int shape[5] = {1, 2, 3, 2, 1};
  int w;

  for (w = -2; w <= 2; w++) {
    int idx = frame + w;
    int value = amp * shape[w + 2] / 3;
    if (idx < 0 || idx >= frames) {
      continue;
    }
    if (value > 32767) {
      value = 32767;
    } else if (value < -32767) {
      value = -32767;
    }
    buf[(long)idx * channels + channel] = (short)value;
  }
}

static void buildPulseSignals(void) {
  int k;

  memset(g_mono, 0, sizeof(g_mono));
  /* Mono: eight positive markers, 750 frames apart, amplitudes increasing
     so each marker is individually identifiable. */
  for (k = 0; k < 8; k++) {
    putBlip(g_mono, PULSE_N, 1, 300 + k * 750, 0, 5000 + k * 3000);
  }

  memset(g_stereo, 0, sizeof(g_stereo));
  /* Stereo: left channel has positive markers at one set of frames; right
     channel has NEGATIVE markers at a interleaved, different set.  A correct
     stereo path keeps the two trains on their own channels. */
  for (k = 0; k < 8; k++) {
    putBlip(g_stereo, PULSE_N, 2, 250 + k * 800, 0, 6000 + k * 2500);
  }
  for (k = 0; k < 8; k++) {
    putBlip(g_stereo, PULSE_N, 2, 600 + k * 800, 1, -(4500 + k * 2200));
  }
}

/* ------------------------------------------------------------------ */
/* Reference pipeline: plain default Sonic, identical write schedule.  */
/* ------------------------------------------------------------------ */

static int runReference(int channels, int sampleRate, const short* input,
                        int numFrames, int writeChunk, float speed,
                        float pitch, float rate, short* out,
                        int outCapFrames, int* outFrames, const char* tag) {
  sonicStream stream = sonicCreateStream(sampleRate, channels);
  short rbuf[256 * 2];
  int written = 0;
  int total = 0;

  if (stream == NULL) {
    printf("  ref[%s]: create failed\n", tag);
    return -1;
  }
  sonicSetSpeed(stream, speed);
  sonicSetPitch(stream, pitch);
  sonicSetRate(stream, rate);

  while (written < numFrames) {
    int n = numFrames - written;
    int r;
    if (writeChunk > 0 && n > writeChunk) {
      n = writeChunk;
    }
    if (!sonicWriteShortToStream(stream, input + (long)written * channels, n)) {
      printf("  ref[%s]: write failed at %d\n", tag, written);
      sonicDestroyStream(stream);
      return -2;
    }
    for (;;) {
      r = sonicReadShortFromStream(stream, rbuf, 256);
      if (r <= 0) {
        break;
      }
      if (total + r > outCapFrames) {
        printf("  ref[%s]: output capacity exceeded\n", tag);
        sonicDestroyStream(stream);
        return -3;
      }
      memcpy(out + (long)total * channels, rbuf,
             (size_t)r * channels * sizeof(short));
      total += r;
    }
    written += n;
  }
  if (!sonicFlushStream(stream)) {
    printf("  ref[%s]: flush failed\n", tag);
    sonicDestroyStream(stream);
    return -4;
  }
  for (;;) {
    int r = sonicReadShortFromStream(stream, rbuf, 256);
    if (r <= 0) {
      break;
    }
    if (total + r > outCapFrames) {
      printf("  ref[%s]: output capacity exceeded after flush\n", tag);
      sonicDestroyStream(stream);
      return -3;
    }
    memcpy(out + (long)total * channels, rbuf,
           (size_t)r * channels * sizeof(short));
    total += r;
  }
  *outFrames = total;
  sonicDestroyStream(stream);
  return 0;
}

/* ------------------------------------------------------------------ */
/* Fixed-mode runner with accounting and an optional step trace.       */
/* ------------------------------------------------------------------ */

typedef struct {
  int status;
  int target;
  int maxSilence;
  int actual;
  int padding;
  int truncated;
  int sentBeforeFinish;
  int sentTotal;
  int collected;
  int pendingAfterDrain;
  int zeroReadsAfterDrain;
  int rawQueuedMax;
  int finishCalls;
} FixedMetrics;

static int runFixedShort(int channels, int sampleRate, const short* input,
                         int numFrames, int writeChunk, int readChunk,
                         int targetFrames, int maxSilenceFrames,
                         float speed, float pitch, float rate,
                         int interleaveReads, int repeatFinish,
                         const char* traceTag, short* export,
                         FixedMetrics* m) {
  sonicStream stream = sonicCreateStream(sampleRate, channels);
  short rbuf[256 * 2];
  int written = 0;
  int collected = 0;
  int rawQueuedMax = 0;
  int step = 0;

  memset(m, 0, sizeof(*m));
  m->target = targetFrames;
  m->maxSilence = maxSilenceFrames;
  m->status = SONIC_FIXED_STATUS_NOT_FINISHED;

  if (stream == NULL) {
    return -1;
  }
  sonicSetSpeed(stream, speed);
  sonicSetPitch(stream, pitch);
  sonicSetRate(stream, rate);

  if (!sonicFixedBegin(stream, targetFrames, maxSilenceFrames)) {
    printf("  fixed[%s]: sonicFixedBegin rejected target=%d cap=%d\n",
           traceTag ? traceTag : "?", targetFrames, maxSilenceFrames);
    sonicDestroyStream(stream);
    return -2;
  }

  while (written < numFrames) {
    int n = numFrames - written;
    int stepRead = 0;
    int rawBefore;
    int budgetBefore;
    int sentBefore;
    int r;
    if (writeChunk > 0 && n > writeChunk) {
      n = writeChunk;
    }
    if (!sonicWriteShortToStream(stream, input + (long)written * channels, n)) {
      printf("  fixed[%s]: write failed at %d\n", traceTag ? traceTag : "?",
             written);
      sonicDestroyStream(stream);
      return -3;
    }

    rawBefore = sonicSamplesAvailable(stream);
    budgetBefore = sonicFixedPendingFrames(stream);
    sentBefore = sonicFixedSentFrames(stream);
    if (rawBefore > rawQueuedMax) {
      rawQueuedMax = rawBefore;
    }

    if (interleaveReads) {
      for (;;) {
        r = sonicReadShortFromStream(stream, rbuf, readChunk);
        if (r <= 0) {
          break;
        }
        if (collected + r > targetFrames) {
          printf("  fixed[%s]: read overran budget (%d + %d > %d)\n",
                 traceTag ? traceTag : "?", collected, r, targetFrames);
          sonicDestroyStream(stream);
          return -4;
        }
        memcpy(export + (long)collected * channels, rbuf,
               (size_t)r * channels * sizeof(short));
        collected += r;
        stepRead += r;
      }
      if (traceTag != NULL) {
        printf("    %s step %2d: writeCum=%5d queuedRaw=%5d "
               "budgetPending=%5d sent=%5d readStep=%4d collected=%5d\n",
               traceTag, step + 1, written + n, rawBefore, budgetBefore,
               sentBefore, stepRead, collected);
      }
    }
    written += n;
    step++;
  }

  m->sentBeforeFinish = sonicFixedSentFrames(stream);
  m->status = sonicFixedFinish(stream);
  m->finishCalls = 1;
  if (repeatFinish) {
    int extra;
    for (extra = 0; extra < repeatFinish; extra++) {
      int again = sonicFixedFinish(stream);
      if (again != m->status) {
        printf("  fixed[%s]: repeated finish changed status %d -> %d\n",
               traceTag ? traceTag : "?", m->status, again);
        sonicDestroyStream(stream);
        return -5;
      }
      m->finishCalls++;
    }
  }
  m->actual = sonicFixedActualFrames(stream);
  m->padding = sonicFixedPaddingFrames(stream);
  m->truncated = sonicFixedTruncatedFrames(stream);

  /* Drain the sealed tail in multiple reads. */
  for (;;) {
    int r = sonicReadShortFromStream(stream, rbuf, readChunk);
    if (r <= 0) {
      break;
    }
    if (collected + r > targetFrames) {
      printf("  fixed[%s]: post-finish read overran budget\n",
             traceTag ? traceTag : "?");
      sonicDestroyStream(stream);
      return -6;
    }
    memcpy(export + (long)collected * channels, rbuf,
           (size_t)r * channels * sizeof(short));
    collected += r;
  }

  /* Reads after the export is fully delivered must be defined zero reads. */
  {
    int z1 = sonicReadShortFromStream(stream, rbuf, readChunk);
    int z2 = sonicReadShortFromStream(stream, rbuf, readChunk);
    m->zeroReadsAfterDrain = z1 + z2;
  }
  m->sentTotal = sonicFixedSentFrames(stream);
  m->collected = collected;
  m->pendingAfterDrain = sonicFixedPendingFrames(stream);
  m->rawQueuedMax = rawQueuedMax;
  sonicDestroyStream(stream);
  return 0;
}

/* ------------------------------------------------------------------ */
/* Pulse locating (with non-maximum suppression) and WAV output.       */
/* ------------------------------------------------------------------ */

typedef struct {
  int frame;
  int value;
} Peak;

/* Default-mode reference through the unsigned-char API (one write, flush,
 * uchar reads), used to prove the uchar fixed path is byte-equivalent. */
static int runReferenceUChar(int channels, int sampleRate,
                            const unsigned char* input, int numFrames,
                            float speed, unsigned char* out,
                            int outCapFrames, int* outFrames,
                            const char* tag) {
  sonicStream stream = sonicCreateStream(sampleRate, channels);
  unsigned char rbuf[256 * 2];
  int total = 0;
  if (stream == NULL) {
    return -1;
  }
  sonicSetSpeed(stream, speed);
  if (!sonicWriteUnsignedCharToStream(stream, input, numFrames)) {
    printf("  refUChar[%s]: write failed\n", tag);
    sonicDestroyStream(stream);
    return -2;
  }
  if (!sonicFlushStream(stream)) {
    printf("  refUChar[%s]: flush failed\n", tag);
    sonicDestroyStream(stream);
    return -3;
  }
  for (;;) {
    int r = sonicReadUnsignedCharFromStream(stream, rbuf, 256);
    if (r <= 0) {
      break;
    }
    if (total + r > outCapFrames) {
      sonicDestroyStream(stream);
      return -4;
    }
    memcpy(out + (long)total * channels, rbuf, (size_t)r * channels);
    total += r;
  }
  *outFrames = total;
  sonicDestroyStream(stream);
  return 0;
}

static int locatePeaks(const short* data, int numFrames, int channels,
                       int channel, int threshold, Peak* peaks,
                       int maxPeaks) {
  Peak candidates[256];
  int numCand = 0;
  int i, j, np = 0;

  for (i = 4; i < numFrames - 4; i++) {
    int v = data[(long)i * channels + channel];
    int sign = channel == 0 ? 1 : -1;
    int isMax = 1;
    int w;
    if (sign * v < threshold) {
      continue;
    }
    for (w = -4; w <= 4; w++) {
      int ov = data[(long)(i + w) * channels + channel];
      if (sign * ov > sign * v) {
        isMax = 0;
        break;
      }
    }
    if (isMax && numCand < 256) {
      candidates[numCand].frame = i;
      candidates[numCand].value = v;
      numCand++;
    }
  }
  /* Strongest first, then suppress markers closer than 80 frames. */
  for (i = 0; i < numCand; i++) {
    for (j = i + 1; j < numCand; j++) {
      if (abs(candidates[j].value) > abs(candidates[i].value)) {
        Peak tmp = candidates[i];
        candidates[i] = candidates[j];
        candidates[j] = tmp;
      }
    }
  }
  for (i = 0; i < numCand && np < maxPeaks; i++) {
    int accepted = 1;
    for (j = 0; j < np; j++) {
      if (abs(candidates[i].frame - peaks[j].frame) < 80) {
        accepted = 0;
        break;
      }
    }
    if (accepted) {
      peaks[np++] = candidates[i];
    }
  }
  for (i = 0; i < np; i++) {
    for (j = i + 1; j < np; j++) {
      if (peaks[j].frame < peaks[i].frame) {
        Peak tmp = peaks[i];
        peaks[i] = peaks[j];
        peaks[j] = tmp;
      }
    }
  }
  return np;
}

static void printPeakTable(const char* label, const Peak* peaks, int nPeaks,
                           int targetFrames, int sampleRate, int channels,
                           const short* data) {
  int i;
  printf("    %s anchors (%d):\n", label, nPeaks);
  for (i = 0; i < nPeaks; i++) {
    int f = peaks[i].frame;
    int gap = targetFrames - f; /* frames from anchor to budget boundary */
    printf("      #%d frame=%5d sample=%6d t=%7.3fs "
           "tailGap=%5d frames (%6.2f ms)",
           i + 1, f, peaks[i].value, f / (double)sampleRate, gap,
           gap * 1000.0 / sampleRate);
    if (channels == 2) {
      printf("  L=%6d R=%6d", data[(long)f * 2], data[(long)f * 2 + 1]);
    }
    printf("\n");
  }
}

static void putLe32(unsigned char* p, unsigned int v) {
  p[0] = (unsigned char)(v & 0xff);
  p[1] = (unsigned char)((v >> 8) & 0xff);
  p[2] = (unsigned char)((v >> 16) & 0xff);
  p[3] = (unsigned char)((v >> 24) & 0xff);
}

static void putLe16(unsigned char* p, unsigned int v) {
  p[0] = (unsigned char)(v & 0xff);
  p[1] = (unsigned char)((v >> 8) & 0xff);
}

/* Write a 16-bit PCM WAV; returns 1 on success. */
static int writeWav(const char* path, int sampleRate, int channels,
                    const short* data, int numFrames) {
  FILE* f = fopen(path, "wb");
  unsigned char header[44];
  int dataBytes = numFrames * channels * (int)sizeof(short);
  if (f == NULL) {
    return 0;
  }
  memset(header, 0, sizeof(header));
  memcpy(header + 0, "RIFF", 4);
  putLe32(header + 4, (unsigned int)(36 + dataBytes));
  memcpy(header + 8, "WAVE", 4);
  memcpy(header + 12, "fmt ", 4);
  putLe32(header + 16, 16);
  putLe16(header + 20, 1); /* PCM */
  putLe16(header + 22, (unsigned int)channels);
  putLe32(header + 24, (unsigned int)sampleRate);
  putLe32(header + 28, (unsigned int)(sampleRate * channels * 2));
  putLe16(header + 32, (unsigned int)(channels * 2));
  putLe16(header + 34, 16);
  memcpy(header + 36, "data", 4);
  putLe32(header + 40, (unsigned int)dataBytes);
  if (fwrite(header, 1, sizeof(header), f) != sizeof(header) ||
      fwrite(data, 1, (size_t)dataBytes, f) != (size_t)dataBytes) {
    fclose(f);
    return 0;
  }
  fclose(f);
  return 1;
}

static const char* artifactDir(void) {
  static char dir[600];
  const char* env = getenv("SONIC_FIXED_ARTIFACT_DIR");
  const char* tmp = getenv("TMPDIR");
  if (env != NULL && env[0] != '\0') {
    snprintf(dir, sizeof(dir), "%s", env);
  } else {
    /* Default to a directory next to the repository root so the WAVs are
       easy to inspect; TMPDIR is only a fallback when cwd is not writable. */
    if (mkdir("fixed_export_artifacts", 0755) == 0 ||
        errno == EEXIST) {
      snprintf(dir, sizeof(dir), "fixed_export_artifacts");
    } else if (tmp != NULL && tmp[0] != '\0') {
      snprintf(dir, sizeof(dir), "%s/sonic-fixed-export", tmp);
      mkdir(dir, 0755);
    } else {
      snprintf(dir, sizeof(dir), "/tmp/sonic-fixed-export");
      mkdir(dir, 0755);
    }
  }
  mkdir(dir, 0755);
  return dir;
}

/* ------------------------------------------------------------------ */
/* Headline scenario verification.                                     */
/* ------------------------------------------------------------------ */

static void verifyCase(const char* caseName, int channels, int sampleRate,
                       const short* reference, int refFrames,
                       const FixedMetrics* m, const short* exportData,
                       const char* wavName) {
  int cmpFrames = m->target < refFrames ? m->target : refFrames;
  int prefixMatch;
  const char* dir;
  char path[700];
  Peak peaks[32];
  int nPeaks;

  printf("\n=== CASE %s (ch=%d sr=%d) ===\n", caseName, channels, sampleRate);
  printf("  reference natural G=%d frames (%.4f s); committed T=%d; "
         "silenceCap=%d\n",
         refFrames, refFrames / (double)sampleRate, m->target, m->maxSilence);
  printf("  finish=%s  actual=%d  padding=%d  truncated=%d  "
         "sentBeforeFinish=%d\n",
         statusName(m->status), m->actual, m->padding, m->truncated,
         m->sentBeforeFinish);
  printf("  collected=%d sentTotal=%d pendingAfterDrain=%d "
         "zeroReadsAfterDrain=%d finishCalls=%d rawQueuedMax=%d\n",
         m->collected, m->sentTotal, m->pendingAfterDrain,
         m->zeroReadsAfterDrain, m->finishCalls, m->rawQueuedMax);

  CHECK(m->status == SONIC_FIXED_STATUS_OK ||
            m->status == SONIC_FIXED_STATUS_TRUNCATED ||
            m->status == SONIC_FIXED_STATUS_PADDED,
        "%s: unexpected finish status %s", caseName, statusName(m->status));
  CHECK(m->collected == m->target,
        "%s: collected %d != target %d (short fake file)", caseName,
        m->collected, m->target);
  CHECK(m->sentTotal == m->target,
        "%s: sentTotal %d != target %d", caseName, m->sentTotal,
        m->target);
  CHECK(m->pendingAfterDrain == 0, "%s: pending after drain %d", caseName,
        m->pendingAfterDrain);
  CHECK(m->zeroReadsAfterDrain == 0,
        "%s: reads after drain returned %d (expected 0)", caseName,
        m->zeroReadsAfterDrain);
  CHECK(m->actual == refFrames,
        "%s: fixed natural length %d != reference G %d (same schedule)",
        caseName, m->actual, refFrames);

  prefixMatch = memcmp(exportData, reference,
                       (size_t)cmpFrames * channels * sizeof(short)) == 0;
  CHECK(prefixMatch,
        "%s: first %d frames differ from default-mode reference", caseName,
        cmpFrames);
  printf("  byte-prefix comparison vs default Sonic: %s (%d frames x %d ch "
         "identical)\n",
         prefixMatch ? "MATCH" : "MISMATCH", cmpFrames, channels);

  if (m->status == SONIC_FIXED_STATUS_PADDED) {
    int zeroOk = 1;
    int i, c;
    CHECK(m->padding == m->target - refFrames,
          "%s: padding %d != T-G %d", caseName, m->padding,
          m->target - refFrames);
    for (i = refFrames; i < m->target; i++) {
      for (c = 0; c < channels; c++) {
        if (exportData[(long)i * channels + c] != 0) {
          zeroOk = 0;
        }
      }
    }
    CHECK(zeroOk, "%s: padded tail contains non-silence samples", caseName);
    printf("  tail: appended %d zero frames exactly at [G=%d, T=%d); "
           "last frame index %d is the picture tail\n",
           m->padding, refFrames, m->target, m->target - 1);
  }
  if (m->status == SONIC_FIXED_STATUS_TRUNCATED) {
    CHECK(m->truncated == refFrames - m->target,
          "%s: truncated %d != G-T %d", caseName, m->truncated,
          refFrames - m->target);
    printf("  tail: cut %d surplus frames beyond budget; export ends at "
           "frame T-1=%d\n",
           m->truncated, m->target - 1);
  }

  /* Pulse anchors on the exported file. */
  if (channels == 1) {
    nPeaks = locatePeaks(exportData, m->target, 1, 0, 2500, peaks, 32);
    printPeakTable("export mono pulse", peaks, nPeaks, m->target, sampleRate,
                   1, exportData);
  } else {
    Peak lPeaks[32], rPeaks[32];
    int nL = locatePeaks(exportData, m->target, 2, 0, 2500, lPeaks, 32);
    int nR = locatePeaks(exportData, m->target, 2, 1, 2500, rPeaks, 32);
    printPeakTable("export L (positive markers)", lPeaks, nL, m->target,
                   sampleRate, 2, exportData);
    printPeakTable("export R (negative markers)", rPeaks, nR, m->target,
                   sampleRate, 2, exportData);
    /* Channel separation: at every L anchor the R sample must stay quiet and
       vice versa.  Report the worst cross-channel leak in the +/-5 window. */
    {
      int worstLR = 0, worstRL = 0, i, w;
      for (i = 0; i < nL; i++) {
        for (w = -5; w <= 5; w++) {
          int f = lPeaks[i].frame + w;
          if (f >= 0 && f < m->target) {
            int rv = abs(exportData[(long)f * 2 + 1]);
            if (rv > worstLR) worstLR = rv;
          }
        }
      }
      for (i = 0; i < nR; i++) {
        for (w = -5; w <= 5; w++) {
          int f = rPeaks[i].frame + w;
          if (f >= 0 && f < m->target) {
            int lv = abs(exportData[(long)f * 2]);
            if (lv > worstRL) worstRL = lv;
          }
        }
      }
      printf("  channel separation: worst |R| near L anchors = %d/32767 "
             "(%.2f%%); worst |L| near R anchors = %d/32767 (%.2f%%)\n",
             worstLR, 100.0 * worstLR / 32767.0, worstRL,
             100.0 * worstRL / 32767.0);
      CHECK(worstLR < 1500 && worstRL < 1500,
            "%s: stereo channel cross-talk too high (L->R %d, R->L %d)",
            caseName, worstLR, worstRL);
    }
  }

  if (wavName != NULL) {
    dir = artifactDir();
    snprintf(path, sizeof(path), "%s/%s.wav", dir, wavName);
    CHECK(writeWav(path, sampleRate, channels, exportData, m->target),
          "%s: failed to write %s", caseName, path);
    printf("  WAV artifact: %s (%d frames, %d ch, %d Hz, %.4f s)\n",
           path, m->target, channels, sampleRate,
           m->target / (double)sampleRate);
  }
}

/* Run the four required tail/streaming situations for one signal config. */
static void runMatrixConfig(const char* configName, const char* fileTag,
                            int channels, int sampleRate, const short* signal,
                            float speed) {
  static short refChunk[12000 * 2];
  static short refOne[12000 * 2];
  static short exportBuf[12000 * 2];
  char wavName[80];
  int gChunk = 0, gOne = 0;
  int rc;
  FixedMetrics m;

  printf("\n########################################################\n");
  printf("# CONFIG %s: ch=%d sr=%d speed=%.2f pitch=1.00 rate=1.00\n",
         configName, channels, sampleRate, speed);
  printf("########################################################\n");

  rc = runReference(channels, sampleRate, signal, PULSE_N, 512, speed, 1.0f,
                    1.0f, refChunk, 12000, &gChunk, "chunk512");
  CHECK(rc == 0, "%s: chunked reference failed rc=%d", configName, rc);
  rc = runReference(channels, sampleRate, signal, PULSE_N, 0, speed, 1.0f,
                    1.0f, refOne, 12000, &gOne, "oneshot");
  CHECK(rc == 0, "%s: one-shot reference failed rc=%d", configName, rc);
  printf("  reference lengths: one-shot G_one=%d; chunk512 G_chunk=%d\n",
         gOne, gChunk);

  if (rc != 0) {
    return;
  }

  /* 1) One-shot write, finish before draining, reads in multiple chunks;
     budget lands ABOVE the natural tail -> silence pad side. */
  memset(exportBuf, 0, sizeof(exportBuf));
  snprintf(wavName, sizeof(wavName), "%s_1_oneshot_pad", fileTag);
  rc = runFixedShort(channels, sampleRate, signal, PULSE_N, 0, 128,
                     gOne + 96, 4096, speed, 1.0f, 1.0f, 0, 1, NULL,
                     exportBuf, &m);
  CHECK(rc == 0, "oneshot-pad runner rc=%d", rc);
  if (rc == 0) {
    verifyCase("oneshot-write / budget above G (pad +96)", channels,
               sampleRate, refOne, gOne, &m, exportBuf, wavName);
  }

  /* 2) Write-while-read interleaving; budget lands BELOW the natural tail by
     128 frames -> truncation side, with a step trace. */
  memset(exportBuf, 0, sizeof(exportBuf));
  snprintf(wavName, sizeof(wavName), "%s_2_stream_trunc", fileTag);
  rc = runFixedShort(channels, sampleRate, signal, PULSE_N, 512, 64,
                     gChunk - 128, 0, speed, 1.0f, 1.0f, 1, 1, "TRUNC",
                     exportBuf, &m);
  CHECK(rc == 0, "stream-trunc runner rc=%d", rc);
  if (rc == 0) {
    verifyCase("write-while-read / budget below G (cut -128)", channels,
               sampleRate, refChunk, gChunk, &m, exportBuf, wavName);
  }

  /* 3) Write-while-read interleaving; budget lands ABOVE the natural tail by
     160 frames -> pad side, with repeated finish (idempotency). */
  memset(exportBuf, 0, sizeof(exportBuf));
  snprintf(wavName, sizeof(wavName), "%s_3_stream_pad", fileTag);
  rc = runFixedShort(channels, sampleRate, signal, PULSE_N, 512, 64,
                     gChunk + 160, 4096, speed, 1.0f, 1.0f, 1, 2, "PAD",
                     exportBuf, &m);
  CHECK(rc == 0, "stream-pad runner rc=%d", rc);
  if (rc == 0) {
    verifyCase("write-while-read / budget above G (pad +160, finish x3)",
               channels, sampleRate, refChunk, gChunk, &m, exportBuf,
               wavName);
    CHECK(m.finishCalls == 3, "expected 3 finish calls recorded, got %d",
          m.finishCalls);
  }

  /* 4) Very small budget while Sonic still has a large queued output: the
     read cap releases exactly T frames and the rest is cut at finish. */
  {
    int tinyT = channels == 1 && sampleRate == PULSE_SR ? 240 : 320;
    memset(exportBuf, 0, sizeof(exportBuf));
    snprintf(wavName, sizeof(wavName), "%s_4_tiny_budget", fileTag);
    rc = runFixedShort(channels, sampleRate, signal, PULSE_N, 512, 32,
                       tinyT, 0, speed, 1.0f, 1.0f, 1, 0, "TINY",
                       exportBuf, &m);
    CHECK(rc == 0, "tiny-budget runner rc=%d", rc);
    if (rc == 0) {
      verifyCase("tiny budget with queued output (heavy truncation)",
                 channels, sampleRate, refChunk, gChunk, &m, exportBuf,
                 wavName);
      CHECK(m.rawQueuedMax > tinyT * 4,
            "expected large raw queue, saw max %d vs T=%d", m.rawQueuedMax,
            tinyT);
    }
  }
}

/* ------------------------------------------------------------------ */
/* Contract tests for edge cases and the other sample formats.         */
/* ------------------------------------------------------------------ */

static void testBeginValidation(void) {
  sonicStream s;

  printf("\n=== CONTRACT: sonicFixedBegin validation ===\n");
  CHECK(sonicFixedBegin(NULL, 100, 0) == 0, "NULL stream must be rejected");

  s = sonicCreateStream(16000, 1);
  CHECK(s != NULL, "create stream");
  CHECK(sonicFixedBegin(s, 0, 0) == 0, "targetFrames=0 rejected");
  CHECK(sonicFixedBegin(s, -1, 0) == 0, "negative target rejected");
  CHECK(sonicFixedBegin(s, 100, -1) == 0, "negative silence cap rejected");
  CHECK(sonicFixedBegin(s, 100, 0) == 1, "valid begin accepted");
  CHECK(sonicFixedBegin(s, 200, 0) == 0, "duplicate begin rejected");
  CHECK(sonicFixedTargetFrames(s) == 100, "target getter");
  CHECK(sonicFixedMaxSilenceFrames(s) == 0, "cap getter");
  CHECK(sonicFixedGetStatus(s) == SONIC_FIXED_STATUS_NOT_FINISHED,
        "status before finish is NOT_FINISHED");
  CHECK(sonicFixedIsFinished(s) == 0, "not finished yet");
  sonicDestroyStream(s);

  s = sonicCreateStream(16000, 1);
  CHECK(sonicWriteShortToStream(s, g_mono, 128) == 1, "write before begin");
  CHECK(sonicFixedBegin(s, 100, 0) == 0,
        "begin after a non-empty write must be rejected");
  sonicDestroyStream(s);

  s = sonicCreateStream(16000, 1);
  CHECK(sonicFixedFinish(s) == SONIC_FIXED_STATUS_INVALID,
        "finish on non-fixed stream returns INVALID");
  CHECK(sonicFixedGetStatus(s) == SONIC_FIXED_STATUS_INVALID,
        "status on non-fixed stream INVALID");
  CHECK(sonicFixedTargetFrames(NULL) == 0, "NULL target getter");
  CHECK(sonicFixedSentFrames(NULL) == 0, "NULL sent getter");
  CHECK(sonicFixedPendingFrames(NULL) == 0, "NULL pending getter");
  CHECK(sonicFixedActualFrames(NULL) == 0, "NULL actual getter");
  sonicDestroyStream(s);
  printf("  begin/validation checks done\n");
}

static void testDefaultModeImmediateRead(void) {
  /* Mirror task_support/baseline.c but additionally prove reads work before
     flush in default mode. */
  short input[4096], output[4096];
  sonicStream s;
  int first, n, nonzero = 0, i;

  printf("\n=== CONTRACT: default mode still reads immediately ===\n");
  for (i = 0; i < 4096; ++i) {
    input[i] = (short)(((i % 80) - 40) * 500);
  }
  s = sonicCreateStream(8000, 1);
  CHECK(s != NULL, "baseline create");
  sonicSetSpeed(s, 2.0f);
  CHECK(sonicWriteShortToStream(s, input, 2013) == 1, "baseline write 1");
  CHECK(sonicSamplesAvailable(s) > 0,
        "output available right after write, before flush");
  first = sonicReadShortFromStream(s, output, 29);
  CHECK(first == 29, "immediate pre-flush read returned %d (want 29)", first);
  CHECK(sonicWriteShortToStream(s, input + 2013, 2083) == 1,
        "baseline write 2");
  CHECK(sonicFlushStream(s) == 1, "baseline flush");
  n = first + sonicReadShortFromStream(s, output + first, 4096 - first);
  for (i = 0; i < n; ++i) {
    if (output[i]) ++nonzero;
  }
  sonicDestroyStream(s);
  CHECK(n >= 1850 && n <= 2250, "baseline output length %d out of range", n);
  CHECK(nonzero != 0, "baseline output silent");
  printf("  default pipeline: firstRead=%d total=%d nonzero=%d (OK)\n",
         first, n, nonzero);
}

static void testTooShortReportsActual(void) {
  static short ref[12000];
  static short exportBuf[12000];
  int g = 0;
  FixedMetrics m;
  int rc;

  printf("\n=== CONTRACT: TOO_SHORT reports actual length, no fake success ===\n");
  rc = runReference(1, PULSE_SR, g_mono, PULSE_N, 512, 2.0f, 1.0f, 1.0f, ref,
                   12000, &g, "tooshort-ref");
  CHECK(rc == 0, "tooshort reference rc=%d", rc);
  memset(exportBuf, 0, sizeof(exportBuf));
  /* Demand 5000 frames more than Sonic naturally produces, but allow only
     128 frames of silence. */
  rc = runFixedShort(1, PULSE_SR, g_mono, PULSE_N, 512, 64, g + 5000, 128,
                     2.0f, 1.0f, 1.0f, 1, 1, "SHORT", exportBuf, &m);
  CHECK(rc == 0, "tooshort runner rc=%d", rc);
  printf("  G=%d T=%d deficit=%d cap=128 -> status=%s actual=%d padding=%d "
         "collected=%d\n",
         g, g + 5000, m.target - m.actual, statusName(m.status), m.actual,
         m.padding, m.collected);
  CHECK(m.status == SONIC_FIXED_STATUS_TOO_SHORT,
        "expected TOO_SHORT, got %s", statusName(m.status));
  CHECK(m.actual == g, "actual %d != reference G %d", m.actual, g);
  CHECK(m.target - m.actual == 5000, "deficit not 5000");
  CHECK(m.padding == 0, "failed finish must not append padding");
  CHECK(m.collected == g,
        "even the diagnostic drain must only yield real frames (%d vs G %d)",
        m.collected, g);
  CHECK(m.sentTotal == g, "sent total %d != actual %d", m.sentTotal, g);
  /* repeatFinish=1 asked for one extra finish call; the runner asserted it
     returned the identical terminal status. */
  CHECK(m.finishCalls == 2, "expected 2 finish calls, got %d", m.finishCalls);
  printf("  failure is terminal and reports the real length G=%d; a caller "
         "checking the status must not emit a T=%d file\n", g, g + 5000);
}

static void testFloatFormats(void) {
  /* Float writes + float reads through fixed mode, with a budget far above
     any natural length so the tail is a known zero pad (0.0f). */
  float* fin = malloc((size_t)PULSE_N * sizeof(float));
  float* fout = malloc((size_t)8000 * sizeof(float));
  sonicStream s;
  int i, total = 0, paddingFrames, zeroPadOk = 1, sawPulse = 0;
  const int T = 8000, cap = 10000;

  printf("\n=== CONTRACT: float write + float read formats ===\n");
  CHECK(fin != NULL && fout != NULL, "float buffers");
  for (i = 0; i < PULSE_N; i++) {
    fin[i] = g_mono[i] / 32767.0f;
  }
  s = sonicCreateStream(PULSE_SR, 1);
  CHECK(s != NULL, "float create");
  sonicSetSpeed(s, 1.5f);
  CHECK(sonicFixedBegin(s, T, cap) == 1, "float begin");
  /* Write in two float chunks to also exercise chunked float writes. */
  CHECK(sonicWriteFloatToStream(s, fin, 3000) == 1, "float write 1");
  CHECK(sonicWriteFloatToStream(s, fin + 3000, PULSE_N - 3000) == 1,
        "float write 2");
  {
    int st = sonicFixedFinish(s);
    int r;
    CHECK(st == SONIC_FIXED_STATUS_PADDED, "float finish status %s",
          statusName(st));
    paddingFrames = sonicFixedPaddingFrames(s);
    for (;;) {
      r = sonicReadFloatFromStream(s, fout + total, 256);
      if (r <= 0) break;
      total += r;
    }
    CHECK(total == T, "float collected %d != T %d", total, T);
    CHECK(sonicFixedSentFrames(s) == T, "float sent counter");
    for (i = 0; i < total; i++) {
      if (fout[i] > 0.05f || fout[i] < -0.05f) sawPulse = 1;
    }
    for (i = T - paddingFrames; i < T; i++) {
      if (fout[i] != 0.0f) zeroPadOk = 0;
    }
    CHECK(sawPulse, "float path lost the pulse content");
    CHECK(zeroPadOk, "float padding tail not exact 0.0f");
    printf("  float path: status=%s actual=%d padding=%d total=%d "
           "pulseSurvived=%d zeroPad=%d\n",
           statusName(st), sonicFixedActualFrames(s), paddingFrames, total,
           sawPulse, zeroPadOk);
  }
  sonicDestroyStream(s);
  free(fin);
  free(fout);
}

static void testUnsignedCharStereoFormats(void) {
  /* Unsigned-char stereo writes + uchar reads through fixed mode, compared
     byte-for-byte against a default-mode uchar reference.  The budget sits
     128 frames above the natural length so the tail is a known 128-frame
     silence pad encoded as byte 128 in the uchar domain. */
  unsigned char* uin = malloc((size_t)PULSE_N * 2);
  unsigned char* uref = calloc((size_t)8000 * 2, 1);
  unsigned char* uout = malloc((size_t)8000 * 2);
  sonicStream s;
  int i, total = 0, gRef = 0, st, T, paddingFrames;
  int lEnergy = 0, rEnergy = 0, lPos = 0, rNeg = 0;

  printf("\n=== CONTRACT: unsigned-char stereo write + uchar read ===\n");
  CHECK(uin != NULL && uref != NULL && uout != NULL, "uchar buffers");
  for (i = 0; i < PULSE_N * 2; i++) {
    uin[i] = (unsigned char)((g_stereo[i] >> 8) + 128);
  }

  CHECK(runReferenceUChar(2, PULSE_SR, uin, PULSE_N, 2.0f, uref, 8000,
                           &gRef, "uchar") == 0,
        "uchar reference run");
  T = gRef + 128;

  s = sonicCreateStream(PULSE_SR, 2);
  CHECK(s != NULL, "uchar stereo create");
  sonicSetSpeed(s, 2.0f);
  CHECK(sonicFixedBegin(s, T, 4096) == 1, "uchar begin T=%d", T);
  CHECK(sonicWriteUnsignedCharToStream(s, uin, PULSE_N) == 1,
        "uchar stereo write (frames=%d)", PULSE_N);
  st = sonicFixedFinish(s);
  CHECK(st == SONIC_FIXED_STATUS_PADDED, "uchar finish status %s",
        statusName(st));
  paddingFrames = sonicFixedPaddingFrames(s);
  for (;;) {
    int r = sonicReadUnsignedCharFromStream(s, uout + (long)total * 2, 256);
    if (r <= 0) break;
    total += r;
  }
  CHECK(total == T, "uchar collected %d != T %d", total, T);
  CHECK(sonicFixedSentFrames(s) == T, "uchar sent counter");
  CHECK(paddingFrames == 128, "uchar padding %d != 128", paddingFrames);
  CHECK(sonicFixedActualFrames(s) == gRef,
        "uchar actual %d != uchar reference G %d",
        sonicFixedActualFrames(s), gRef);
  /* The real prefix must be byte-identical to the default uchar pipeline. */
  CHECK(memcmp(uout, uref, (size_t)gRef * 2) == 0,
        "uchar fixed prefix differs from default uchar reference");
  /* Padded tail must be uchar silence (128 on every interleaved byte). */
  {
    int tailOk = 1;
    for (i = (int)((long)gRef * 2); i < T * 2; i++) {
      if (uout[i] != 128) {
        tailOk = 0;
        break;
      }
    }
    CHECK(tailOk, "uchar padding tail is not byte-128 silence");
  }
  /* Both channels must carry real, distinct marker energy in uchar units
     (one uchar level = 256 short levels). */
  for (i = 0; i < gRef; i++) {
    int l = (int)uout[(long)i * 2] - 128;
    int r = (int)uout[(long)i * 2 + 1] - 128;
    lEnergy += l * l;
    rEnergy += r * r;
    if (l > 12) lPos++;
    if (r < -12) rNeg++;
  }
  CHECK(lEnergy > 10000 && rEnergy > 1000,
        "uchar stereo channel energies too low L=%d R=%d", lEnergy, rEnergy);
  CHECK(lPos > 10 && rNeg > 2,
        "uchar channel markers missing Lpos=%d Rneg=%d", lPos, rNeg);
  /* The two interleaved channels are not byte-identical. */
  {
    int identical = 1;
    for (i = 0; i < gRef; i++) {
      if (uout[(long)i * 2] != uout[(long)i * 2 + 1]) {
        identical = 0;
        break;
      }
    }
    CHECK(!identical, "uchar L/R channels came out identical");
  }
  printf("  uchar stereo: G=%d T=%d status=%s total=%d Lenergy=%d "
         "Renergy=%d LmarkerFrames=%d RmarkerFrames=%d prefix=BYTE-MATCH\n",
         gRef, T, statusName(st), total, lEnergy, rEnergy, lPos, rNeg);
  sonicDestroyStream(s);
  free(uin);
  free(uref);
  free(uout);
}

/* The caller may drive the ordinary sonicFlushStream() itself before the
   fixed finish; finish must reuse that flush instead of flushing twice, and
   a flush after sealing must be a no-op. */
static void testFlushBeforeFinish(void) {
  static short ref[12000];
  static short exportBuf[12000];
  sonicStream s;
  short rbuf[128 * 2];
  int g = 0, T, collected = 0, written = 0, st, r;

  printf("\n=== CONTRACT: caller flush before fixed finish ===\n");
  CHECK(runReference(1, PULSE_SR, g_mono, PULSE_N, 512, 2.0f, 1.0f, 1.0f, ref,
                   12000, &g, "pref") == 0, "pref reference");
  T = g + 86;
  s = sonicCreateStream(PULSE_SR, 1);
  CHECK(s != NULL, "flush-pref create");
  sonicSetSpeed(s, 2.0f);
  CHECK(sonicFixedBegin(s, T, 4096) == 1, "flush-pref begin");
  while (written < PULSE_N) {
    int n = PULSE_N - written;
    if (n > 512) n = 512;
    CHECK(sonicWriteShortToStream(s, g_mono + written, n) == 1,
          "flush-pref write at %d", written);
    for (;;) {
      r = sonicReadShortFromStream(s, rbuf, 64);
      if (r <= 0) break;
      memcpy(exportBuf + collected, rbuf, (size_t)r * sizeof(short));
      collected += r;
    }
    written += n;
  }
  CHECK(sonicFlushStream(s) == 1, "caller-driven flush succeeds");
  st = sonicFixedFinish(s);
  CHECK(st == SONIC_FIXED_STATUS_PADDED, "finish after caller flush status %s",
        statusName(st));
  CHECK(sonicFixedActualFrames(s) == g, "actual %d != G %d (no double flush)",
        sonicFixedActualFrames(s), g);
  CHECK(sonicFixedPaddingFrames(s) == 86, "padding %d != 86",
        sonicFixedPaddingFrames(s));
  for (;;) {
    r = sonicReadShortFromStream(s, rbuf, 128);
    if (r <= 0) break;
    memcpy(exportBuf + collected, rbuf, (size_t)r * sizeof(short));
    collected += r;
  }
  CHECK(collected == T, "collected %d != T %d", collected, T);
  CHECK(memcmp(exportBuf, ref, (size_t)g * sizeof(short)) == 0,
        "caller-flush path prefix differs from reference");
  CHECK(sonicFlushStream(s) == 1, "flush after sealed finish is a no-op success");
  CHECK(sonicReadShortFromStream(s, rbuf, 128) == 0,
        "read after post-seal flush must still be zero");
  CHECK(sonicFixedSentFrames(s) == T, "sent counter unchanged by late flush");
  sonicDestroyStream(s);
  printf("  caller-flush path: G=%d T=%d status=%s collected=%d prefix=MATCH\n",
         g, T, statusName(st), collected);
}

/* Tempo / pitch-preservation / rate / volume / sample-rate / channel
 * settings must pass through fixed mode untouched. */
static void testSettingsPreserved(void) {
  sonicStream s = sonicCreateStream(22050, 2);
  short rbuf[256 * 2];
  int r, total = 0;

  printf("\n=== CONTRACT: Sonic settings preserved in fixed mode ===\n");
  CHECK(s != NULL, "settings create");
  sonicSetSpeed(s, 1.75f);
  sonicSetPitch(s, 1.0f);
  sonicSetRate(s, 1.0f);
  sonicSetVolume(s, 0.8f);
  sonicSetQuality(s, 1);
  CHECK(sonicFixedBegin(s, 1200, 4096) == 1, "settings begin");
  CHECK(sonicGetSampleRate(s) == 22050, "sample rate preserved");
  CHECK(sonicGetNumChannels(s) == 2, "channel count preserved");
  CHECK(fabsf(sonicGetSpeed(s) - 1.75f) < 1e-6f, "speed preserved");
  CHECK(fabsf(sonicGetPitch(s) - 1.0f) < 1e-6f, "pitch preserved");
  CHECK(fabsf(sonicGetRate(s) - 1.0f) < 1e-6f, "rate preserved");
  CHECK(fabsf(sonicGetVolume(s) - 0.8f) < 1e-6f, "volume preserved");
  CHECK(sonicGetQuality(s) == 1, "quality preserved");
  CHECK(sonicWriteShortToStream(s, g_stereo, 2000) == 1,
        "settings write");
  {
    int st = sonicFixedFinish(s);
    CHECK(st == SONIC_FIXED_STATUS_OK || st == SONIC_FIXED_STATUS_TRUNCATED ||
              st == SONIC_FIXED_STATUS_PADDED,
          "settings finish status %s", statusName(st));
  }
  while ((r = sonicReadShortFromStream(s, rbuf, 256)) > 0) {
    total += r;
  }
  CHECK(total == 1200, "settings export length %d != 1200", total);
  CHECK(sonicGetSampleRate(s) == 22050 && sonicGetNumChannels(s) == 2,
        "rate/channels still set after finish+drain");
  CHECK(fabsf(sonicGetSpeed(s) - 1.75f) < 1e-6f,
        "speed still set after finish");
  sonicDestroyStream(s);
  printf("  settings: sr=22050 ch=2 speed=1.75 pitch=1.0 rate=1.0 "
         "volume=0.8 quality=1 survived; export frames=%d\n", total);
}

/* An empty input stream still yields a well-defined fixed export: Sonic's
   natural length is 0, so finish either pads the whole budget (within cap)
   or reports TOO_SHORT with actual=0 when the cap is too small. */
static void testEmptyStream(void) {
  sonicStream s = sonicCreateStream(16000, 1);
  short buf[600];
  int total = 0, r, st;

  printf("\n=== CONTRACT: empty input stream ===\n");
  sonicSetSpeed(s, 2.0f);
  CHECK(sonicFixedBegin(s, 500, 1000) == 1, "empty begin");
  st = sonicFixedFinish(s);
  CHECK(st == SONIC_FIXED_STATUS_PADDED, "empty pad status %s",
        statusName(st));
  CHECK(sonicFixedActualFrames(s) == 0, "empty actual must be 0, got %d",
        sonicFixedActualFrames(s));
  CHECK(sonicFixedPaddingFrames(s) == 500, "empty padding 500, got %d",
        sonicFixedPaddingFrames(s));
  while ((r = sonicReadShortFromStream(s, buf + total, 256)) > 0) {
    total += r;
  }
  CHECK(total == 500, "empty drain total %d != 500", total);
  CHECK(sonicReadShortFromStream(s, buf, 256) == 0,
        "empty extra read must be 0");
  CHECK(sonicFixedSentFrames(s) == 500, "empty sent counter");
  sonicDestroyStream(s);

  s = sonicCreateStream(16000, 1);
  sonicSetSpeed(s, 2.0f);
  CHECK(sonicFixedBegin(s, 500, 10) == 1, "empty begin tight cap");
  st = sonicFixedFinish(s);
  CHECK(st == SONIC_FIXED_STATUS_TOO_SHORT, "tight-cap status %s",
        statusName(st));
  CHECK(sonicFixedActualFrames(s) == 0, "tight-cap actual 0");
  CHECK(sonicFixedPaddingFrames(s) == 0, "tight-cap no padding");
  sonicDestroyStream(s);
  printf("  empty stream: pad-to-budget and cap-failure paths defined\n");
}

int main(void) {
  buildPulseSignals();

  testBeginValidation();
  testDefaultModeImmediateRead();
  testSettingsPreserved();
  testEmptyStream();
  testFlushBeforeFinish();
  testTooShortReportsActual();
  testFloatFormats();
  testUnsignedCharStereoFormats();

  /* The requested head-to-head comparison: locatable pulses, mono and
     left/right-different stereo, across one-shot, write-while-read, budgets
     on both sides of the natural tail, and a tiny budget with queued output. */
  runMatrixConfig("mono-pulse 16kHz 2.0x", "mono16k", 1, PULSE_SR, g_mono,
                  2.0f);
  runMatrixConfig("stereo-LR-different 16kHz 2.0x", "stereo16k", 2, PULSE_SR,
                  g_stereo, 2.0f);
  /* Non-default sample rate and tempo/pitch-preservation settings must pass
     through untouched and the tail gap must be timed at the right rate. */
  runMatrixConfig("mono-pulse 22050Hz 1.25x", "mono22k", 1, 22050, g_mono,
                  1.25f);

  printf("\n########################################################\n");
  printf("# SUMMARY: %d checks, %d failures\n", g_checks, g_failures);
  printf("# Artifacts (WAV) directory: %s\n", artifactDir());
  printf("########################################################\n");
  return g_failures == 0 ? 0 : 1;
}
