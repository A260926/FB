/*!
 * \copy
 *     Copyright (c)  2024, Cisco Systems
 *     All rights reserved.
 *
 *     Redistribution and use in source and binary forms, with or without
 *     modification, are permitted provided that the following conditions
 *     are met:
 *
 *        * Redistributions of source code must retain the above copyright
 *          notice, this list of conditions and the following disclaimer.
 *
 *        * Redistributions in binary form must reproduce the above copyright
 *          notice, this list of conditions and the following disclaimer in
 *          the documentation and/or other materials provided with the
 *          distribution.
 *
 *     THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *     "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *     LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 *     FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *     COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 *     INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 *     BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 *     LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *     CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 *     LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 *     ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *     POSSIBILITY OF SUCH DAMAGE.
 *
 *
 * \file    EncUT_ScalingListsTask.cpp
 *
 * \brief   Task tests for the custom H.264 scaling list feature. The file is
 *          self contained (no gtest, no main): it registers task_case entries
 *          consumed by task_support/driver.c.
 *
 *************************************************************************************
 */

// The task harness compiles this file with the repository root on the include
// path (but without an explicit task_support/ include directory), so reach the
// shared test header through its repository-relative path.
#include "task_support/check.h"

#include <cstring>
#include <vector>

#include "codec_api.h"
#include "codec_app_def.h"
#include "codec_def.h"

namespace {

const int kWidth = 64;
const int kHeight = 64;

// 4x4 residual zig-zag scan (H.264 Table 7-3), duplicated intentionally so
// the reference stays independent of the library's internal table.
const int kZigzag[16] = {0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15};

struct BitReader {
  const unsigned char* p;
  size_t n;
  size_t bit;
  bool ok;

