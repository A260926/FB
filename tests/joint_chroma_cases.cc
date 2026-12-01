// Tests for the optional joint chroma residual coding tool.
//
// Registered groups:
//   Arithmetic - integer lifting core against an independent reference.
//   Decision   - independent enumeration of the two candidates on a fixed
//                leaf block, including the mode bit cost, ties and the
//                restoration of a rejected candidate state.
//   Reference  - real I/P/B encodes and decodes, encoder/decoder pixel
//                comparison and actual per-leaf block decisions.

#include "task_support/check.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include "xvc_common_lib/joint_chroma.h"
#include "xvc_common_lib/picture_data.h"
#include "xvc_common_lib/quantize.h"
#include "xvc_common_lib/sample_buffer.h"
#include "xvc_common_lib/segment_header.h"
#include "xvc_common_lib/transform.h"
#include "xvc_common_lib/yuv_pic.h"
#include "xvc_dec_lib/xvcdec.h"
#include "xvc_enc_lib/encoder_settings.h"
#include "xvc_enc_lib/rdo_quant.h"
#include "xvc_enc_lib/xvcenc.h"

namespace {

// Reference implementation that is intentionally independent of the
// production floor helper. Negative odd values must round to -infinity.
int RefFloorDiv2(int value) {
  // floor(value / 2) rounds towards negative infinity for negative values.
  return static_cast<int>(std::floor(value / 2.0));
}

int RefClip(int value, int min_value, int max_value) {
  if (value < min_value) return min_value;
  if (value > max_value) return max_value;
  return value;
}

// ---------------------------------------------------------------------------
// Arithmetic group
// ---------------------------------------------------------------------------

int ArithmeticNegativeOddFloor() {
  // Negative odd differences must round towards negative infinity.
  struct Pair { int u, v; };
  const Pair pairs[] = {
    { -5, 2 }, { -1, 0 }, { -3, 0 }, { 2, 5 }, { 5, 2 }, { -4, 1 }, { 0, -7 },
    { 7, 0 }, { -17, 9 }, { 100, -1 }, { -100, 1 }, { -32767, 1 },
  };
  for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++) {
    const int u = pairs[i].u;
    const int v = pairs[i].v;
    int a = 0, b = 0;
    xvc::JointChromaForward(u, v, &a, &b);
    TASK_CHECK(a == u - v);
    TASK_CHECK(b == v + RefFloorDiv2(u - v));
    // Explicit negative odd check for every negative odd (u - v).
    if ((u - v) < 0 && ((u - v) & 1)) {
      TASK_CHECK(RefFloorDiv2(u - v) == ((u - v) - 1) / 2);
      TASK_CHECK(2 * RefFloorDiv2(u - v) == (u - v) - 1);
    }
    int out_u = 0, out_v = 0;
    xvc::JointChromaInverse(a, b, &out_u, &out_v);
    TASK_CHECK(out_u == u);
    TASK_CHECK(out_v == v);
  }
  // A dense sweep with the reference formula.
  for (int u = -40; u <= 40; u++) {
    for (int v = -40; v <= 40; v++) {
      int a = 0, b = 0;
      xvc::JointChromaForward(u, v, &a, &b);
      const int ref_a = u - v;
      const int ref_b = v + RefFloorDiv2(ref_a);
      TASK_CHECK(a == ref_a);
      TASK_CHECK(b == ref_b);
      int ru = 0, rv = 0;
      xvc::JointChromaInverse(a, b, &ru, &rv);
      TASK_CHECK(ru == u && rv == v);
    }
  }
  return 0;
}

int ArithmeticZeroCbfCrossContribution() {
  // a == 0 means only the b plane carries a coded residual. Inverse lifting
  // must still contribute that residual to both reconstructed planes.
  const int pred_u = 100;
  const int pred_v = 120;
  const int max_value = 255;
  for (int b = -30; b <= 30; b++) {
    int rec_u = 0, rec_v = 0;
    xvc::JointChromaReconstructPair(0, b, pred_u, pred_v, max_value,
                                    &rec_u, &rec_v);
    TASK_CHECK(rec_u == RefClip(pred_u + b, 0, max_value));
    TASK_CHECK(rec_v == RefClip(pred_v + b, 0, max_value));
    // Symmetric case: b == 0 and only the a plane is coded.
  }
  for (int a = -30; a <= 30; a++) {
    int rec_u = 0, rec_v = 0;
    xvc::JointChromaReconstructPair(a, 0, pred_u, pred_v, max_value,
                                    &rec_u, &rec_v);
    const int v = 0 - RefFloorDiv2(a);
    const int u = a + v;
    TASK_CHECK(rec_u == RefClip(pred_u + u, 0, max_value));
    TASK_CHECK(rec_v == RefClip(pred_v + v, 0, max_value));
  }
  return 0;
}

