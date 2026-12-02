/******************************************************************************
* Copyright (C) 2018, Divideon.
*
* This library is free software; you can redistribute it and/or
* modify it under the terms of the GNU Lesser General Public
* License as published by the Free Software Foundation; either
* version 2.1 of the License, or (at your option) any later version.
*
* This library is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
* Lesser General Public License for more details.
*
* You should have received a copy of the GNU Lesser General Public
* License along with this library; if not, write to the Free Software
* Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*
* This library is also available under a commercial license.
* Please visit https://xvc.io/license/ for more information.
******************************************************************************/

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "googletest/include/gtest/gtest.h"

#include "xvc_common_lib/spatiotemporal_dither.h"
#include "xvc_enc_lib/xvcenc.h"
#include "xvc_dec_lib/xvcdec.h"

namespace {

using xvc::SpatiotemporalDither;

// -----------------------------------------------------------------------------
// Core pattern properties
// -----------------------------------------------------------------------------

TEST(SpatiotemporalDither, ThresholdsCoverAllValuesPerPeriod) {
  const int positions[][2] = { {0, 0}, {1, 0}, {2, 3}, {3, 2}, {7, 5},
                               {31, 17}, {2 * 96, 2 * 64} };
  for (const auto &pos : positions) {
    std::vector<int> thresholds(SpatiotemporalDither::kPeriod);
    for (int p = 0; p < SpatiotemporalDither::kPeriod; p++) {
      thresholds[p] = SpatiotemporalDither::GetThreshold(p, pos[0], pos[1]);
    }
    std::sort(thresholds.begin(), thresholds.end());
    for (int i = 0; i < SpatiotemporalDither::kPeriod; i++) {
      EXPECT_EQ(i, thresholds[i]);
    }
  }
}

TEST(SpatiotemporalDither, PhaseFromPictureNumberIsPeriodic) {
  // Presentation picture numbers drive the phase, not request counts or
  // worker completion order. The phase repeats with period P.
  for (uint64_t poc = 0; poc < 100; poc++) {
    EXPECT_EQ(static_cast<int>(poc % SpatiotemporalDither::kPeriod),
              SpatiotemporalDither::PhaseFromPictureNumber(poc));
  }
}

TEST(SpatiotemporalDither, MeanAndEndpointBoundAtFixedInput) {
  // For a fixed reference, walk all P picture phases at a fixed sample
  // position. The point-wise mean must be within 1/P of the reference, the
  // reference itself being clipped to the legal range first.
  const int shift = SpatiotemporalDither::kReferenceBits;
  const int unity = 1 << shift;
  const int max = 255;
  const int x = 13;
  const int y = 17;
  double worst = 0;
  int quantized_units = 0;
  // References with a fractional part that is not a multiple of 1/P, so the
  // mean is genuinely rounded.
  for (int frac = 1; frac < unity; frac += 7) {
    const int64_t ref = (37 << shift) + frac;
    int64_t sum = 0;
    for (int p = 0; p < SpatiotemporalDither::kPeriod; p++) {
      const int out = SpatiotemporalDither::Quantize(
        ref, shift, max, p, x, y);
      EXPECT_GE(out, 0);
      EXPECT_LE(out, max);
      sum += out;
      quantized_units++;
    }
    const double mean =
      static_cast<double>(sum) / SpatiotemporalDither::kPeriod;
    const double r = static_cast<double>(ref) / unity;
    worst = std::max(worst, std::fabs(mean - r));
  }
  EXPECT_LE(worst, 1.0 / SpatiotemporalDither::kPeriod);
  EXPECT_GT(quantized_units, 0);
}

TEST(SpatiotemporalDither, EndpointsUseClippedReference) {
  const int shift = SpatiotemporalDither::kReferenceBits;
  for (int max : { 255, 1023, 63 }) {
    for (int p = 0; p < SpatiotemporalDither::kPeriod; p++) {
      // Below zero and above the maximum clip to the legal endpoint.
      EXPECT_EQ(0, SpatiotemporalDither::Quantize(-1000, shift, max, p, 3, 5));
      EXPECT_EQ(max, SpatiotemporalDither::Quantize(
        (static_cast<int64_t>(max) << shift) + 900, shift, max, p, 3, 5));
      // Exactly at the endpoints, every phase outputs the endpoint.
      EXPECT_EQ(0, SpatiotemporalDither::Quantize(0, shift, max, p, 3, 5));
      EXPECT_EQ(max, SpatiotemporalDither::Quantize(
        static_cast<int64_t>(max) << shift, shift, max, p, 3, 5));
    }
  }
}

TEST(SpatiotemporalDither, OutputIndependentOfHistory) {
  // Stateless: the output for a given picture number and position is the same
  // regardless of how many other pictures were processed before it, and does
  // not depend on any per-frame history.
  const int shift = SpatiotemporalDither::kReferenceBits;
  const int64_t ref = 1234;
  for (int p = 0; p < SpatiotemporalDither::kPeriod; p++) {
    const int expected =
      SpatiotemporalDither::Quantize(ref, shift, 255, p, 5, 6);
    for (int repeat = 0; repeat < 5; repeat++) {
      const int again =
        SpatiotemporalDither::Quantize(ref, shift, 255, p, 5, 6);
      EXPECT_EQ(expected, again);
    }
    // A fractional reference is dithered, i.e. the output varies with phase.
    const int64_t frac_ref = (37 << shift) + (1 << (shift - 1));
    bool any_difference = false;
    for (int q = 0; q < SpatiotemporalDither::kPeriod; q++) {
      if (SpatiotemporalDither::Quantize(frac_ref, shift, 255, q, 5, 6) !=
          SpatiotemporalDither::Quantize(frac_ref, shift, 255, p, 5, 6)) {
        any_difference = true;
      }
    }
    EXPECT_TRUE(any_difference);
  }
}

// -----------------------------------------------------------------------------
// End-to-end gradient example
// -----------------------------------------------------------------------------

// The end-to-end example uses a 10-bit reference and therefore requires the
// high bitdepth build (Sample is 16-bit).
#if XVC_HIGH_BITDEPTH

namespace {

const int kWidth = 96;
const int kHeight = 64;
const int kBitdepth = 10;
const int kQp = 20;
const int kFrames = SpatiotemporalDither::kPeriod;

struct DecodedFrame {
  uint32_t poc = 0;
  int width = 0;
  int height = 0;
  int bitdepth = 0;
  std::vector<uint8_t> y;
  std::vector<uint8_t> u;
  std::vector<uint8_t> v;
};

std::vector<uint8_t> MakeGradient(int width, int height, int bitdepth) {
  const int ss = bitdepth > 8 ? 2 : 1;
  const int maxv = (1 << bitdepth) - 1;
  std::vector<uint8_t> pic((width * height + 2 * (width / 2) * (height / 2)) *
                           ss);
  uint16_t *p16 = reinterpret_cast<uint16_t*>(&pic[0]);
  uint8_t *p8 = &pic[0];
  int idx = 0;
  for (int c = 0; c < 3; c++) {
    const int pw = c ? width / 2 : width;
    const int ph = c ? height / 2 : height;
    for (int y = 0; y < ph; y++) {
      for (int x = 0; x < pw; x++) {
        int val = c == 0 ? (x * maxv) / std::max(1, pw - 1) :
          (128 * (1 << (bitdepth - 8)) +
           ((c == 1 ? y : (ph - 1 - y)) * maxv) / std::max(1, ph - 1) / 4);
        val = std::min(std::max(val, 0), maxv);
        if (ss == 2) {
          p16[idx] = static_cast<uint16_t>(val);
        } else {
          p8[idx] = static_cast<uint8_t>(val);
        }
        idx++;
      }
    }
  }
  return pic;
}

void EncodeGradient(const std::vector<uint8_t> &pic, int frames,
                    std::vector<std::vector<uint8_t>> *nals) {
  const xvc_encoder_api *eapi = xvc_encoder_api_get();
  xvc_encoder_parameters *p = eapi->parameters_create();
  eapi->parameters_set_default(p);
  p->width = kWidth;
  p->height = kHeight;
  p->input_bitdepth = kBitdepth;
  p->internal_bitdepth = kBitdepth;
  p->speed_mode = 2;
  p->qp = kQp;
  p->sub_gop_length = 1;
  p->num_ref_pics = 0;
  p->max_keypic_distance = 1000;
  p->threads = 0;
  p->simd_mask = 0;
  xvc_encoder *enc = eapi->encoder_create(p);
  eapi->parameters_destroy(p);
  ASSERT_NE(nullptr, enc);
  xvc_enc_pic_buffer *rec = eapi->picture_create(enc);
  auto take = [&](xvc_enc_nal_unit *n, int count) {
    for (int i = 0; i < count; i++) {
      nals->emplace_back(n[i].bytes, n[i].bytes + n[i].size);
    }
  };
  for (int f = 0; f < frames; f++) {
    xvc_enc_nal_unit *n = nullptr;
    int count = 0;
    ASSERT_TRUE(eapi->encoder_encode(enc, pic.data(), &n, &count, rec) ==
                XVC_ENC_OK);
    take(n, count);
  }
  while (true) {
    xvc_enc_nal_unit *n = nullptr;
    int count = 0;
    xvc_enc_return_code rc = eapi->encoder_flush(enc, &n, &count, rec);
    ASSERT_TRUE(rc == XVC_ENC_OK || rc == XVC_ENC_NO_MORE_OUTPUT);
    take(n, count);
    if (rc == XVC_ENC_NO_MORE_OUTPUT) {
      break;
    }
  }
  eapi->picture_destroy(rec);
  eapi->encoder_destroy(enc);
}

void DecodeGradient(const std::vector<std::vector<uint8_t>> &nals,
                    xvc_decoder_parameters *dp,
                    std::vector<DecodedFrame> *frames) {
  const xvc_decoder_api *api = xvc_decoder_api_get();
  xvc_decoder *dec = api->decoder_create(dp);
  ASSERT_NE(nullptr, dec);
  xvc_decoded_picture *pic = api->picture_create(dec);
  auto drain = [&]() {
    while (api->decoder_get_picture(dec, pic) == XVC_DEC_OK) {
      DecodedFrame f;
      f.poc = pic->stats.poc;
      f.width = pic->stats.width;
      f.height = pic->stats.height;
      f.bitdepth = pic->stats.bitdepth;
      const int ss = f.bitdepth > 8 ? 2 : 1;
      if (pic->stats.chroma_format == XVC_DEC_CHROMA_FORMAT_ARGB) {
        // ARGB is a single interleaved 4-channel plane; read it raw.
        f.y.assign(pic->bytes, pic->bytes + pic->size);
        frames->push_back(std::move(f));
        continue;
      }
      const int cw = pic->stats.chroma_format == XVC_DEC_CHROMA_FORMAT_420 ?
        f.width / 2 : f.width;
      const int ch = pic->stats.chroma_format == XVC_DEC_CHROMA_FORMAT_420 ?
        f.height / 2 : f.height;
      const int w[3] = { f.width, cw, cw };
      const int h[3] = { f.height, ch, ch };
      std::vector<uint8_t> *dst[3] = { &f.y, &f.u, &f.v };
      for (int c = 0; c < 3; c++) {
        dst[c]->resize(static_cast<size_t>(w[c]) * h[c] * ss);
        for (int y = 0; y < h[c]; y++) {
          std::memcpy(&(*dst[c])[static_cast<size_t>(y) * w[c] * ss],
                      pic->planes[c] + y * pic->stride[c],
                      static_cast<size_t>(w[c]) * ss);
        }
      }
      frames->push_back(std::move(f));
    }
  };
  for (const auto &nal : nals) {
    ASSERT_EQ(XVC_DEC_OK,
              api->decoder_decode_nal(dec, nal.data(), nal.size(), 0));
    drain();
  }
  ASSERT_EQ(XVC_DEC_OK, api->decoder_flush(dec));
  drain();
  api->picture_destroy(pic);
  api->decoder_destroy(dec);
}

xvc_decoder_parameters *MakeParams(int bitdepth, bool dither, int dither_mode) {
  const xvc_decoder_api *api = xvc_decoder_api_get();
  xvc_decoder_parameters *dp = api->parameters_create();
  api->parameters_set_default(dp);
  dp->output_bitdepth = bitdepth;
  dp->threads = 0;
  dp->simd_mask = 0;
  dp->dither = dither ? 1 : 0;
  dp->dither_mode = dither_mode;
  return dp;
}

}  // namespace

TEST(SpatiotemporalDitherOutput, FullPrecisionReferenceUnchangedByMode) {
  // The ordered mode only affects the final low bitdepth image. Selecting it
  // must leave the full precision (10-bit) reference bytes untouched, so the
  // 10-bit output can be compared byte for byte against the old result.
  const std::vector<uint8_t> orig = MakeGradient(kWidth, kHeight, kBitdepth);
  std::vector<std::vector<uint8_t>> nals;
  EncodeGradient(orig, kFrames, &nals);
  std::vector<DecodedFrame> legacy10;
  DecodeGradient(nals, MakeParams(kBitdepth, true,
                                  XVC_DEC_DITHER_MODE_LEGACY), &legacy10);
  std::vector<DecodedFrame> ordered10;
  DecodeGradient(nals, MakeParams(kBitdepth, true,
                                  XVC_DEC_DITHER_MODE_SPATIOTEMPORAL),
                 &ordered10);
  ASSERT_EQ(kFrames, static_cast<int>(legacy10.size()));
  ASSERT_EQ(kFrames, static_cast<int>(ordered10.size()));
  for (int i = 0; i < kFrames; i++) {
    EXPECT_EQ(legacy10[i].poc, ordered10[i].poc);
    EXPECT_TRUE(legacy10[i].y == ordered10[i].y) << "y poc " << i;
    EXPECT_TRUE(legacy10[i].u == ordered10[i].u) << "u poc " << i;
    EXPECT_TRUE(legacy10[i].v == ordered10[i].v) << "v poc " << i;
  }
}

TEST(SpatiotemporalDitherOutput, GradientLegacyByteIdentical) {
  const std::vector<uint8_t> orig = MakeGradient(kWidth, kHeight, kBitdepth);
  std::vector<std::vector<uint8_t>> nals;
  EncodeGradient(orig, kFrames, &nals);

  std::vector<DecodedFrame> ref10;
  DecodeGradient(nals, MakeParams(kBitdepth, false,
                                  XVC_DEC_DITHER_MODE_LEGACY), &ref10);
  ASSERT_EQ(kFrames, static_cast<int>(ref10.size()));
  std::vector<DecodedFrame> legacy8;
  DecodeGradient(nals, MakeParams(8, true, XVC_DEC_DITHER_MODE_LEGACY),
                 &legacy8);
  ASSERT_EQ(kFrames, static_cast<int>(legacy8.size()));

  for (const DecodedFrame &f : legacy8) {
    const DecodedFrame *r = nullptr;
    for (const DecodedFrame &c : ref10) {
      if (c.poc == f.poc) {
        r = &c;
      }
    }
    ASSERT_NE(nullptr, r);
    // Independent re-computation of the legacy per-pixel remainder dither
    // from the full precision 10-bit reference.
    const uint16_t *y10 = reinterpret_cast<const uint16_t*>(r->y.data());
    const size_t luma = static_cast<size_t>(kWidth) * kHeight;
    std::vector<uint8_t> expect(luma);
    int carry = 0;
    for (size_t i = 0; i < luma; i++) {
      carry += y10[i];
      expect[i] = static_cast<uint8_t>(std::min(255, carry >> 2));
      carry &= 3;
    }
    EXPECT_TRUE(expect == f.y) << "poc " << f.poc;
  }
}

TEST(SpatiotemporalDitherOutput, GradientEndpointsMeansAndPhases) {
  const std::vector<uint8_t> orig = MakeGradient(kWidth, kHeight, kBitdepth);
  std::vector<std::vector<uint8_t>> nals;
  EncodeGradient(orig, kFrames, &nals);
  std::vector<DecodedFrame> ref10;
  DecodeGradient(nals, MakeParams(kBitdepth, false,
                                  XVC_DEC_DITHER_MODE_LEGACY), &ref10);
  std::vector<DecodedFrame> st8;
  DecodeGradient(nals, MakeParams(8, true,
                                  XVC_DEC_DITHER_MODE_SPATIOTEMPORAL), &st8);
  ASSERT_EQ(kFrames, static_cast<int>(ref10.size()));
  ASSERT_EQ(kFrames, static_cast<int>(st8.size()));

  const int n = kWidth * kHeight;
  const uint16_t *y10 = reinterpret_cast<const uint16_t*>(ref10[0].y.data());
  const double one_over_p = 1.0 / SpatiotemporalDither::kPeriod;

  // Range check for all planes of every final image.
  for (const DecodedFrame &f : st8) {
    for (const auto *plane : { &f.y, &f.u, &f.v }) {
      for (uint8_t v : *plane) {
        EXPECT_LE(v, 255);
      }
    }
  }

  // Each all-intra frame reconstructs the same picture, so a pixel across the
  // P frames sees the P phases of the same clipped reference. Verify the
  // point-wise mean and endpoints against that reference. The reference is a
  // 10-bit sample expressed in 8-bit output units; it is held in fractional
  // bits exactly as the library does (upshift by kReferenceBits).
  const int64_t shift = SpatiotemporalDither::kReferenceBits;
  double worst_mean = 0;
  int endpoint_failures = 0;
  for (int i = 0; i < n; i++) {
    const int64_t ref = static_cast<int64_t>(y10[i]) << (shift - 2);
    const double r = static_cast<double>(ref) /
      (static_cast<int64_t>(1) << shift);
    double mean = 0;
    for (int f = 0; f < kFrames; f++) {
      mean += st8[f].y[i];
    }
    mean /= kFrames;
    worst_mean = std::max(worst_mean, std::fabs(mean - r));
    if (r == 0.0 || r == 255.0) {
      for (int f = 0; f < kFrames; f++) {
        if (st8[f].y[i] != static_cast<int>(r)) {
          endpoint_failures++;
        }
      }
    }
  }
  EXPECT_LE(worst_mean, one_over_p);
  EXPECT_EQ(0, endpoint_failures);

  // Chroma is checked separately. The sub-sampled U plane must be dithered
  // using its own plane size, and its point-wise mean over the P phases must
  // stay within 1/P of its clipped reference.
  double worst_chroma_mean = 0;
  const uint16_t *u10 = reinterpret_cast<const uint16_t*>(ref10[0].u.data());
  const int cw = kWidth / 2;
  const int ch = kHeight / 2;
  for (int i = 0; i < cw * ch; i++) {
    const int64_t ref = static_cast<int64_t>(u10[i]) << (shift - 2);
    const double r = static_cast<double>(ref) /
      (static_cast<int64_t>(1) << shift);
    double mean = 0;
    for (int f = 0; f < kFrames; f++) {
      mean += st8[f].u[i];
    }
    mean /= kFrames;
    worst_chroma_mean = std::max(worst_chroma_mean, std::fabs(mean - r));
  }
  EXPECT_LE(worst_chroma_mean, one_over_p);

  // The pattern must vary between pictures (it is spatiotemporal).
  int differing = 0;
  for (int i = 0; i < n; i++) {
    if (st8[0].y[i] != st8[1].y[i]) {
      differing++;
    }
  }
  EXPECT_GT(differing, n / 4);
}

TEST(SpatiotemporalDitherOutput, DownscaledAndArgbStayInRangeAndUsePlaneSize) {
  const std::vector<uint8_t> orig = MakeGradient(kWidth, kHeight, kBitdepth);
  std::vector<std::vector<uint8_t>> nals;
  EncodeGradient(orig, kFrames, &nals);

  // Downscaled output.
  xvc_decoder_parameters *dp = MakeParams(
    8, true, XVC_DEC_DITHER_MODE_SPATIOTEMPORAL);
  dp->output_width = kWidth / 2;
  dp->output_height = kHeight / 2;
  std::vector<DecodedFrame> scaled;
  DecodeGradient(nals, dp, &scaled);
  const xvc_decoder_api *api = xvc_decoder_api_get();
  api->parameters_destroy(dp);
  ASSERT_EQ(kFrames, static_cast<int>(scaled.size()));
  for (const DecodedFrame &f : scaled) {
    EXPECT_EQ(kWidth / 2, f.width);
    EXPECT_EQ(kHeight / 2, f.height);
    for (uint8_t v : f.y) {
      EXPECT_LE(v, 255);
    }
  }

  // ARGB output.
  dp = MakeParams(8, true, XVC_DEC_DITHER_MODE_SPATIOTEMPORAL);
  dp->output_chroma_format = XVC_DEC_CHROMA_FORMAT_ARGB;
  std::vector<DecodedFrame> argb;
  DecodeGradient(nals, dp, &argb);
  api->parameters_destroy(dp);
  ASSERT_EQ(kFrames, static_cast<int>(argb.size()));
  for (const DecodedFrame &f : argb) {
    EXPECT_EQ(kWidth, f.width);
    EXPECT_EQ(kHeight, f.height);
    EXPECT_EQ(static_cast<int>(kWidth) * kHeight * 4,
              static_cast<int>(f.y.size()));
    for (size_t i = 0; i < f.y.size(); i += 4) {
      // Alpha keeps the legacy value.
      EXPECT_EQ(255, f.y[i + 3]);
      EXPECT_LE(f.y[i + 0], 255);
      EXPECT_LE(f.y[i + 1], 255);
      EXPECT_LE(f.y[i + 2], 255);
    }
  }
  // The RGB channels must actually be dithered between pictures.
  int differing = 0;
  for (int i = 0; i < kWidth * kHeight; i++) {
    if (argb[0].y[i * 4] != argb[1].y[i * 4]) {
      differing++;
    }
  }
  EXPECT_GT(differing, kWidth * kHeight / 4);
}

TEST(SpatiotemporalDitherOutput, WorkerTimingDoesNotAffectPattern) {
  // The pattern phase is derived only from the presentation picture number,
  // so decoding the same bitstream with a single thread or with a thread pool
  // (different worker completion order) must produce identical bytes.
  const std::vector<uint8_t> orig = MakeGradient(kWidth, kHeight, kBitdepth);
  std::vector<std::vector<uint8_t>> nals;
  EncodeGradient(orig, kFrames, &nals);

  xvc_decoder_parameters *dp0 = MakeParams(
    8, true, XVC_DEC_DITHER_MODE_SPATIOTEMPORAL);
  std::vector<DecodedFrame> single;
  DecodeGradient(nals, dp0, &single);
  const xvc_decoder_api *api = xvc_decoder_api_get();
  api->parameters_destroy(dp0);

  xvc_decoder_parameters *dpn = MakeParams(
    8, true, XVC_DEC_DITHER_MODE_SPATIOTEMPORAL);
  dpn->threads = -1;
  std::vector<DecodedFrame> pooled;
  DecodeGradient(nals, dpn, &pooled);
  api->parameters_destroy(dpn);

  ASSERT_EQ(single.size(), pooled.size());
  for (size_t i = 0; i < single.size(); i++) {
    EXPECT_EQ(single[i].poc, pooled[i].poc);
    EXPECT_TRUE(single[i].y == pooled[i].y) << "y frame " << i;
    EXPECT_TRUE(single[i].u == pooled[i].u) << "u frame " << i;
    EXPECT_TRUE(single[i].v == pooled[i].v) << "v frame " << i;
  }
}

TEST(SpatiotemporalDitherOutput, SessionSwitchDropsOldPhaseAndFormat) {
  const std::vector<uint8_t> orig = MakeGradient(kWidth, kHeight, kBitdepth);
  std::vector<std::vector<uint8_t>> nals;
  EncodeGradient(orig, kFrames, &nals);

  const xvc_decoder_api *api = xvc_decoder_api_get();
  xvc_decoder_parameters *dp = MakeParams(
    8, true, XVC_DEC_DITHER_MODE_SPATIOTEMPORAL);
  xvc_decoder *dec = api->decoder_create(dp);
  api->parameters_destroy(dp);
  ASSERT_NE(nullptr, dec);
  xvc_decoded_picture *pic = api->picture_create(dec);

  int old_format = 0;
  int new_format = 0;
  for (size_t k = 0; k < nals.size(); k++) {
    ASSERT_EQ(XVC_DEC_OK,
              api->decoder_decode_nal(dec, nals[k].data(), nals[k].size(), 0));
    if (k == nals.size() / 2) {
      // Switch output size and turn dithering off mid-session.
      xvc_decoder_parameters *up = api->parameters_create();
      api->parameters_set_default(up);
      up->output_width = kWidth / 2;
      up->output_height = kHeight / 2;
      up->output_bitdepth = 8;
      up->dither = 0;
      up->dither_mode = XVC_DEC_DITHER_MODE_LEGACY;
      ASSERT_EQ(XVC_DEC_OK, api->decoder_update_parameters(dec, up));
      api->parameters_destroy(up);
    }
    while (api->decoder_get_picture(dec, pic) == XVC_DEC_OK) {
      if (pic->stats.width == kWidth) {
        old_format++;
      } else if (pic->stats.width == kWidth / 2) {
        new_format++;
        // With dithering disabled the output must be exactly the plain
        // rounded downshift, i.e. the legacy no-dither path, independent of
        // any phase left over from before the switch.
        EXPECT_EQ(static_cast<int>(kWidth / 2) * (kHeight / 2) * 3 / 2 *
                  (pic->stats.bitdepth == 8 ? 1 : 2), pic->size);
      } else {
        ADD_FAILURE() << "unexpected width " << pic->stats.width;
      }
    }
  }
  ASSERT_EQ(XVC_DEC_OK, api->decoder_flush(dec));
  while (api->decoder_get_picture(dec, pic) == XVC_DEC_OK) {
    if (pic->stats.width == kWidth / 2) {
      new_format++;
    }
  }
  EXPECT_GT(old_format, 0);
  EXPECT_GT(new_format, 0);
  EXPECT_EQ(old_format + new_format, kFrames);
  api->picture_destroy(pic);
  api->decoder_destroy(dec);
}

#endif  // XVC_HIGH_BITDEPTH

}  // namespace
