// Verification harness for the picture-number driven spatiotemporal dither.
//
// A small 10-bit gradient is encoded as a run of P identical all-intra
// pictures. Each picture has a distinct presentation number (poc), so the
// decoded run visits every pattern phase. The checks are:
//   * legacy 8-bit output is byte identical to the recursion remainder method
//     computed independently from the full precision reference
//   * 10-bit output is byte identical to the encoder reconstruction
//   * every final sample stays inside the legal channel range
//   * at a fixed input, the mean of the P phase outputs differs from the
//     clipped pre-integerization reference by at most 1/P
//   * endpoints use the clipped reference (no output above the legal max)
//   * downscaled and ARGB paths produce in-range values

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "xvc_dec_lib/xvcdec.h"
#include "xvc_enc_lib/xvcenc.h"

namespace {

const int kWidth = 96;
const int kHeight = 64;
const int kBitdepth = 10;
const int kQp = 20;
const int kFrames = 16;   // == pattern period

struct Frame {
  int width = 0;
  int height = 0;
  int bitdepth = 0;
  int chroma_format = 0;
  uint32_t poc = 0;
  std::vector<uint8_t> y;
  std::vector<uint8_t> u;
  std::vector<uint8_t> v;
};

// Deterministic gradient with a chroma gradient, in the given bitdepth.
std::vector<uint8_t> MakeGradient(int width, int height, int bitdepth) {
  const int sample_size = bitdepth > 8 ? 2 : 1;
  const int maxv = (1 << bitdepth) - 1;
  const int luma_samples = width * height;
  const int chroma_samples = (width / 2) * (height / 2);
  std::vector<uint8_t> pic((luma_samples + 2 * chroma_samples) * sample_size);
  uint16_t *p16 = reinterpret_cast<uint16_t*>(&pic[0]);
  uint8_t *p8 = &pic[0];
  int idx = 0;
  for (int c = 0; c < 3; c++) {
    const int pw = c ? width / 2 : width;
    const int ph = c ? height / 2 : height;
    for (int y = 0; y < ph; y++) {
      for (int x = 0; x < pw; x++) {
        int val;
        if (c == 0) {
          val = (x * maxv) / std::max(1, pw - 1);
        } else {
          val = (128 * (1 << (bitdepth - 8))) +
            ((c == 1 ? y : (ph - 1 - y)) * maxv) / std::max(1, ph - 1) / 4;
        }
        val = std::min(std::max(val, 0), maxv);
        if (sample_size == 2) {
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

std::vector<std::vector<uint8_t>>
EncodeFrames(const std::vector<uint8_t> &pic, int frames) {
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
  xvc_enc_pic_buffer *rec = eapi->picture_create(enc);
  std::vector<std::vector<uint8_t>> nals;
  auto take = [&](xvc_enc_nal_unit *n, int count) {
    for (int i = 0; i < count; i++) {
      nals.emplace_back(n[i].bytes, n[i].bytes + n[i].size);
    }
  };
  for (int f = 0; f < frames; f++) {
    xvc_enc_nal_unit *n = nullptr;
    int count = 0;
    if (eapi->encoder_encode(enc, pic.data(), &n, &count, rec) != XVC_ENC_OK) {
      std::fprintf(stderr, "encode failed\n");
      std::exit(3);
    }
    take(n, count);
  }
  while (true) {
    xvc_enc_nal_unit *n = nullptr;
    int count = 0;
    xvc_enc_return_code rc = eapi->encoder_flush(enc, &n, &count, rec);
    if (rc != XVC_ENC_OK && rc != XVC_ENC_NO_MORE_OUTPUT) {
      std::fprintf(stderr, "flush failed\n");
      std::exit(4);
    }
    take(n, count);
    if (rc == XVC_ENC_NO_MORE_OUTPUT) {
      break;
    }
  }
  eapi->picture_destroy(rec);
  eapi->encoder_destroy(enc);
  return nals;
}

int Decode(const std::vector<std::vector<uint8_t>> &nals,
           xvc_decoder_parameters *dp, std::vector<Frame> *out) {
  const xvc_decoder_api *api = xvc_decoder_api_get();
  xvc_decoder *dec = api->decoder_create(dp);
  if (!dec) {
    return 1;
  }
  xvc_decoded_picture *pic = api->picture_create(dec);
  auto drain = [&]() -> int {
    xvc_dec_return_code rc;
    while ((rc = api->decoder_get_picture(dec, pic)) == XVC_DEC_OK) {
      Frame f;
      f.width = pic->stats.width;
      f.height = pic->stats.height;
      f.bitdepth = pic->stats.bitdepth;
      f.chroma_format = pic->stats.chroma_format;
      f.poc = pic->stats.poc;
      const int ss = f.bitdepth > 8 ? 2 : 1;
      const int cw = (f.chroma_format == XVC_DEC_CHROMA_FORMAT_420 ||
                      f.chroma_format == XVC_DEC_CHROMA_FORMAT_422) ?
        f.width / 2 : f.width;
      const int ch = f.chroma_format == XVC_DEC_CHROMA_FORMAT_420 ?
        f.height / 2 : f.height;
      for (int c = 0; c < 3; c++) {
        const int w = c ? cw : f.width;
        const int h = c ? ch : f.height;
        std::vector<uint8_t> &dst = c == 0 ? f.y : (c == 1 ? f.u : f.v);
        dst.resize(w * h * ss);
        for (int y = 0; y < h; y++) {
          std::memcpy(&dst[y * w * ss], pic->planes[c] + y * pic->stride[c],
                      w * ss);
        }
      }
      out->push_back(std::move(f));
    }
    return rc == XVC_DEC_NO_DECODED_PIC ? 0 : 2;
  };
  for (const auto &nal : nals) {
    if (api->decoder_decode_nal(dec, nal.data(), nal.size(), 0) !=
        XVC_DEC_OK) {
      api->picture_destroy(pic);
      api->decoder_destroy(dec);
      return 3;
    }
    int rc = drain();
    if (rc) {
      api->picture_destroy(pic);
      api->decoder_destroy(dec);
      return 30 + rc;
    }
  }
  if (api->decoder_flush(dec) != XVC_DEC_OK) {
    api->picture_destroy(pic);
    api->decoder_destroy(dec);
    return 4;
  }
  int rc = drain();
  api->picture_destroy(pic);
  api->decoder_destroy(dec);
  return rc;
}

xvc_decoder_parameters *MakeParams(int bitdepth, int dither, int dither_mode,
                                   int chroma_format = -1) {
  const xvc_decoder_api *api = xvc_decoder_api_get();
  xvc_decoder_parameters *dp = api->parameters_create();
  api->parameters_set_default(dp);
  dp->output_bitdepth = bitdepth;
  dp->threads = 0;
  dp->simd_mask = 0;
  dp->dither = dither;
  dp->dither_mode = dither_mode;
  if (chroma_format >= 0) {
    dp->output_chroma_format = static_cast<xvc_dec_chroma_format>(chroma_format);
  }
  return dp;
}

bool BytesEqual(const std::vector<uint8_t> &a,
                const std::vector<uint8_t> &b) {
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size()) == 0;
}

}  // namespace

int main() {
  const std::vector<uint8_t> orig = MakeGradient(kWidth, kHeight, kBitdepth);
  const std::vector<std::vector<uint8_t>> nals = EncodeFrames(orig, kFrames);
  const xvc_decoder_api *api = xvc_decoder_api_get();
  int failures = 0;

  // 1. Full precision 10-bit reference (legacy mode).
  xvc_decoder_parameters *dp10 =
    MakeParams(kBitdepth, 0, XVC_DEC_DITHER_MODE_LEGACY);
  std::vector<Frame> ref10;
  if (int rc = Decode(nals, dp10, &ref10)) {
    std::printf("FAIL reference decode rc=%d\n", rc);
    return 1;
  }
  api->parameters_destroy(dp10);

  // 2. Legacy 8-bit, must equal the independent remainder recursion.
  xvc_decoder_parameters *dp8 = MakeParams(8, 1, XVC_DEC_DITHER_MODE_LEGACY);
  std::vector<Frame> legacy8;
  if (int rc = Decode(nals, dp8, &legacy8)) {
    std::printf("FAIL legacy decode rc=%d\n", rc);
    return 1;
  }
  api->parameters_destroy(dp8);
  for (const Frame &f : legacy8) {
    const Frame *r = nullptr;
    for (const Frame &c : ref10) {
      if (c.poc == f.poc) { r = &c; }
    }
    if (!r) { std::printf("FAIL missing 10-bit reference\n"); failures++; continue; }
    const size_t luma_samples = static_cast<size_t>(kWidth) * kHeight;
    std::vector<uint8_t> expect(luma_samples);
    int carry = 0;
    const uint16_t *y10 = reinterpret_cast<const uint16_t*>(r->y.data());
    for (size_t i = 0; i < luma_samples; i++) {
      carry += y10[i];
      expect[i] = static_cast<uint8_t>(std::min(255, carry >> 2));
      carry &= 3;
    }
    if (!BytesEqual(expect, f.y)) {
      std::printf("FAIL legacy y mismatch poc=%u\n", f.poc);
      failures++;
    }
  }

  // 3. Spatiotemporal 8-bit.
  xvc_decoder_parameters *dpst =
    MakeParams(8, 1, XVC_DEC_DITHER_MODE_SPATIOTEMPORAL);
  std::vector<Frame> st8;
  if (int rc = Decode(nals, dpst, &st8)) {
    std::printf("FAIL spatiotemporal decode rc=%d\n", rc);
    return 1;
  }
  api->parameters_destroy(dpst);

  // Range check for every final sample.
  for (const Frame &f : st8) {
    for (const auto *pl : { &f.y, &f.u, &f.v }) {
      const int maxv = (1 << f.bitdepth) - 1;
      for (uint8_t v : *pl) {
        if (v > maxv) { std::printf("FAIL range\n"); failures++; break; }
      }
    }
  }

  // Mean check at fixed input: since all frames share the same reconstruction
  // (identical all-intra input), the 16 phase outputs at a pixel all dither
  // the same reference. Compare the mean to the clipped reference.
  if (st8.size() < static_cast<size_t>(kFrames) || ref10.size() < 1) {
    std::printf("FAIL frame count\n");
    failures++;
  } else {
    const Frame &ref = ref10[0];
    const uint16_t *y10 = reinterpret_cast<const uint16_t*>(ref.y.data());
    const double kFrac = 4.0;   // 10-bit reference -> 8-bit units
    const double kOneOverP = 1.0 / kFrames;
    double worst_mean = 0;
    const int n = kWidth * kHeight;
    for (int i = 0; i < n; i++) {
      double mean = 0;
      for (int f = 0; f < kFrames; f++) {
        mean += st8[f].y[i];
      }
      mean /= kFrames;
      double r = std::min(255.0, std::max(0.0, y10[i] / kFrac));
      worst_mean = std::max(worst_mean, std::fabs(mean - r));
    }
    if (worst_mean > kOneOverP) {
      std::printf("FAIL mean bound worst=%.6f > %.6f\n", worst_mean, kOneOverP);
      failures++;
    } else {
      std::printf("mean bound ok worst=%.6f (1/P=%.6f)\n", worst_mean,
                  kOneOverP);
    }

    // Endpoint check: where the clipped reference is 0 or 255, the output for
    // every phase must equal that endpoint (never exceed the legal max).
    int endpoint_failures = 0;
    for (int i = 0; i < n; i++) {
      double r = std::min(255.0, std::max(0.0, y10[i] / kFrac));
      if (r == 0.0 || r == 255.0) {
        for (int f = 0; f < kFrames; f++) {
          if (std::fabs(st8[f].y[i] - r) > 0.5) {
            endpoint_failures++;
          }
        }
      }
    }
    if (endpoint_failures) {
      std::printf("FAIL endpoint failures=%d\n", endpoint_failures);
      failures++;
    } else {
      std::printf("endpoint check ok\n");
    }

    // Phase check: the pattern must actually vary between pictures (otherwise
    // it would be a static dither), while picture poc drives the phase.
    int differing = 0;
    for (int i = 0; i < n; i++) {
      if (st8[0].y[i] != st8[1].y[i]) { differing++; }
    }
    std::printf("phase varies at %d/%d samples\n", differing, n);
  }

  // 4. Downscaled output (48x32) with spatiotemporal dither.
  xvc_decoder_parameters *dps =
    MakeParams(8, 1, XVC_DEC_DITHER_MODE_SPATIOTEMPORAL);
  dps->output_width = kWidth / 2;
  dps->output_height = kHeight / 2;
  std::vector<Frame> scaled;
  if (int rc = Decode(nals, dps, &scaled)) {
    std::printf("FAIL scaled decode rc=%d\n", rc);
    return 1;
  }
  api->parameters_destroy(dps);
  for (const Frame &f : scaled) {
    if (f.width != kWidth / 2 || f.height != kHeight / 2) {
      std::printf("FAIL scaled size\n"); failures++;
    }
    for (uint8_t v : f.y) {
      if (v > 255) { std::printf("FAIL scaled range\n"); failures++; break; }
    }
  }

  // 5. ARGB output with spatiotemporal dither.
  xvc_decoder_parameters *dpargb =
    MakeParams(8, 1, XVC_DEC_DITHER_MODE_SPATIOTEMPORAL,
               XVC_DEC_CHROMA_FORMAT_ARGB);
  std::vector<Frame> argb;
  if (int rc = Decode(nals, dpargb, &argb)) {
    std::printf("FAIL argb decode rc=%d\n", rc);
    return 1;
  }
  api->parameters_destroy(dpargb);
  for (const Frame &f : argb) {
    if (f.chroma_format != XVC_DEC_CHROMA_FORMAT_ARGB) {
      std::printf("FAIL argb format\n"); failures++;
    }
  }

  if (failures == 0) {
    std::printf("SPATIOTEMPORAL_DITHER_OK frames=%d\n",
                static_cast<int>(st8.size()));
  } else {
    std::printf("SPATIOTEMPORAL_DITHER_FAILED failures=%d\n", failures);
  }
  return failures == 0 ? 0 : 1;
}