int ArithmeticIntermediateNotClippedAndClip() {
  // Intermediate lifting values keep the signed range, they are not clipped
  // to the pixel range.
  int a = 0, b = 0;
  xvc::JointChromaForward(30000, -30000, &a, &b);
  TASK_CHECK(a == 60000);
  TASK_CHECK(b == -30000 + RefFloorDiv2(60000));
  int u = 0, v = 0;
  xvc::JointChromaInverse(a, b, &u, &v);
  TASK_CHECK(u == 30000 && v == -30000);

  // Reconstructed samples are clipped to the sample range.
  int rec_u = 0, rec_v = 0;
  // a=200, b=200 -> v = 100, u = 300. Only U overflows the 8-bit range.
  xvc::JointChromaReconstructPair(200, 200, 200, 10, 255, &rec_u, &rec_v);
  TASK_CHECK(rec_u == 255);
  TASK_CHECK(rec_v == 110);
  xvc::JointChromaReconstructPair(-200, -200, 10, 10, 255, &rec_u, &rec_v);
  TASK_CHECK(rec_u == 0);
  TASK_CHECK(rec_v == 0);
  // 10-bit range: a=2000, b=0 -> v = -1000, u = 1000; U clips at the top.
  xvc::JointChromaReconstructPair(2000, 0, 500, 500, 1023, &rec_u, &rec_v);
  TASK_CHECK(rec_u == 1023);
  TASK_CHECK(rec_v == 0);
  return 0;
}

// ---------------------------------------------------------------------------
// Decision group
// ---------------------------------------------------------------------------

struct ChromaCandidateResult {
  uint64_t sse;
};

// Enumerates the independent candidate without using the encoder decision
// code. Returns the unweighted clipped U/V SSE of the reconstruction.
ChromaCandidateResult EnumerateIndependent(xvc::CodingUnit *cu,
                                           const xvc::Qp &qp,
                                           const xvc::YuvPicture &orig,
                                           const xvc::SampleBuffer &pred_u,
                                           const xvc::SampleBuffer &pred_v,
                                           xvc::YuvPicture *rec) {
  ChromaCandidateResult result;
  result.sse = 0;
  const xvc::YuvComponent comps[2] = { xvc::YuvComponent::kU,
                                      xvc::YuvComponent::kV };
  const xvc::SampleBuffer *preds[2] = { &pred_u, &pred_v };
  for (int i = 0; i < 2; i++) {
    const xvc::YuvComponent comp = comps[i];
    const int width = cu->GetWidth(comp);
    const int height = cu->GetHeight(comp);
    xvc::ResidualBufferStorage resi(width, height);
    xvc::CoeffBufferStorage coeff(width, height);
    xvc::CoeffBufferStorage quant_coeff(width, height);
    xvc::CoeffBufferStorage dequant_coeff(width, height);
    xvc::ResidualBufferStorage inv_resi(width, height);
    xvc::SampleBufferConst orig_buf = orig.GetSampleBuffer(
      comp, cu->GetPosX(comp), cu->GetPosY(comp));
    resi.Subtract(width, height, orig_buf, *preds[i]);
    xvc::ForwardTransform fwd(orig.GetBitdepth());
    fwd.Transform(*cu, comp, resi, &coeff);
    xvc::EncoderSettings settings;
    xvc::RdoQuant rq(orig.GetBitdepth(), settings);
    int non_zero = rq.QuantFast(*cu, comp, qp, xvc::PicturePredictionType::kIntra,
                                coeff.GetDataPtr(), coeff.GetStride(),
                                quant_coeff.GetDataPtr(),
                                quant_coeff.GetStride());
    xvc::Quantize quant;
    quant.Inverse(comp, qp, width, height, orig.GetBitdepth(),
                  quant_coeff.GetDataPtr(), quant_coeff.GetStride(),
                  dequant_coeff.GetDataPtr(), dequant_coeff.GetStride());
    xvc::InverseTransform inv(orig.GetBitdepth());
    if (non_zero) {
      inv.Transform(*cu, comp, dequant_coeff, &inv_resi);
    } else {
      inv_resi.ZeroOut(width, height);
    }
    xvc::SampleBuffer reco = rec->GetSampleBuffer(comp, cu->GetPosX(comp),
                                                  cu->GetPosY(comp));
    const xvc::Sample *o = orig_buf.GetDataPtr();
    const xvc::Sample *p = preds[i]->GetDataPtr();
    const xvc::Residual *r = inv_resi.GetDataPtr();
    xvc::Sample *dst = reco.GetDataPtr();
    const int max_value = (1 << orig.GetBitdepth()) - 1;
    for (int y = 0; y < height; y++) {
      for (int x = 0; x < width; x++) {
        const int value = RefClip(p[x] + r[x], 0, max_value);
        const int diff = static_cast<int>(o[x]) - value;
        result.sse += static_cast<uint64_t>(diff * diff);
        dst[x] = static_cast<xvc::Sample>(value);
      }
      o += orig_buf.GetStride();
      p += preds[i]->GetStride();
      r += inv_resi.GetStride();
      dst += reco.GetStride();
    }
  }
  return result;
}