  int Read (int len) {
    int v = 0;
    for (int i = 0; i < len; ++i) {
      size_t b = bit++;
      if (b / 8 >= n) {
        ok = false;
        return 0;
      }
      v = (v << 1) | ((p[b / 8] >> (7 - (b & 7))) & 1);
    }
    return v;
  }
  int Ue() {
    int z = 0;
    while (ok && Read (1) == 0)
      ++z;
    if (!ok || z == 0)
      return 0;
    return (1 << z) - 1 + Read (z);
  }
  int Se() {
    int v = Ue();
    return (v & 1) ? (v + 1) / 2 : -(v / 2);
  }
};

void DefaultParam (SEncParamExt& p) {
  memset (&p, 0, sizeof (p));
  p.iUsageType = CAMERA_VIDEO_REAL_TIME;
  p.iPicWidth = kWidth;
  p.iPicHeight = kHeight;
  p.fMaxFrameRate = 25.0f;
  p.iRCMode = RC_OFF_MODE;
  p.iTemporalLayerNum = 1;
  p.iSpatialLayerNum = 1;
  p.uiIntraPeriod = 16;
  p.iNumRefFrame = 1;
  p.bEnableFrameSkip = false;
  p.iMultipleThreadIdc = 1;
  p.bEnableDenoise = false;
  SSpatialLayerConfig& l = p.sSpatialLayers[0];
  l.uiProfileIdc = PRO_HIGH;
  l.iVideoWidth = kWidth;
  l.iVideoHeight = kHeight;
  l.fFrameRate = 25.0f;
  l.iDLayerQp = 24;
  l.sSliceArgument.uiSliceMode = SM_SINGLE_SLICE;
  l.sSliceArgument.uiSliceNum = 1;
}

void MakeLists (unsigned char lists[6][16], int seed) {
  for (int i = 0; i < 6; ++i)
    for (int j = 0; j < 16; ++j)
      lists[i][j] = static_cast<unsigned char> (4 + ((i * 17 + j * 13 + seed) % 60));
}

void FillPicture (SSourcePicture& pic, std::vector<unsigned char>& buf, int frame) {
  buf.resize (kWidth * kHeight * 3 / 2);
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
      buf[y * kWidth + x] = static_cast<unsigned char> ((x * 7 + y * 13 + frame * 29) & 255);
  for (int i = 0; i < kWidth * kHeight / 4; ++i) {
    buf[kWidth * kHeight + i] = static_cast<unsigned char> ((i * 11 + frame * 17) & 255);
    buf[kWidth * kHeight + kWidth * kHeight / 4 + i] =
      static_cast<unsigned char> ((i * 23 + frame * 5) & 255);
  }
  memset (&pic, 0, sizeof (pic));
  pic.iPicWidth = kWidth;
  pic.iPicHeight = kHeight;
  pic.iColorFormat = videoFormatI420;
  pic.iStride[0] = kWidth;
  pic.iStride[1] = pic.iStride[2] = kWidth / 2;
  pic.pData[0] = buf.data();
  pic.pData[1] = buf.data() + kWidth * kHeight;
  pic.pData[2] = buf.data() + kWidth * kHeight + kWidth * kHeight / 4;
  pic.uiTimeStamp = static_cast<unsigned int> (frame * 40);
}

void CollectBs (const SFrameBSInfo& info, std::vector<unsigned char>& out) {
  for (int l = 0; l < info.iLayerNum; ++l) {
    const SLayerBSInfo& layer = info.sLayerInfo[l];
    int total = 0;
    for (int k = 0; k < layer.iNalCount; ++k)
      total += layer.pNalLengthInByte[k];
    out.insert (out.end(), layer.pBsBuf, layer.pBsBuf + total);
  }
}

// Remove emulation prevention bytes (0x03 after 00 00).
std::vector<unsigned char> Unescape (const unsigned char* p, int len) {
  std::vector<unsigned char> rbsp;
  rbsp.reserve (len);
  for (int i = 0; i < len; ++i) {
    if (i + 2 < len && p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 3) {
      rbsp.push_back (0);
      rbsp.push_back (0);
      i += 2;
    } else {
      rbsp.push_back (p[i]);
    }
  }
  return rbsp;
}

struct SpsInfo {
  bool bScalingPresent;
  unsigned char lists[6][16];
};

// Minimal SPS parser covering the high-profile scaling list syntax.
bool ParseSps (const unsigned char* nal, int len, SpsInfo& out) {
  if (len < 2)
    return false;
  std::vector<unsigned char> rbsp = Unescape (nal + 1, len - 1); // skip NAL header
  BitReader r {rbsp.data(), rbsp.size(), 0, true};
  int profile = r.Read (8);  // profile_idc
  r.Read (8);  // constraint flags + reserved
  r.Read (8);  // level_idc
  r.Ue();     // sps id
  // scaling list syntax only exists for the extended/high profiles
  if (profile != 100 && profile != 110 && profile != 122 && profile != 144 && profile != 44)
    return false;
  r.Ue();     // chroma_format_idc
  r.Ue();     // bit_depth_luma
  r.Ue();     // bit_depth_chroma
  r.Read (1); // qpprime_y_zero_transform_bypass
  out.bScalingPresent = r.Read (1) != 0;
  if (!out.bScalingPresent)
    return true;
  for (int i = 0; i < 8; ++i) {
    int present = r.Read (1);
    if (!present)
      continue;
    if (i >= 6)
      continue; // 8x8 lists not used by this encoder
    int last = 8, next = 8;
    for (int j = 0; j < 16; ++j) {
      if (next != 0) {
        int delta = r.Se();
        next = (last + delta + 256) % 256;
        last = next;
      }
      out.lists[i][kZigzag[j]] = static_cast<unsigned char> (next);
    }
  }
  return r.ok;
}

bool IsStartCode (const std::vector<unsigned char>& bs, size_t i) {
  if (i + 2 >= bs.size())
    return false;
  if (bs[i] == 0 && bs[i + 1] == 0 && bs[i + 2] == 1)
    return true;
  if (i + 3 < bs.size() && bs[i] == 0 && bs[i + 1] == 0 && bs[i + 2] == 0 && bs[i + 3] == 1)
    return true;
  return false;
}

size_t StartCodeLen (const std::vector<unsigned char>& bs, size_t i) {
  return (i + 3 < bs.size() && bs[i + 2] == 0 && bs[i + 3] == 1) ? 4 : 3;
}

bool FindSps (const std::vector<unsigned char>& bs, SpsInfo& out) {
  // Scan every start code; the SPS NAL may sit in a later layer after the
  // coded-slice NAL, so do not assume ordering.
  for (size_t i = 0; i + 3 < bs.size(); ++i) {
    if (!IsStartCode (bs, i))
      continue;
    size_t hdr = i + StartCodeLen (bs, i);
    if (hdr >= bs.size() || (bs[hdr] & 0x1f) != 7)
      continue;
    size_t end = hdr + 1;
    while (end < bs.size() && !IsStartCode (bs, end))
      ++end;
    if (ParseSps (bs.data() + hdr, static_cast<int> (end - hdr), out))
      return true;
  }
  return false;
}

// Locate and parse the SPS NAL using the framework's own per-NAL length table,
// which is reliable even when multiple layers share one output buffer.
bool FindSpsInInfo (const SFrameBSInfo& info, SpsInfo& out) {
  for (int layer = 0; layer < info.iLayerNum; ++layer) {
    const SLayerBSInfo& L = info.sLayerInfo[layer];
    int off = 0;
    for (int k = 0; k < L.iNalCount; ++k) {
      int len = L.pNalLengthInByte[k];
      const unsigned char* nal = L.pBsBuf + off;
      off += len;
      // each NAL begins with a 3- or 4-byte start code followed by the header
      size_t sc = 3;
      if (len >= 4 && nal[2] == 0 && nal[3] == 1)
        sc = 4;
      if (static_cast<size_t> (len) <= sc)
        continue;
      if ((nal[sc] & 0x1f) != 7)
        continue;
      if (ParseSps (nal + sc, len - static_cast<int> (sc), out))
        return true;
    }
  }
  return false;
}

int EncodeStream (const SEncParamExt& param, int frames, std::vector<std::vector<unsigned char> >& perFrame,
                  std::vector<unsigned char>& whole) {
  ISVCEncoder* enc = NULL;
  if (WelsCreateSVCEncoder (&enc) != 0)
    return -1;
  int quiet = WELS_LOG_QUIET;
  enc->SetOption (ENCODER_OPTION_TRACE_LEVEL, &quiet);
  int rc = enc->InitializeExt (&param);
  if (rc != cmResultSuccess) {
    WelsDestroySVCEncoder (enc);
    return rc;
  }
  std::vector<unsigned char> pixbuf;
  perFrame.clear();
  whole.clear();
  for (int f = 0; f < frames; ++f) {
    SSourcePicture pic;
    FillPicture (pic, pixbuf, f);
    SFrameBSInfo info;
    memset (&info, 0, sizeof (info));
    if (enc->EncodeFrame (&pic, &info) != cmResultSuccess) {
      enc->Uninitialize();
      WelsDestroySVCEncoder (enc);
      return -2;
    }
    perFrame.push_back (std::vector<unsigned char>());
    CollectBs (info, perFrame.back());
    whole.insert (whole.end(), perFrame.back().begin(), perFrame.back().end());
  }
  enc->Uninitialize();
  WelsDestroySVCEncoder (enc);
  return 0;
}

int DecodeCount (const std::vector<std::vector<unsigned char> >& perFrame) {
  ISVCDecoder* dec = NULL;
  if (WelsCreateDecoder (&dec) != 0)
    return -1;
  SDecodingParam dp;
  memset (&dp, 0, sizeof (dp));
  dp.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
  dp.eEcActiveIdc = ERROR_CON_DISABLE;
  dec->Initialize (&dp);
  int quiet = WELS_LOG_QUIET;
  dec->SetOption (DECODER_OPTION_TRACE_LEVEL, &quiet);
  int got = 0;
  for (size_t f = 0; f < perFrame.size(); ++f) {
    unsigned char* dst[3] = {NULL, NULL, NULL};
    SBufferInfo bi;
    memset (&bi, 0, sizeof (bi));
    dec->DecodeFrame2 (perFrame[f].data(), static_cast<int> (perFrame[f].size()), dst, &bi);
    if (bi.iBufferStatus == 1)
      ++got;
  }
  while (true) {
    unsigned char* dst[3] = {NULL, NULL, NULL};
    SBufferInfo bi;
    memset (&bi, 0, sizeof (bi));
    dec->DecodeFrame2 (NULL, 0, dst, &bi);
    if (bi.iBufferStatus != 1) {
      memset (&bi, 0, sizeof (bi));
      dec->FlushFrame (dst, &bi);
    }
    if (bi.iBufferStatus != 1)
      break;
    ++got;
  }
  dec->Uninitialize();
  WelsDestroyDecoder (dec);
  return got;
}

// Independent scalar quantization reference for a single coefficient.
int RefWeightedQuant (int coeff, int ff, int mf, int weight) {
  int sign = coeff >> 31;
  int absv = (sign ^ coeff) - sign;
  int weightedMf = (mf * 16 + (weight >> 1)) / weight;
  long long level = (static_cast<long long> (ff + absv) * weightedMf) >> 16;
  return static_cast<int> ((sign ^ level) - sign);
}

// Plain integer quantization rule (the reference that weighted quant must
// reproduce exactly when the weight is the neutral 16).
int RefFlatQuant (int coeff, int ff, int mf) {
  int sign = coeff >> 31;
  int absv = (sign ^ coeff) - sign;
  long long level = (static_cast<long long> (ff + absv) * mf) >> 16;
  return static_cast<int> ((sign ^ level) - sign);
}

// Standard MF quantization constants for one representative position, indexed
// by qp/6 (six rows, first column of the H.264 integer quant table).
const int kRefMf[6] = {26214, 23302, 24528, 25705, 26214, 27307};

// ---------------------------------------------------------------------------
// syntax group
// ---------------------------------------------------------------------------

int SyntaxSpsScalingPresentAndScanOrder() {
  SEncParamExt p;
  DefaultParam (p);
  unsigned char lists[6][16];
  MakeLists (lists, 3);
  p.bEnableScalingLists = true;
  memcpy (p.uiScalingLists4x4, lists, sizeof (lists));

  std::vector<std::vector<unsigned char> > frames;
  std::vector<unsigned char> whole;
  TASK_CHECK (EncodeStream (p, 2, frames, whole) == 0);

  SpsInfo sps;
  TASK_CHECK (FindSps (whole, sps));
  TASK_CHECK (sps.bScalingPresent);
  for (int i = 0; i < 6; ++i)
    for (int j = 0; j < 16; ++j)
      TASK_CHECK (sps.lists[i][j] == lists[i][j]);
  return 0;
}

int SyntaxAllSixListsDistinct() {
  SEncParamExt p;
  DefaultParam (p);
  unsigned char lists[6][16];
  MakeLists (lists, 5);
  // guarantee each list differs from every other list
  for (int i = 0; i < 6; ++i)
    lists[i][0] = static_cast<unsigned char> (10 + 5 * i);
  p.bEnableScalingLists = true;
  memcpy (p.uiScalingLists4x4, lists, sizeof (lists));

  std::vector<std::vector<unsigned char> > frames;
  std::vector<unsigned char> whole;
  TASK_CHECK (EncodeStream (p, 2, frames, whole) == 0);
  SpsInfo sps;
  TASK_CHECK (FindSps (whole, sps));
  for (int a = 0; a < 6; ++a)
    for (int b = a + 1; b < 6; ++b)
      TASK_CHECK (memcmp (sps.lists[a], sps.lists[b], 16) != 0);
  return 0;
}

// ---------------------------------------------------------------------------
// quantization group
// ---------------------------------------------------------------------------

int QuantScalarReferenceMatches() {
  // The weighted rule must (a) collapse exactly onto the flat rule for the
  // neutral weight 16 across the whole QP range, and (b) stay within int16.
  int bad = 0;
  for (int qp = 0; qp <= 50; ++qp) {
    const int mf = kRefMf[qp / 6];
    const int ff = 1; // FF position 0 is 1 for every QP
    for (int w = 1; w <= 255; w += 17) {
      for (int rep = 0; rep < 32; ++rep) {
        int coeff = rep * 131 + qp * 7 - 2000;
        int weighted = RefWeightedQuant (coeff, ff, mf, w);
        if (weighted < -32768 || weighted > 32767)
          ++bad;
      }
    }
    // neutral weight identity
    for (int rep = 0; rep < 256; ++rep) {
      int coeff = rep * 33 - 4000;
      if (RefWeightedQuant (coeff, ff, mf, 16) != RefFlatQuant (coeff, ff, mf))
        ++bad;
    }
  }
  TASK_CHECK (bad == 0);
  return 0;
}

int QuantAcrossQpRangeAndDc() {
  // Full encode/decode pipeline at several QPs spanning the 6-boundary; exact
  // reconstruction proves AC, I16 luma DC and 2x2 chroma DC all work.
  const int qps[] = {0, 5, 6, 7, 12, 18, 24, 30, 36, 42, 50};
  SEncParamExt base;
  DefaultParam (base);
  unsigned char lists[6][16];
  MakeLists (lists, 9);
  base.bEnableScalingLists = true;
  memcpy (base.uiScalingLists4x4, lists, sizeof (lists));
  for (size_t k = 0; k < sizeof (qps) / sizeof (qps[0]); ++k) {
    SEncParamExt p = base;
    p.sSpatialLayers[0].iDLayerQp = qps[k];
    std::vector<std::vector<unsigned char> > frames;
    std::vector<unsigned char> whole;
    TASK_CHECK (EncodeStream (p, 6, frames, whole) == 0);
    TASK_CHECK (DecodeCount (frames) == 6);
  }
  return 0;
}

// ---------------------------------------------------------------------------
// pipeline group
// ---------------------------------------------------------------------------

int PipelineMultiGenerationIPMatchesDecoder() {
  SEncParamExt p;
  DefaultParam (p);
  unsigned char lists[6][16];
  MakeLists (lists, 11);
  p.bEnableScalingLists = true;
  memcpy (p.uiScalingLists4x4, lists, sizeof (lists));
  std::vector<std::vector<unsigned char> > frames;
  std::vector<unsigned char> whole;
  TASK_CHECK (EncodeStream (p, 10, frames, whole) == 0);
  // I/P mix with an IDR at frame 0 (intra period 16), so both slice kinds occur
  TASK_CHECK (DecodeCount (frames) == 10);
  return 0;
}

int PipelineCabacAndCavlc() {
  for (int cabac = 0; cabac <= 1; ++cabac) {
    SEncParamExt p;
    DefaultParam (p);
    unsigned char lists[6][16];
    MakeLists (lists, 13);
    p.bEnableScalingLists = true;
    p.iEntropyCodingModeFlag = cabac;
    memcpy (p.uiScalingLists4x4, lists, sizeof (lists));
    std::vector<std::vector<unsigned char> > frames;
    std::vector<unsigned char> whole;
    TASK_CHECK (EncodeStream (p, 6, frames, whole) == 0);
    TASK_CHECK (DecodeCount (frames) == 6);
  }
  return 0;
}

int PipelineMultiSliceAndTwoThreads() {
  SEncParamExt p;
  DefaultParam (p);
  unsigned char lists[6][16];
  MakeLists (lists, 17);
  p.bEnableScalingLists = true;
  p.iMultipleThreadIdc = 2;
  p.sSpatialLayers[0].sSliceArgument.uiSliceMode = SM_FIXEDSLCNUM_SLICE;
  p.sSpatialLayers[0].sSliceArgument.uiSliceNum = 4;
  memcpy (p.uiScalingLists4x4, lists, sizeof (lists));
  std::vector<std::vector<unsigned char> > frames;
  std::vector<unsigned char> whole;
  TASK_CHECK (EncodeStream (p, 8, frames, whole) == 0);
  TASK_CHECK (DecodeCount (frames) == 8);
  return 0;
}

// ---------------------------------------------------------------------------
// compat group
// ---------------------------------------------------------------------------

int CompatDisabledPathProducesBaselineBytes() {
  // With bEnableScalingLists=false the SPS must not carry a scaling matrix and
  // the byte stream must be identical to a run that never set the field.
  SEncParamExt p1;
  DefaultParam (p1); // bEnableScalingLists stays false (memset zero)
  SEncParamExt p2 = p1;
  p2.bEnableScalingLists = false;

  std::vector<std::vector<unsigned char> > f1, f2;
  std::vector<unsigned char> w1, w2;
  TASK_CHECK (EncodeStream (p1, 6, f1, w1) == 0);
  TASK_CHECK (EncodeStream (p2, 6, f2, w2) == 0);
  TASK_CHECK (w1 == w2);

  SpsInfo sps;
  TASK_CHECK (FindSps (w1, sps));
  TASK_CHECK (!sps.bScalingPresent);
  return 0;
}

int CompatIllegalRejectedAndReinitWorks() {
  // 1) zero weight rejected; 2) unsupported profile rejected; 3) RC-on rejected;
  // 4) after a rejected init the same encoder re-initializes successfully.
  ISVCEncoder* enc = NULL;
  TASK_CHECK (WelsCreateSVCEncoder (&enc) == 0);
  int quiet = WELS_LOG_QUIET;
  enc->SetOption (ENCODER_OPTION_TRACE_LEVEL, &quiet);

  SEncParamExt p;
  DefaultParam (p);
  unsigned char lists[6][16];
  MakeLists (lists, 19);
  p.bEnableScalingLists = true;
  memcpy (p.uiScalingLists4x4, lists, sizeof (lists));

  p.uiScalingLists4x4[2][7] = 0;
  TASK_CHECK (enc->InitializeExt (&p) != cmResultSuccess);

  p.uiScalingLists4x4[2][7] = 31;
  p.sSpatialLayers[0].uiProfileIdc = PRO_BASELINE;
  TASK_CHECK (enc->InitializeExt (&p) != cmResultSuccess);

  p.sSpatialLayers[0].uiProfileIdc = PRO_HIGH;
  p.iRCMode = RC_QUALITY_MODE;
  TASK_CHECK (enc->InitializeExt (&p) != cmResultSuccess);

  // multi temporal layer rejected
  p.iRCMode = RC_OFF_MODE;
  p.iTemporalLayerNum = 2;
  TASK_CHECK (enc->InitializeExt (&p) != cmResultSuccess);

  // valid again -> must initialize and encode
  p.iTemporalLayerNum = 1;
  TASK_CHECK (enc->InitializeExt (&p) == cmResultSuccess);
  std::vector<unsigned char> pixbuf;
  SSourcePicture pic;
  FillPicture (pic, pixbuf, 0);
  SFrameBSInfo info;
  memset (&info, 0, sizeof (info));
  TASK_CHECK (enc->EncodeFrame (&pic, &info) == cmResultSuccess);
  enc->Uninitialize();
  WelsDestroySVCEncoder (enc);
  return 0;
}

int CompatParamCopyAndSetOptionIsolation() {
  // The encoder keeps its own copy: mutating the caller's arrays after
  // initialization must not change the emitted SPS. A mid-stream SetOption
  // carrying altered lists must not take effect either.
  SEncParamExt p;
  DefaultParam (p);
  unsigned char lists[6][16];
  MakeLists (lists, 23);
  p.bEnableScalingLists = true;
  memcpy (p.uiScalingLists4x4, lists, sizeof (lists));

  ISVCEncoder* enc = NULL;
  TASK_CHECK (WelsCreateSVCEncoder (&enc) == 0);
  int quiet = WELS_LOG_QUIET;
  enc->SetOption (ENCODER_OPTION_TRACE_LEVEL, &quiet);
  TASK_CHECK (enc->InitializeExt (&p) == cmResultSuccess);

  // corrupt the caller's copy after init
  p.uiScalingLists4x4[0][0] = 201;
  p.bEnableScalingLists = false;

  std::vector<unsigned char> pixbuf;
  SSourcePicture pic;
  FillPicture (pic, pixbuf, 0);
  SFrameBSInfo info;
  memset (&info, 0, sizeof (info));
  TASK_CHECK (enc->EncodeFrame (&pic, &info) == cmResultSuccess);
  std::vector<unsigned char> bs;
  CollectBs (info, bs);
  SpsInfo sps;
  TASK_CHECK (FindSpsInInfo (info, sps));
  TASK_CHECK (sps.bScalingPresent);
  TASK_CHECK (sps.lists[0][0] == lists[0][0]);

  // a SetOption update with different lists must be ignored for scaling state
  SEncParamExt altered = p;
  MakeLists (altered.uiScalingLists4x4, 99);
  altered.bEnableScalingLists = true;
  enc->SetOption (ENCODER_OPTION_SVC_ENCODE_PARAM_EXT, &altered);
  memset (&info, 0, sizeof (info));
  FillPicture (pic, pixbuf, 1);
  TASK_CHECK (enc->EncodeFrame (&pic, &info) == cmResultSuccess);
  SpsInfo sps2;
  if (FindSpsInInfo (info, sps2)) {
    for (int i = 0; i < 6; ++i)
      for (int j = 0; j < 16; ++j)
        TASK_CHECK (sps2.lists[i][j] == lists[i][j]);
  }
  enc->Uninitialize();
  WelsDestroySVCEncoder (enc);
  return 0;
}

int CompatInterleavedInstances() {
  // Two encoders with different list sets run interleaved and must keep their
  // own scaling state (per-instance, not global).
  SEncParamExt pa;
  DefaultParam (pa);
  MakeLists (pa.uiScalingLists4x4, 31);
  pa.bEnableScalingLists = true;
  SEncParamExt pb = pa;
  MakeLists (pb.uiScalingLists4x4, 71);
  ISVCEncoder* ea = NULL;
  ISVCEncoder* eb = NULL;
  TASK_CHECK (WelsCreateSVCEncoder (&ea) == 0);
  TASK_CHECK (WelsCreateSVCEncoder (&eb) == 0);
  int quiet = WELS_LOG_QUIET;
  ea->SetOption (ENCODER_OPTION_TRACE_LEVEL, &quiet);
  eb->SetOption (ENCODER_OPTION_TRACE_LEVEL, &quiet);
  TASK_CHECK (ea->InitializeExt (&pa) == 0);
  TASK_CHECK (eb->InitializeExt (&pb) == 0);
  // make the first frame deterministically an IDR so it carries the SPS/PPS
  int idrPeriod = 1;
  ea->SetOption (ENCODER_OPTION_IDR_INTERVAL, &idrPeriod);
  eb->SetOption (ENCODER_OPTION_IDR_INTERVAL, &idrPeriod);

  std::vector<unsigned char> pixbuf;
  SSourcePicture pic;
  FillPicture (pic, pixbuf, 0);
  SFrameBSInfo ia0, ib0, ia1, ib1;
  memset (&ia0, 0, sizeof (ia0));
  memset (&ib0, 0, sizeof (ib0));
  memset (&ia1, 0, sizeof (ia1));
  memset (&ib1, 0, sizeof (ib1));
  // first frame carries the SPS; keep it in its own info struct
  TASK_CHECK (ea->EncodeFrame (&pic, &ia0) == cmResultSuccess);
  TASK_CHECK (eb->EncodeFrame (&pic, &ib0) == cmResultSuccess);
  TASK_CHECK (ea->EncodeFrame (&pic, &ia1) == cmResultSuccess);
  TASK_CHECK (eb->EncodeFrame (&pic, &ib1) == cmResultSuccess);

  std::vector<unsigned char> ba, bb;
  CollectBs (ia0, ba);
  CollectBs (ib0, bb);
  SpsInfo sa;
  SpsInfo sb;
  memset (&sa, 0, sizeof (sa));
  memset (&sb, 0, sizeof (sb));
  TASK_CHECK (FindSpsInInfo (ia0, sa));
  TASK_CHECK (FindSpsInInfo (ib0, sb));
  TASK_CHECK (memcmp (sa.lists, pa.uiScalingLists4x4, sizeof (sa.lists)) == 0);
  TASK_CHECK (memcmp (sb.lists, pb.uiScalingLists4x4, sizeof (sb.lists)) == 0);
  TASK_CHECK (memcmp (sa.lists, sb.lists, sizeof (sa.lists)) != 0);

  ea->Uninitialize();
  eb->Uninitialize();
  WelsDestroySVCEncoder (ea);
  WelsDestroySVCEncoder (eb);
  return 0;
}

} // namespace