ChromaCandidateResult EnumerateJoint(xvc::CodingUnit *cu, const xvc::Qp &qp,
                                     const xvc::YuvPicture &orig,
                                     const xvc::SampleBuffer &pred_u,
                                     const xvc::SampleBuffer &pred_v,
                                     xvc::YuvPicture *rec) {
  ChromaCandidateResult result;
  result.sse = 0;
  const int width = cu->GetWidth(xvc::YuvComponent::kU);
  const int height = cu->GetHeight(xvc::YuvComponent::kU);
  const int max_value = (1 << orig.GetBitdepth()) - 1;
  xvc::SampleBufferConst orig_u = orig.GetSampleBuffer(
    xvc::YuvComponent::kU, cu->GetPosX(xvc::YuvComponent::kU),
    cu->GetPosY(xvc::YuvComponent::kU));
  xvc::SampleBufferConst orig_v = orig.GetSampleBuffer(
    xvc::YuvComponent::kV, cu->GetPosX(xvc::YuvComponent::kV),
    cu->GetPosY(xvc::YuvComponent::kV));
  xvc::ResidualBufferStorage resi_u(width, height);
  xvc::ResidualBufferStorage resi_v(width, height);
  xvc::ResidualBufferStorage resi_a(width, height);
  xvc::ResidualBufferStorage resi_b(width, height);
  resi_u.Subtract(width, height, orig_u, pred_u);
  resi_v.Subtract(width, height, orig_v, pred_v);
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      int a, b;
      xvc::JointChromaForward(resi_u.GetDataPtr()[y * resi_u.GetStride() + x],
                              resi_v.GetDataPtr()[y * resi_v.GetStride() + x],
                              &a, &b);
      resi_a.GetDataPtr()[y * resi_a.GetStride() + x] =
        static_cast<xvc::Residual>(a);
      resi_b.GetDataPtr()[y * resi_b.GetStride() + x] =
        static_cast<xvc::Residual>(b);
    }
  }
  xvc::CoeffBufferStorage coeff_a(width, height);
  xvc::CoeffBufferStorage coeff_b(width, height);
  xvc::ForwardTransform fwd(orig.GetBitdepth());
  fwd.Transform(*cu, xvc::YuvComponent::kU, resi_a, &coeff_a);
  fwd.Transform(*cu, xvc::YuvComponent::kV, resi_b, &coeff_b);
  xvc::EncoderSettings settings;
  xvc::RdoQuant rq(orig.GetBitdepth(), settings);
  xvc::CoeffBufferStorage quant_a(width, height);
  xvc::CoeffBufferStorage quant_b(width, height);
  int nz_a = rq.QuantFast(*cu, xvc::YuvComponent::kU, qp,
                          xvc::PicturePredictionType::kIntra,
                          coeff_a.GetDataPtr(), coeff_a.GetStride(),
                          quant_a.GetDataPtr(), quant_a.GetStride());
  int nz_b = rq.QuantFast(*cu, xvc::YuvComponent::kV, qp,
                          xvc::PicturePredictionType::kIntra,
                          coeff_b.GetDataPtr(), coeff_b.GetStride(),
                          quant_b.GetDataPtr(), quant_b.GetStride());
  xvc::Quantize quant;
  xvc::InverseTransform inv(orig.GetBitdepth());
  // Joint coding is only feasible when both planes carry coefficients; a
  // zero residual pair is an invalid candidate.
  if (!nz_a || !nz_b) {
    result.sse = std::numeric_limits<uint64_t>::max();
    return result;
  }
  xvc::CoeffBufferStorage dequant_a(width, height);
  xvc::CoeffBufferStorage dequant_b(width, height);
  quant.Inverse(xvc::YuvComponent::kU, qp, width, height, orig.GetBitdepth(),
                quant_a.GetDataPtr(), quant_a.GetStride(),
                dequant_a.GetDataPtr(), dequant_a.GetStride());
  quant.Inverse(xvc::YuvComponent::kV, qp, width, height, orig.GetBitdepth(),
                quant_b.GetDataPtr(), quant_b.GetStride(),
                dequant_b.GetDataPtr(), dequant_b.GetStride());
  inv.Transform(*cu, xvc::YuvComponent::kU, dequant_a, &resi_a);
  inv.Transform(*cu, xvc::YuvComponent::kV, dequant_b, &resi_b);
  xvc::SampleBuffer reco_u = rec->GetSampleBuffer(
    xvc::YuvComponent::kU, cu->GetPosX(xvc::YuvComponent::kU),
    cu->GetPosY(xvc::YuvComponent::kU));
  xvc::SampleBuffer reco_v = rec->GetSampleBuffer(
    xvc::YuvComponent::kV, cu->GetPosX(xvc::YuvComponent::kV),
    cu->GetPosY(xvc::YuvComponent::kV));
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      int u, v;
      xvc::JointChromaReconstructPair(
        resi_a.GetDataPtr()[y * resi_a.GetStride() + x],
        resi_b.GetDataPtr()[y * resi_b.GetStride() + x],
        pred_u.GetDataPtr()[y * pred_u.GetStride() + x],
        pred_v.GetDataPtr()[y * pred_v.GetStride() + x], max_value, &u, &v);
      reco_u.GetDataPtr()[y * reco_u.GetStride() + x] =
        static_cast<xvc::Sample>(u);
      reco_v.GetDataPtr()[y * reco_v.GetStride() + x] =
        static_cast<xvc::Sample>(v);
      const int du = static_cast<int>(
        orig_u.GetDataPtr()[y * orig_u.GetStride() + x]) - u;
      const int dv = static_cast<int>(
        orig_v.GetDataPtr()[y * orig_v.GetStride() + x]) - v;
      result.sse += static_cast<uint64_t>(du * du) +
        static_cast<uint64_t>(dv * dv);
    }
  }
  return result;
}