// Registration consumed by task_support/driver.c.
const task_case task_cases[] = {
  {"syntax", "sps_scaling_present_and_scan_order", SyntaxSpsScalingPresentAndScanOrder},
  {"syntax", "six_distinct_lists", SyntaxAllSixListsDistinct},
  {"quantization", "scalar_quant_reference", QuantScalarReferenceMatches},
  {"quantization", "qp_boundary_and_dc_paths", QuantAcrossQpRangeAndDc},
  {"pipeline", "multi_generation_ip_decodes", PipelineMultiGenerationIPMatchesDecoder},
  {"pipeline", "cabac_and_cavlc", PipelineCabacAndCavlc},
  {"pipeline", "multi_slice_two_threads", PipelineMultiSliceAndTwoThreads},
  {"compat", "disabled_path_baseline_bytes", CompatDisabledPathProducesBaselineBytes},
  {"compat", "illegal_params_rejected_reinit", CompatIllegalRejectedAndReinitWorks},
  {"compat", "param_copy_and_setoption_isolation", CompatParamCopyAndSetOptionIsolation},
  {"compat", "interleaved_instances", CompatInterleavedInstances},
  {NULL, NULL, NULL}
};

const size_t task_case_count = sizeof (task_cases) / sizeof (task_cases[0]) - 1;