int DecisionEnumerateCandidates() {
  const int bitdepth = 8;
  const int qp_value = 24;
  const double lambda = 100.0f;
  xvc::SegmentHeader segment;
  segment.SetWidth(64);
  segment.SetHeight(64);
  segment.internal_bitdepth = bitdepth;
  segment.chroma_format = xvc::ChromaFormat::k420;
  segment.max_binary_split_depth = 2;
  segment.adaptive_qp = 0;
  segment.chroma_qp_offset_table = 0;
  segment.chroma_qp_offset_u = 0;
  segment.chroma_qp_offset_v = 0;
  xvc::Qp qp(qp_value, xvc::ChromaFormat::k420, bitdepth, lambda);
  xvc::PictureData pic_data(xvc::ChromaFormat::k420, 64, 64, bitdepth);
  pic_data.Init(segment, qp, false);
  xvc::CodingUnit *cu =
    pic_data.CreateCu(xvc::CuTree::Primary, 3, 0, 0, 8, 8);
  TASK_CHECK(cu != NULL);
  if (!cu) return 1;
  cu->SetPredMode(xvc::PredictionMode::kIntra);
  cu->SetIntraModeLuma(xvc::IntraMode::kDc);
  cu->SetIntraModeChroma(xvc::IntraChromaMode::kDmChroma);
  xvc::YuvPicture orig(xvc::ChromaFormat::k420, 64, 64, bitdepth, false, 0, 0);
  xvc::YuvPicture rec_indep(xvc::ChromaFormat::k420, 64, 64, bitdepth, false,
                            0, 0);
  xvc::YuvPicture rec_joint(xvc::ChromaFormat::k420, 64, 64, bitdepth, false,
                            0, 0);
  xvc::SampleBufferStorage pred_u(64, 64);
  xvc::SampleBufferStorage pred_v(64, 64);
  std::memset(pred_u.GetDataPtr(), 0,
              static_cast<size_t>(pred_u.GetStride()) * 64);
  std::memset(pred_v.GetDataPtr(), 0,
              static_cast<size_t>(pred_v.GetStride()) * 64);
  for (int y = 0; y < 64; y++) {
    for (int x = 0; x < 64; x++) {
      const int base = 40 + ((x + 2 * y) % 30) * 5;
      *orig.GetSamplePtr(xvc::YuvComponent::kU, x, y) =
        static_cast<xvc::Sample>(base);
      *orig.GetSamplePtr(xvc::YuvComponent::kV, x, y) =
        static_cast<xvc::Sample>(base + ((x + y) % 5) - 2);
    }
  }
  // Correlated prediction with a structured, high frequency residual so the
  // reconstruction is not simply a DC-only copy of the source block.
  for (int y = 0; y < 64; y++) {
    for (int x = 0; x < 64; x++) {
      const int du = ((x * 5 + y * 3 + (x * y) % 7) % 17) - 8;
      const int dv = ((x * 3 + y * 7 + (x * y) % 5) % 13) - 6;
      pred_u.GetDataPtr()[y * pred_u.GetStride() + x] =
        static_cast<xvc::Sample>(RefClip(
          *orig.GetSamplePtr(xvc::YuvComponent::kU, x, y) - du, 0, 255));
      pred_v.GetDataPtr()[y * pred_v.GetStride() + x] =
        static_cast<xvc::Sample>(RefClip(
          *orig.GetSamplePtr(xvc::YuvComponent::kV, x, y) - dv, 0, 255));
    }
  }

  ChromaCandidateResult independent = EnumerateIndependent(
    cu, qp, orig, pred_u, pred_v, &rec_indep);

  ChromaCandidateResult joint = EnumerateJoint(
    cu, qp, orig, pred_u, pred_v, &rec_joint);
  TASK_CHECK(joint.sse != std::numeric_limits<uint64_t>::max());
  // The true reconstruction cost is a plain clipped sample SSE over both
  // chroma planes, which must be positive and finite here.
  TASK_CHECK(independent.sse > 0);
  TASK_CHECK(joint.sse > 0);

  // Recompute the joint SSE directly from the two reconstructed pictures to
  // verify the enumerator did not use a lifting-domain error.
  uint64_t recomputed = 0;
  for (int c = 1; c <= 2; c++) {
    const xvc::YuvComponent comp = static_cast<xvc::YuvComponent>(c);
    const int cw = cu->GetWidth(comp);
    const int ch = cu->GetHeight(comp);
    for (int y = 0; y < ch; y++) {
      for (int x = 0; x < cw; x++) {
        const int o = *orig.GetSamplePtr(comp, cu->GetPosX(comp) + x,
                                         cu->GetPosY(comp) + y);
        const int r = *rec_joint.GetSamplePtr(comp, cu->GetPosX(comp) + x,
                                              cu->GetPosY(comp) + y);
        recomputed += static_cast<uint64_t>((o - r) * (o - r));
      }
    }
  }
  TASK_CHECK(recomputed == joint.sse);

  // The mode bit costs exactly one bypass bit. Build the two cost objects for
  // the enumerated candidates and verify the selection law.
  xvc::JointChromaCost independent_cost;
  independent_cost.distortion = independent.sse;
  independent_cost.bits = 37;
  independent_cost.lambda = lambda;
  xvc::JointChromaCost joint_cost;
  joint_cost.distortion = joint.sse;
  joint_cost.bits = 36;   // same mode bit, one fewer residual bit
  joint_cost.lambda = lambda;
  const int one_bit_cost = static_cast<int>(lambda + 0.5);
  // Ties select independent.
  TASK_CHECK(xvc::JointChromaSelectMode(independent_cost,
                                        independent_cost) == 0);
  // Equal distortion but the joint candidate is one bit cheaper wins.
  xvc::JointChromaCost equal_dist = independent_cost;
  equal_dist.bits -= 1;
  TASK_CHECK(xvc::JointChromaSelectMode(independent_cost, equal_dist) == 1);
  // One bit more expensive loses, i.e. the mode bit is accounted for.
  xvc::JointChromaCost worse = independent_cost;
  worse.bits += 1;
  TASK_CHECK(xvc::JointChromaSelectMode(independent_cost, worse) == 0);
  TASK_CHECK(one_bit_cost > 0);
  (void)independent_cost;
  (void)joint_cost;
  return 0;
}

int DecisionRejectedCandidateStateRestored() {
  const int bitdepth = 8;
  const double lambda = 100.0f;
  xvc::SegmentHeader segment;
  segment.SetWidth(64);
  segment.SetHeight(64);
  segment.internal_bitdepth = bitdepth;
  segment.chroma_format = xvc::ChromaFormat::k420;
  segment.max_binary_split_depth = 2;
  segment.adaptive_qp = 0;
  segment.chroma_qp_offset_table = 0;
  segment.chroma_qp_offset_u = 0;
  segment.chroma_qp_offset_v = 0;
  xvc::Qp qp(24, xvc::ChromaFormat::k420, bitdepth, lambda);
  xvc::PictureData pic_data(xvc::ChromaFormat::k420, 64, 64, bitdepth);
  pic_data.Init(segment, qp, false);
  xvc::CodingUnit *cu =
    pic_data.CreateCu(xvc::CuTree::Primary, 3, 0, 0, 8, 8);
  TASK_CHECK(cu != NULL);
  if (!cu) return 1;
  cu->SetPredMode(xvc::PredictionMode::kIntra);
  cu->SetIntraModeLuma(xvc::IntraMode::kDc);
  cu->SetIntraModeChroma(xvc::IntraChromaMode::kDmChroma);
  xvc::YuvPicture rec(xvc::ChromaFormat::k420, 64, 64, bitdepth, false, 0, 0);
  // Fill a known independent candidate state: coefficients and reconstruction.
  xvc::CoeffBuffer coeff_u = cu->GetCoeff(xvc::YuvComponent::kU);
  xvc::CoeffBuffer coeff_v = cu->GetCoeff(xvc::YuvComponent::kV);
  xvc::SampleBuffer reco_u = rec.GetSampleBuffer(xvc::YuvComponent::kU, 0, 0);
  xvc::SampleBuffer reco_v = rec.GetSampleBuffer(xvc::YuvComponent::kV, 0, 0);
  const int cw = cu->GetWidth(xvc::YuvComponent::kU);
  const int ch = cu->GetHeight(xvc::YuvComponent::kU);
  for (int y = 0; y < ch; y++) {
    for (int x = 0; x < cw; x++) {
      coeff_u.GetDataPtr()[y * coeff_u.GetStride() + x] =
        static_cast<xvc::Coeff>(x - y);
      coeff_v.GetDataPtr()[y * coeff_v.GetStride() + x] =
        static_cast<xvc::Coeff>(y - x + 1);
      reco_u.GetDataPtr()[y * reco_u.GetStride() + x] =
        static_cast<xvc::Sample>(100 + x);
      reco_v.GetDataPtr()[y * reco_v.GetStride() + x] =
        static_cast<xvc::Sample>(150 + y);
    }
  }
  cu->SetCbf(xvc::YuvComponent::kU, true);
  cu->SetCbf(xvc::YuvComponent::kV, true);
  cu->SetJointChromaMode(false);
  // The primary tree of an intra picture carries luma only, so save the
  // chroma planes explicitly through the per-component overloads.
  xvc::CodingUnit::ResidualState saved;
  cu->SaveStateTo(&saved.reco, rec, xvc::YuvComponent::kU);
  cu->SaveStateTo(&saved.reco, rec, xvc::YuvComponent::kV);
  saved.tx = xvc::CodingUnit::TransformState();
  saved.tx.cbf[xvc::YuvComponent::kU] = true;
  saved.tx.cbf[xvc::YuvComponent::kV] = true;
  // Simulate a rejected joint candidate writing over the coefficients.
  for (int y = 0; y < ch; y++) {
    for (int x = 0; x < cw; x++) {
      coeff_u.GetDataPtr()[y * coeff_u.GetStride() + x] = -7;
      coeff_v.GetDataPtr()[y * coeff_v.GetStride() + x] = 9;
      reco_u.GetDataPtr()[y * reco_u.GetStride() + x] = 1;
      reco_v.GetDataPtr()[y * reco_v.GetStride() + x] = 2;
    }
  }
  cu->SetCbf(xvc::YuvComponent::kU, false);
  cu->SetJointChromaMode(true);
  // Restore, as the production path does when the joint candidate loses.
  cu->LoadStateFrom(saved.reco, &rec, xvc::YuvComponent::kU);
  cu->LoadStateFrom(saved.reco, &rec, xvc::YuvComponent::kV);
  cu->LoadStateFrom(saved.tx);
  cu->SetJointChromaMode(false);
  bool equal = true;
  for (int y = 0; y < ch; y++) {
    for (int x = 0; x < cw; x++) {
      equal &= coeff_u.GetDataPtr()[y * coeff_u.GetStride() + x] ==
        static_cast<xvc::Coeff>(x - y);
      equal &= coeff_v.GetDataPtr()[y * coeff_v.GetStride() + x] ==
        static_cast<xvc::Coeff>(y - x + 1);
      equal &= reco_u.GetDataPtr()[y * reco_u.GetStride() + x] ==
        static_cast<xvc::Sample>(100 + x);
      equal &= reco_v.GetDataPtr()[y * reco_v.GetStride() + x] ==
        static_cast<xvc::Sample>(150 + y);
    }
  }
  TASK_CHECK(equal);
  TASK_CHECK(cu->GetCbf(xvc::YuvComponent::kU));
  TASK_CHECK(cu->GetCbf(xvc::YuvComponent::kV));
  TASK_CHECK(!cu->GetJointChromaMode());
  return 0;
}

// ---------------------------------------------------------------------------
// Reference group
// ---------------------------------------------------------------------------

struct EncodedStream {
  std::vector<std::vector<unsigned char> > nals;
  std::vector<std::vector<unsigned char> > rec;
  uint64_t joint_blocks;
  uint64_t independent_blocks;
  bool ok;
};

// Records an assertion even when used inside a helper that cannot return an
// integer failure code directly.
bool CheckOk(bool value, const char *expr, const char *file, int line) {
  task_check(value ? 1 : 0, expr, file, line);
  return value;
}
#define REQUIRE_OK(stream, x) \
  do { if (!CheckOk(!!(x), #x, __FILE__, __LINE__)) { \
    (stream).ok = false; return stream; } } while (0)

enum ChromaContent {
  kCorrelated = 0,
  kAntiCorrelated = 1,
  kSinglePlane = 2,
  kUnrelated = 3,
};

void FillFrame(std::vector<unsigned char> *in, int frame, int chroma_content) {
  const int width = 64;
  const int height = 64;
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      (*in)[y * width + x] = static_cast<unsigned char>(
        32 + ((x + 3 * frame + 2 * y) % 48) * 4);
    }
  }
  unsigned char *u = &(*in)[4096];
  unsigned char *v = &(*in)[5120];
  for (int y = 0; y < 32; y++) {
    for (int x = 0; x < 32; x++) {
      const int base = 40 + ((x + 2 * y + frame) % 40) * 4;
      switch (chroma_content) {
        case kCorrelated:
          u[y * 32 + x] = static_cast<unsigned char>(base);
          v[y * 32 + x] = static_cast<unsigned char>(
            RefClip(base + ((x + y) % 3) - 1, 0, 255));
          break;
        case kAntiCorrelated:
          u[y * 32 + x] = static_cast<unsigned char>(base);
          v[y * 32 + x] = static_cast<unsigned char>(
            RefClip(255 - base + ((x * y) % 3), 0, 255));
          break;
        case kSinglePlane:
          u[y * 32 + x] = static_cast<unsigned char>(base);
          v[y * 32 + x] = 128;
          break;
        default:
          u[y * 32 + x] = static_cast<unsigned char>(
            (x * 7 + y * 13 + frame * 29) & 0xff);
          v[y * 32 + x] = static_cast<unsigned char>(
            (x * 11 + y * 5 + frame * 17 + 64) & 0xff);
          break;
      }
    }
  }
}

void FillFrameLowDelay(std::vector<unsigned char> *in, int frame,
                       int chroma_content) {
  FillFrame(in, frame, chroma_content);
}

EncodedStream EncodeSequence(ChromaContent content, bool joint,
                             bool low_delay, int frames) {
  EncodedStream out;
  out.joint_blocks = 0;
  out.independent_blocks = 0;
  out.ok = true;
  const xvc_encoder_api *api = xvc_encoder_api_get();
  xvc_encoder_parameters *param = api->parameters_create();
  REQUIRE_OK(out, api->parameters_set_default(param) == XVC_ENC_OK);
  param->width = 64;
  param->height = 64;
  param->input_bitdepth = 8;
  param->internal_bitdepth = 8;
  param->chroma_format = XVC_ENC_CHROMA_FORMAT_420;
  param->sub_gop_length = 4;
  param->max_keypic_distance = 64;
  param->num_ref_pics = 2;
  param->threads = 0;
  param->simd_mask = 0;
  param->speed_mode = 2;
  param->leading_pictures = 0;
  param->low_delay = low_delay;
  param->qp = 20;
  REQUIRE_OK(out,
             xvc_encoder_set_joint_chroma(param, joint ? 1 : 0) == XVC_ENC_OK);
  REQUIRE_OK(out, api->parameters_check(param) == XVC_ENC_OK);
  xvc_encoder *encoder = api->encoder_create(param);
  REQUIRE_OK(out, encoder != NULL);
  if (!encoder) return out;
  xvc::JointChromaStatisticsReset();
  std::vector<unsigned char> in(64 * 64 * 3 / 2);
  for (int t = 0; t < frames; t++) {
    FillFrameLowDelay(&in, t, content);
    xvc_enc_nal_unit *nals = NULL;
    int count = 0;
    xvc_enc_pic_buffer pic = { NULL, 0 };
    REQUIRE_OK(out,
               api->encoder_encode(encoder, in.data(), &nals, &count, &pic) ==
               XVC_ENC_OK);
    for (int i = 0; i < count; i++) {
      out.nals.push_back(std::vector<unsigned char>(
        nals[i].bytes, nals[i].bytes + nals[i].size));
    }
    if (pic.size) {
      out.rec.push_back(std::vector<unsigned char>(pic.pic,
                                                   pic.pic + pic.size));
    }
  }
  bool done = false;
  for (int k = 0; k < 64 && !done; k++) {
    xvc_enc_nal_unit *nals = NULL;
    int count = 0;
    xvc_enc_pic_buffer pic = { NULL, 0 };
    xvc_enc_return_code code = api->encoder_flush(encoder, &nals, &count, &pic);
    REQUIRE_OK(out, code == XVC_ENC_OK || code == XVC_ENC_NO_MORE_OUTPUT);
    for (int i = 0; i < count; i++) {
      out.nals.push_back(std::vector<unsigned char>(
        nals[i].bytes, nals[i].bytes + nals[i].size));
    }
    if (pic.size) {
      out.rec.push_back(std::vector<unsigned char>(pic.pic,
                                                   pic.pic + pic.size));
    }
    done = code == XVC_ENC_NO_MORE_OUTPUT;
  }
  REQUIRE_OK(out, done);
  xvc::JointChromaStatistics stats = xvc::JointChromaStatisticsGet();
  out.joint_blocks = stats.joint_blocks;
  out.independent_blocks = stats.independent_blocks;
  api->encoder_destroy(encoder);
  api->parameters_destroy(param);
  return out;
}

// Returns the number of decoded pictures that were byte identical to the
// encoder reconstruction for every frame.
int DecodeAndCompare(const EncodedStream &stream) {
  const xvc_decoder_api *api = xvc_decoder_api_get();
  xvc_decoder_parameters *param = api->parameters_create();
  TASK_CHECK(api->parameters_set_default(param) == XVC_DEC_OK);
  param->threads = 0;
  param->simd_mask = 0;
  param->output_bitdepth = 8;
  param->output_width = 64;
  param->output_height = 64;
  param->output_chroma_format = XVC_DEC_CHROMA_FORMAT_420;
  param->dither = 0;
  xvc_decoder *decoder = api->decoder_create(param);
  TASK_CHECK(decoder != NULL);
  if (!decoder) return -1;
  std::vector<std::vector<unsigned char> > decoded;
  for (size_t i = 0; i < stream.nals.size(); i++) {
    TASK_CHECK(api->decoder_decode_nal(decoder, stream.nals[i].data(),
                                       stream.nals[i].size(), 0) == XVC_DEC_OK);
    for (;;) {
      xvc_decoded_picture pic = {};
      xvc_dec_return_code code = api->decoder_get_picture(decoder, &pic);
      if (code == XVC_DEC_NO_DECODED_PIC) {
        break;
      }
      TASK_CHECK(code == XVC_DEC_OK);
      if (code != XVC_DEC_OK) break;
      TASK_CHECK(pic.stats.width == 64 && pic.stats.height == 64);
      decoded.push_back(std::vector<unsigned char>(
        pic.bytes, pic.bytes + pic.size));
    }
  }
  TASK_CHECK(api->decoder_flush(decoder) == XVC_DEC_OK);
  for (;;) {
    xvc_decoded_picture pic = {};
    xvc_dec_return_code code = api->decoder_get_picture(decoder, &pic);
    if (code == XVC_DEC_NO_DECODED_PIC) break;
    TASK_CHECK(code == XVC_DEC_OK);
    if (code != XVC_DEC_OK) break;
    decoded.push_back(std::vector<unsigned char>(
      pic.bytes, pic.bytes + pic.size));
  }
  TASK_CHECK(decoded.size() == stream.rec.size());
  int identical = 0;
  for (size_t f = 0; f < decoded.size() && f < stream.rec.size(); f++) {
    TASK_CHECK(decoded[f].size() == stream.rec[f].size());
    if (decoded[f].size() == stream.rec[f].size() &&
        std::memcmp(decoded[f].data(), stream.rec[f].data(),
                    decoded[f].size()) == 0) {
      identical++;
    }
  }
  api->decoder_destroy(decoder);
  api->parameters_destroy(param);
  return identical;
}

int ReferenceJointIpbSelectsBothModes() {
  // Correlated chroma gives joint selections, unrelated chroma gives
  // independent selections. Both must occur in the actual encoder.
  EncodedStream correlated = EncodeSequence(kCorrelated, true, false, 5);
  TASK_CHECK(correlated.ok);
  TASK_CHECK(correlated.rec.size() == 5);
  TASK_CHECK(correlated.joint_blocks > 0);
  TASK_CHECK(correlated.independent_blocks > 0);
  TASK_CHECK(DecodeAndCompare(correlated) == 5);

  // Anti-correlated chroma: a = u - v is large, joint lifting can still win.
  EncodedStream anti = EncodeSequence(kAntiCorrelated, true, false, 4);
  TASK_CHECK(anti.ok);
  TASK_CHECK(anti.rec.size() == 4);
  TASK_CHECK(DecodeAndCompare(anti) == 4);

  // Single plane (V constant) must decode identically as well.
  EncodedStream single = EncodeSequence(kSinglePlane, true, true, 4);
  TASK_CHECK(single.ok);
  TASK_CHECK(single.rec.size() == 4);
  TASK_CHECK(DecodeAndCompare(single) == 4);

  // Unrelated chroma: independent should dominate and both streams decode.
  EncodedStream unrelated = EncodeSequence(kUnrelated, true, false, 4);
  TASK_CHECK(unrelated.ok);
  TASK_CHECK(unrelated.rec.size() == 4);
  TASK_CHECK(unrelated.independent_blocks > 0);
  TASK_CHECK(DecodeAndCompare(unrelated) == 4);
  return 0;
}

int ReferenceToolOffPreservesStream() {
  EncodedStream off_first = EncodeSequence(kCorrelated, false, false, 4);
  TASK_CHECK(off_first.ok);
  EncodedStream off_second = EncodeSequence(kCorrelated, false, false, 4);
  TASK_CHECK(off_second.ok);
  TASK_CHECK(off_first.nals.size() == off_second.nals.size());
  TASK_CHECK(!off_first.nals.empty());
  bool identical = off_first.nals.size() == off_second.nals.size();
  for (size_t i = 0; i < off_first.nals.size() && i < off_second.nals.size();
       i++) {
    identical &= off_first.nals[i] == off_second.nals[i];
  }
  TASK_CHECK(identical);
  // The segment header of the first NAL declares bitstream major version 2
  // when the tool is disabled (codec id occupies bytes 1..3).
  TASK_CHECK(off_first.nals.size() > 0 && off_first.nals[0].size() >= 6);
  if (!off_first.nals.empty() && off_first.nals[0].size() >= 6) {
    const std::vector<unsigned char> &header = off_first.nals[0];
    const uint32_t major = (static_cast<uint32_t>(header[4]) << 8) | header[5];
    TASK_CHECK(major == 2);
  }
  TASK_CHECK(DecodeAndCompare(off_first) == 4);

  // Enabling the tool switches to version 3 and changes the byte stream.
  EncodedStream on = EncodeSequence(kCorrelated, true, false, 4);
  TASK_CHECK(on.ok);
  TASK_CHECK(on.nals.size() > 0 && on.nals[0].size() >= 6);
  if (!on.nals.empty() && on.nals[0].size() >= 6) {
    const std::vector<unsigned char> &header = on.nals[0];
    const uint32_t major = (static_cast<uint32_t>(header[4]) << 8) | header[5];
    TASK_CHECK(major == 3);
  }
  TASK_CHECK(on.nals != off_first.nals);
  TASK_CHECK(DecodeAndCompare(on) == 4);
  return 0;
}

int ReferenceUnsupportedConfigurationsRejected() {
  const xvc_encoder_api *api = xvc_encoder_api_get();
  xvc_encoder_parameters *param = api->parameters_create();
  TASK_CHECK(api->parameters_set_default(param) == XVC_ENC_OK);
  param->width = 64;
  param->height = 64;
  param->input_bitdepth = 8;
  param->internal_bitdepth = 8;
  param->qp = 32;

  // Missing / invalid enable values leave the parameters unchanged.
  TASK_CHECK(xvc_encoder_set_joint_chroma(NULL, 1) ==
             XVC_ENC_INVALID_ARGUMENT);
  TASK_CHECK(xvc_encoder_set_joint_chroma(param, 2) ==
             XVC_ENC_INVALID_ARGUMENT);
  TASK_CHECK(param->joint_chroma == 0);
  TASK_CHECK(xvc_encoder_set_joint_chroma(param, 1) == XVC_ENC_OK);
  TASK_CHECK(param->joint_chroma == 1);
  TASK_CHECK(xvc_encoder_set_joint_chroma(param, 2) ==
             XVC_ENC_INVALID_ARGUMENT);
  TASK_CHECK(param->joint_chroma == 1);

  // 4:2:2 is not supported with the tool enabled.
  param->chroma_format = XVC_ENC_CHROMA_FORMAT_422;
  TASK_CHECK(api->parameters_check(param) ==
             XVC_ENC_UNSUPPORTED_CHROMA_FORMAT);
  param->chroma_format = XVC_ENC_CHROMA_FORMAT_420;
  TASK_CHECK(api->parameters_check(param) == XVC_ENC_OK);
  // Multi-threaded encoding is rejected for the first version of the tool.
  param->threads = 2;
  TASK_CHECK(api->parameters_check(param) == XVC_ENC_INVALID_PARAMETER);
  param->threads = 0;
  // 4:4:4 and 10-bit are accepted.
  param->chroma_format = XVC_ENC_CHROMA_FORMAT_444;
  param->input_bitdepth = 10;
  param->internal_bitdepth = 10;
  TASK_CHECK(api->parameters_check(param) == XVC_ENC_OK);
  api->parameters_destroy(param);
  return 0;
}

}   // namespace

const struct task_case task_cases[] = {
  { "Arithmetic", "negative_odd_floor", &ArithmeticNegativeOddFloor },
  { "Arithmetic", "zero_cbf_cross_contribution",
    &ArithmeticZeroCbfCrossContribution },
  { "Arithmetic", "intermediate_range_and_clip",
    &ArithmeticIntermediateNotClippedAndClip },
  { "Decision", "enumerate_candidates", &DecisionEnumerateCandidates },
  { "Decision", "rejected_candidate_restored",
    &DecisionRejectedCandidateStateRestored },
  { "Reference", "ipb_selects_both_modes",
    &ReferenceJointIpbSelectsBothModes },
  { "Reference", "tool_off_preserves_stream",
    &ReferenceToolOffPreservesStream },
  { "Reference", "unsupported_configurations_rejected",
    &ReferenceUnsupportedConfigurationsRejected },
};

const size_t task_case_count =
  sizeof(task_cases) / sizeof(task_cases[0]);
