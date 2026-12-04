// Task verification cases for the optional joint chroma lifting tool.
//
// Registered with task_support/check.h and driven by task_support/driver.c
// (which provides main()). Do not define main() here.
//
// Groups:
//   Arithmetic - independent integer reference checks for the lifting core,
//                negative-odd floor rounding, zero-CBF cross contributions
//                and sample clipping.
//   Decision   - a fixed 64x64 4:2:0 leaf block is enumerated with both
//                candidates through the production CuEncoder decision path;
//                real reconstruction SSE, the one-bit bypass mode cost,
//                tie preference for independent coding and failed-candidate
//                state restoration are asserted.
//   Reference  - four non-zero chroma videos (correlated, anti-correlated,
//                single-plane and unrelated) with motion are encoded through
//                the public I/P/B codec with the tool enabled and decoded;
//                every frame is compared against the encoder reconstruction.
//                Real stream counters prove both modes are selected; the
//                disabled path keeps version 2.0 signaling and is byte
//                identical to the default (setter never called) path.

#include "task_support/check.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "xvc_common_lib/joint_chroma.h"
#include "xvc_common_lib/utils.h"
#include "xvc_enc_lib/bit_writer.h"
#include "xvc_enc_lib/cu_encoder.h"
#include "xvc_enc_lib/syntax_writer.h"
#include "xvc_enc_lib/xvcenc.h"
#include "xvc_dec_lib/xvcdec.h"

namespace {

typedef unsigned char Byte;

static Byte ClipByte(int value) {
  return static_cast<Byte>(std::min(255, std::max(0, value)));
}

// Independent reference for floor(x / 2) towards negative infinity.
static int ReferenceFloorDiv2(int value) {
  if (value >= 0) {
    return value / 2;
  }
  return (value - 1) / 2;
}

// ---------------------------------------------------------------------------
// Arithmetic group
// ---------------------------------------------------------------------------

static int ArithmeticIntegerCore() {
  // Explicit negative-odd cases from the specification / public consumer.
  TASK_CHECK(xvc::JointChromaFloorDiv2(-7) == -4);
  TASK_CHECK(xvc::JointChromaFloorDiv2(-5) == -3);
  TASK_CHECK(xvc::JointChromaFloorDiv2(-3) == -2);
  TASK_CHECK(xvc::JointChromaFloorDiv2(-2) == -1);
  TASK_CHECK(xvc::JointChromaFloorDiv2(-1) == -1);
  TASK_CHECK(xvc::JointChromaFloorDiv2(0) == 0);
  TASK_CHECK(xvc::JointChromaFloorDiv2(1) == 0);
  TASK_CHECK(xvc::JointChromaFloorDiv2(7) == 3);

  int a = 0;
  int b = 0;
  xvc::JointChromaForward(-5, 2, &a, &b);
  TASK_CHECK(a == -7);
  TASK_CHECK(b == -2);
  int u = 0;
  int v = 0;
  xvc::JointChromaInverse(a, b, &u, &v);
  TASK_CHECK(u == -5);
  TASK_CHECK(v == 2);

  // Exhaustive bounded cross-check against the independent integer reference.
  for (int uu = -96; uu <= 96; uu++) {
    for (int vv = -96; vv <= 96; vv++) {
      int fa = 0;
      int fb = 0;
      xvc::JointChromaForward(uu, vv, &fa, &fb);
      const int expected_a = uu - vv;
      const int expected_b = vv + ReferenceFloorDiv2(expected_a);
      TASK_CHECK(fa == expected_a);
      TASK_CHECK(fb == expected_b);
      int ru = 0;
      int rv = 0;
      xvc::JointChromaInverse(fa, fb, &ru, &rv);
      TASK_CHECK(ru == uu);
      TASK_CHECK(rv == vv);
    }
  }

  // The core must preserve signed lifting intermediates outside the pixel
  // range instead of clipping them.
  int big_a = 0;
  int big_b = 0;
  xvc::JointChromaForward(-255, 255, &big_a, &big_b);
  TASK_CHECK(big_a == -510);
  TASK_CHECK(big_b == 0);
  xvc::JointChromaForward(255, -255, &big_a, &big_b);
  TASK_CHECK(big_a == 510);
  // Perfectly anti-correlated extremes collapse the b lift to zero; the
  // unclipped signed a intermediate (510) is still returned as-is.
  TASK_CHECK(big_b == 0);
  // A negative odd a exercises floor rounding inside the forward core.
  int odd_a = 0;
  int odd_b = 0;
  xvc::JointChromaForward(-200, 207, &odd_a, &odd_b);
  TASK_CHECK(odd_a == -407);
  TASK_CHECK(odd_b == 207 + ReferenceFloorDiv2(-407));
  TASK_CHECK(ReferenceFloorDiv2(-407) == -204);
  TASK_CHECK(odd_b == 3);

  // Tie / selection rule.
  TASK_CHECK(xvc::JointChromaChooseMode(100, 100) == 0);
  TASK_CHECK(xvc::JointChromaChooseMode(101, 100) == 1);
  TASK_CHECK(xvc::JointChromaChooseMode(100, 101) == 0);
  return 0;
}

static int ArithmeticZeroCbfCrossAndClip() {
  // Zero A CBF means the reconstructed lifting plane a_hat is zero while
  // B may carry energy: the inverse pair must still contribute B to both
  // U and V (a zero CBF in one plane must not skip the other plane).
  const int b_values[] = {-17, -1, 0, 1, 13, 42};
  for (size_t i = 0; i < sizeof(b_values) / sizeof(b_values[0]); i++) {
    const int bb = b_values[i];
    int uu = 999;
    int vv = 999;
    xvc::JointChromaInverse(0, bb, &uu, &vv);
    TASK_CHECK(vv == bb - ReferenceFloorDiv2(0));
    TASK_CHECK(uu == 0 + vv);
    TASK_CHECK(uu == bb);
    TASK_CHECK(vv == bb);
  }

  // Zero B CBF: b_hat == 0, so V gets -floor(a/2) and U gets
  // a - floor(a/2) (i.e. ceil(a/2)); the cross contribution of A remains.
  const int a_values[] = {-7, -5, -4, -3, -1, 0, 1, 2, 3, 6};
  for (size_t i = 0; i < sizeof(a_values) / sizeof(a_values[0]); i++) {
    const int aa = a_values[i];
    int uu = 999;
    int vv = 999;
    xvc::JointChromaInverse(aa, 0, &uu, &vv);
    const int expected_v = -ReferenceFloorDiv2(aa);
    const int expected_u = aa + expected_v;
    TASK_CHECK(vv == expected_v);
    TASK_CHECK(uu == expected_u);
    // Round trip with the forward core on the recovered residuals.
    int fa = 0;
    int fb = 0;
    xvc::JointChromaForward(uu, vv, &fa, &fb);
    TASK_CHECK(fa == aa);
    TASK_CHECK(fb == 0);
  }

  // Production reconstruction clips only the final sample sum to the
  // 8-bit sample range; verify the exact clip helper used by the codec.
  TASK_CHECK(xvc::util::Clip3<xvc::Sample>(-1,
             static_cast<xvc::Sample>(0), static_cast<xvc::Sample>(255)) == 0);
  TASK_CHECK(xvc::util::Clip3<xvc::Sample>(0,
             static_cast<xvc::Sample>(0), static_cast<xvc::Sample>(255)) == 0);
  TASK_CHECK(xvc::util::Clip3<xvc::Sample>(128,
             static_cast<xvc::Sample>(0), static_cast<xvc::Sample>(255)) == 128);
  TASK_CHECK(xvc::util::Clip3<xvc::Sample>(255,
             static_cast<xvc::Sample>(0), static_cast<xvc::Sample>(255)) == 255);
  TASK_CHECK(xvc::util::Clip3<xvc::Sample>(256,
             static_cast<xvc::Sample>(0), static_cast<xvc::Sample>(255)) == 255);
  TASK_CHECK(xvc::util::Clip3<xvc::Sample>(100000,
             static_cast<xvc::Sample>(0), static_cast<xvc::Sample>(255)) == 255);
  return 0;
}

// ---------------------------------------------------------------------------
// Decision group: fixed leaf block enumeration through the real CuEncoder
// ---------------------------------------------------------------------------

static uint64_t TestBlockSse(const xvc::CodingUnit *cu, xvc::YuvComponent comp,
                             const xvc::YuvPicture &orig,
                             const xvc::YuvPicture &reco) {
  const int x = cu->GetPosX(comp);
  const int y = cu->GetPosY(comp);
  const int w = cu->GetWidth(comp);
  const int h = cu->GetHeight(comp);
  const xvc::SampleBufferConst o = orig.GetSampleBuffer(comp, x, y);
  const xvc::SampleBufferConst r = reco.GetSampleBuffer(comp, x, y);
  uint64_t sse = 0;
  for (int row = 0; row < h; row++) {
    const xvc::Sample *orow = o.GetDataPtr() + row * o.GetStride();
    const xvc::Sample *rrow = r.GetDataPtr() + row * r.GetStride();
    for (int col = 0; col < w; col++) {
      const int d = static_cast<int>(orow[col]) - static_cast<int>(rrow[col]);
      sse += static_cast<uint64_t>(d * d);
    }
  }
  return sse;
}

static bool SnapshotMatches(
    const xvc::CodingUnit *cu,
    const xvc::CodingUnit::ReconstructionState &snap_reco,
    const xvc::CodingUnit::TransformState &snap_tx,
    const xvc::YuvPicture &rec) {
  for (int comp_idx = 1; comp_idx <= 2; comp_idx++) {
    const xvc::YuvComponent comp = static_cast<xvc::YuvComponent>(comp_idx);
    const int w = cu->GetWidth(comp);
    const int h = cu->GetHeight(comp);
    const xvc::SampleBufferConst rb =
      rec.GetSampleBuffer(comp, cu->GetPosX(comp), cu->GetPosY(comp));
    for (int row = 0; row < h; row++) {
      const xvc::Sample *rrow = rb.GetDataPtr() + row * rb.GetStride();
      for (int col = 0; col < w; col++) {
        if (rrow[col] != snap_reco.reco[comp_idx][row * w + col]) {
          return false;
        }
      }
    }
    const xvc::CoeffBufferConst cb = cu->GetCoeff(comp);
    for (int row = 0; row < h; row++) {
      const xvc::Coeff *crow = cb.GetDataPtr() + row * cb.GetStride();
      for (int col = 0; col < w; col++) {
        if (crow[col] != snap_reco.coeff[comp_idx][row * w + col]) {
          return false;
        }
      }
    }
  }
  if (cu->GetRootCbf() != snap_tx.root_cbf) return false;
  if (cu->GetCbf(xvc::YuvComponent::kU) != snap_tx.cbf[1]) return false;
  if (cu->GetCbf(xvc::YuvComponent::kV) != snap_tx.cbf[2]) return false;
  if (cu->GetTransformSkip(xvc::YuvComponent::kU) !=
      snap_tx.transform_skip[1]) return false;
  if (cu->GetTransformSkip(xvc::YuvComponent::kV) !=
      snap_tx.transform_skip[2]) return false;
  return true;
}

static int DecisionFixedLeafBlock() {
  using namespace xvc;

  EncoderSimdFunctions simd(SimdCpu::GetMaskedCaps(0), 8);
  YuvPicture orig(ChromaFormat::k420, 64, 64, 8, false, 0, 0);
  YuvPicture rec(ChromaFormat::k420, 64, 64, 8, true, 0, 0);
  PictureData pic(ChromaFormat::k420, 64, 64, 8);
  SegmentHeader segment;
  segment.chroma_format = ChromaFormat::k420;
  segment.internal_bitdepth = 8;
  segment.max_binary_split_depth = 3;
  segment.joint_chroma_enabled = true;
  Qp qp(32, ChromaFormat::k420, 8, 1.0);
  pic.Init(segment, qp, true);
  EncoderSettings settings;
  settings.Initialize(SpeedMode::kFast);
  CuEncoder encoder(simd, orig, &rec, &pic, settings);

  CodingUnit *cu = pic.GetCtu(CuTree::Primary, 0);
  TASK_CHECK(cu != 0);
  cu->SetQp(qp);
  cu->SetPredMode(PredictionMode::kIntra);

  const int cw = cu->GetWidth(YuvComponent::kU);  // 32 for 4:2:0
  const int ch = cu->GetHeight(YuvComponent::kU);
  TASK_CHECK(cw == 32 && ch == 32);

  // Fixed correlated chroma block: predictions are smooth ramps and the
  // signed residuals u/v are close to each other (a = u-v is small).
  SampleBuffer orig_u = orig.GetSampleBuffer(YuvComponent::kU, 0, 0);
  SampleBuffer orig_v = orig.GetSampleBuffer(YuvComponent::kV, 0, 0);
  SampleBuffer pred_u = encoder.GetPredBuffer(YuvComponent::kU);
  SampleBuffer pred_v = encoder.GetPredBuffer(YuvComponent::kV);
  for (int y = 0; y < ch; y++) {
    for (int x = 0; x < cw; x++) {
      const int pu = 128 + ((x * 3 + y * 5) % 21) - 10;
      const int pv = 128 + ((x * 3 + y * 5) % 21) - 10 + ((x + y) % 3 - 1);
      pred_u.GetDataPtr()[y * pred_u.GetStride() + x] = ClipByte(pu);
      pred_v.GetDataPtr()[y * pred_v.GetStride() + x] = ClipByte(pv);
      const int ru = ((x * 7 + y * 11) % 60) - 30;
      const int rv = ru + ((x + y) % 5 - 2);
      orig_u.GetDataPtr()[y * orig_u.GetStride() + x] = ClipByte(pu + ru);
      orig_v.GetDataPtr()[y * orig_v.GetStride() + x] = ClipByte(pv + rv);
    }
  }

  // Establish the independent candidate with the production transform,
  // RDO quantization and reconstruction path.
  BitWriter bit_writer;
  SyntaxWriter base_writer(qp, PicturePredictionType::kIntra, &bit_writer);
  RdoSyntaxWriter rdo_writer(base_writer, 0);
  const Distortion ind_dist_u =
    encoder.TransformAndReconstruct(cu, YuvComponent::kU, qp, rdo_writer,
                                    orig, &rec);
  const Distortion ind_dist_v =
    encoder.TransformAndReconstruct(cu, YuvComponent::kV, qp, rdo_writer,
                                    orig, &rec);
  TASK_CHECK(ind_dist_u != std::numeric_limits<Distortion>::max());
  TASK_CHECK(ind_dist_v != std::numeric_limits<Distortion>::max());

  // The bypass mode bin costs exactly one RDO bit.
  {
    BitWriter bw2;
    SyntaxWriter sw(qp, PicturePredictionType::kIntra, &bw2);
    RdoSyntaxWriter counter(sw, 0);
    counter.WriteJointChromaMode(0);
    TASK_CHECK(counter.GetNumWrittenBits() == 1);
    counter.WriteJointChromaMode(1);
    TASK_CHECK(counter.GetNumWrittenBits() == 2);
  }

  // Snapshot the committed independent state for rollback verification.
  CodingUnit::ReconstructionState snap_reco;
  cu->SaveStateTo(&snap_reco, rec, YuvComponent::kU);
  cu->SaveStateTo(&snap_reco, rec, YuvComponent::kV);
  CodingUnit::TransformState snap_tx;
  cu->SaveStateTo(&snap_tx);
  const uint64_t snap_sse_u = TestBlockSse(cu, YuvComponent::kU, orig, rec);
  const uint64_t snap_sse_v = TestBlockSse(cu, YuvComponent::kV, orig, rec);
  TASK_CHECK(snap_sse_u == ind_dist_u);
  TASK_CHECK(snap_sse_v == ind_dist_v);

  // Force the independent winner: the joint candidate is evaluated and must
  // be rolled back, leaving the exact snapshot state.
  CuEncoder::JointChromaDecisionReport rep_ind;
  int forced_ind =
    encoder.DecideJointChromaPair(cu, qp, base_writer, &rep_ind, 0);
  TASK_CHECK(forced_ind == 0);
  TASK_CHECK(rep_ind.chosen == 0);
  TASK_CHECK(cu->GetJointChromaMode() == false);
  TASK_CHECK(SnapshotMatches(cu, snap_reco, snap_tx, rec));
  TASK_CHECK(TestBlockSse(cu, YuvComponent::kU, orig, rec) == snap_sse_u);
  TASK_CHECK(TestBlockSse(cu, YuvComponent::kV, orig, rec) == snap_sse_v);

  // The report carries the real measured image-domain SSE (never lifting
  // domain error) and the actual pair bit cost including the mode bit.
  TASK_CHECK(rep_ind.independent.mode == 0);
  TASK_CHECK(rep_ind.joint.mode == 1);
  TASK_CHECK(rep_ind.independent.pair_bits >= 1);
  TASK_CHECK(rep_ind.joint.pair_bits >= 1);
  TASK_CHECK(rep_ind.independent.sse_u == snap_sse_u);
  TASK_CHECK(rep_ind.independent.sse_v == snap_sse_v);
  const Cost expected_ind_cost =
    rep_ind.independent.sse_u + rep_ind.independent.sse_v +
    static_cast<Cost>(static_cast<double>(rep_ind.independent.pair_bits) *
                      qp.GetLambda() + 0.5);
  TASK_CHECK(rep_ind.independent.cost == expected_ind_cost);
  TASK_CHECK(rep_ind.joint.cost ==
    rep_ind.joint.sse_u + rep_ind.joint.sse_v +
    static_cast<Cost>(static_cast<double>(rep_ind.joint.pair_bits) *
                      qp.GetLambda() + 0.5));

  // Force the joint winner: joint coefficients/reconstruction are committed
  // and the committed image SSE must equal the reported joint SSE.
  CuEncoder::JointChromaDecisionReport rep_joint;
  int forced_joint =
    encoder.DecideJointChromaPair(cu, qp, base_writer, &rep_joint, 1);
  TASK_CHECK(forced_joint == 1);
  TASK_CHECK(rep_joint.chosen == 1);
  TASK_CHECK(cu->GetJointChromaMode() == true);
  TASK_CHECK(TestBlockSse(cu, YuvComponent::kU, orig, rec) ==
             rep_joint.joint.sse_u);
  TASK_CHECK(TestBlockSse(cu, YuvComponent::kV, orig, rec) ==
             rep_joint.joint.sse_v);
  // Committed samples are always clipped to the 8-bit range.
  const SampleBufferConst ru =
    rec.GetSampleBuffer(YuvComponent::kU, 0, 0);
  const SampleBufferConst rv =
    rec.GetSampleBuffer(YuvComponent::kV, 0, 0);
  for (int y = 0; y < ch; y++) {
    for (int x = 0; x < cw; x++) {
      TASK_CHECK(ru.GetDataPtr()[y * ru.GetStride() + x] <= 255);
      TASK_CHECK(rv.GetDataPtr()[y * rv.GetStride() + x] <= 255);
    }
  }

  // Restore the independent snapshot and run the unforced RDO choice; the
  // decision must match the shared tie-aware selector exactly.
  cu->LoadStateFrom(snap_reco, &rec, YuvComponent::kU);
  cu->LoadStateFrom(snap_reco, &rec, YuvComponent::kV);
  cu->LoadStateFrom(snap_tx);
  cu->SetJointChromaMode(false);
  CuEncoder::JointChromaDecisionReport rep_real;
  int real_choice =
    encoder.DecideJointChromaPair(cu, qp, base_writer, &rep_real, -1);
  const int expected_choice =
    xvc::JointChromaChooseMode(rep_real.independent.cost,
                               rep_real.joint.cost);
  TASK_CHECK(real_choice == expected_choice);
  TASK_CHECK(rep_real.chosen == expected_choice);
  TASK_CHECK(cu->GetJointChromaMode() == (real_choice == 1));
  if (real_choice == 1) {
    TASK_CHECK(TestBlockSse(cu, YuvComponent::kU, orig, rec) ==
               rep_real.joint.sse_u);
    TASK_CHECK(TestBlockSse(cu, YuvComponent::kV, orig, rec) ==
               rep_real.joint.sse_v);
  } else {
    TASK_CHECK(SnapshotMatches(cu, snap_reco, snap_tx, rec));
    TASK_CHECK(TestBlockSse(cu, YuvComponent::kU, orig, rec) == snap_sse_u);
  }

  std::printf("Decision fixed block: indep sse=(%llu,%llu) bits=%llu cost=%llu"
              " | joint sse=(%llu,%llu) bits=%llu cost=%llu | choice=%d\n",
              static_cast<unsigned long long>(rep_real.independent.sse_u),
              static_cast<unsigned long long>(rep_real.independent.sse_v),
              static_cast<unsigned long long>(rep_real.independent.pair_bits),
              static_cast<unsigned long long>(rep_real.independent.cost),
              static_cast<unsigned long long>(rep_real.joint.sse_u),
              static_cast<unsigned long long>(rep_real.joint.sse_v),
              static_cast<unsigned long long>(rep_real.joint.pair_bits),
              static_cast<unsigned long long>(rep_real.joint.cost),
              real_choice);
  return 0;
}

// ---------------------------------------------------------------------------
// Reference group: public API I/P/B codec runs on four chroma videos
// ---------------------------------------------------------------------------

struct TestStream {
  std::vector<std::vector<Byte> > nals;
  std::vector<std::vector<Byte> > rec;
};

static void MakeVideo(int kind, std::vector<std::vector<Byte> > *frames) {
  const int W = 64;
  const int H = 64;
  const int CW = 32;
  const int CH = 32;
  frames->assign(5, std::vector<Byte>(W * H * 3 / 2, 128));
  for (int t = 0; t < 5; t++) {
    std::vector<Byte> &frame = (*frames)[t];
    Byte *y_plane = frame.data();
    Byte *u_plane = y_plane + W * H;
    Byte *v_plane = u_plane + CW * CH;
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        y_plane[y * W + x] =
          ClipByte(32 + ((x + 3 * t + 2 * y) % 48) * 4);
      }
    }
    uint32_t lcg_u = 0x12345678u + static_cast<uint32_t>(kind) * 999u;
    uint32_t lcg_v = 0x87654321u + static_cast<uint32_t>(kind) * 777u;
    for (int cy = 0; cy < CH; cy++) {
      for (int cx = 0; cx < CW; cx++) {
        const int sx = (cx + 2 * t) & (CW - 1);
        const int sy = (cy + t) & (CH - 1);
        int u = 128;
        int v = 128;
        if (kind == 0) {
          // Correlated chroma: U and V share the moving field.
          const int f = ((sx + sy) % 40) - 20;
          u = 128 + f + ((cx + cy + t) % 7) - 3;
          v = 128 + f + ((cx - cy + 2 * t + 64) % 7) - 3;
        } else if (kind == 1) {
          // Anti-correlated chroma: V follows the negated field of U.
          const int f = ((sx * 2 + sy * 3 + t) % 48) - 24;
          u = 128 + f;
          v = 128 - f + ((cx + t) % 5) - 2;
        } else if (kind == 2) {
          // Single chroma plane carries all chroma motion; V is constant.
          u = 128 + ((sx * 3 + sy * 5 + 7 * t) % 56) - 28;
          v = 128;
        } else {
          // Unrelated chroma: two independent deterministic moving fields.
          lcg_u = lcg_u * 1664525u + 1013904223u;
          lcg_v = lcg_v * 22695477u + 1u;
          u = 128 + static_cast<int>((lcg_u >> 16) % 64) - 32 +
              ((sx + t) % 9) - 4;
          v = 128 + static_cast<int>((lcg_v >> 16) % 64) - 32 +
              ((sy + 2 * t) % 9) - 4;
        }
        u_plane[cy * CW + cx] = ClipByte(u);
        v_plane[cy * CW + cx] = ClipByte(v);
      }
    }
  }
}

static int EncodeVideo(const std::vector<std::vector<Byte> > &frames,
                       int joint, bool call_setter, TestStream *out) {
  const xvc_encoder_api *api = xvc_encoder_api_get();
  xvc_encoder_parameters *p = api->parameters_create();
  if (!p) return 1;
  if (api->parameters_set_default(p) != XVC_ENC_OK) return 2;
  p->width = 64;
  p->height = 64;
  p->input_bitdepth = 8;
  p->internal_bitdepth = 8;
  p->chroma_format = XVC_ENC_CHROMA_FORMAT_420;
  p->sub_gop_length = 4;
  p->max_keypic_distance = 64;
  p->num_ref_pics = 2;
  p->threads = 0;
  p->simd_mask = 0;
  p->qp = 32;
  p->speed_mode = 2;
  p->leading_pictures = 0;
  if (call_setter) {
    if (xvc_encoder_set_joint_chroma(p, joint ? 1 : 0) != XVC_ENC_OK) return 3;
  } else if (joint) {
    return 4;
  }
  if (api->parameters_check(p) != XVC_ENC_OK) return 5;
  xvc_encoder *e = api->encoder_create(p);
  if (!e) return 6;

  for (size_t t = 0; t < frames.size(); t++) {
    xvc_enc_nal_unit *n = NULL;
    int cn = 0;
    xvc_enc_pic_buffer pic = {NULL, 0};
    xvc_enc_return_code rc =
      api->encoder_encode(e, frames[t].data(), &n, &cn, &pic);
    if (rc != XVC_ENC_OK) return 7;
    for (int i = 0; i < cn; i++) {
      out->nals.push_back(std::vector<Byte>(n[i].bytes, n[i].bytes + n[i].size));
    }
    if (pic.size != 0) {
      if (pic.size != 6144) return 8;
      out->rec.push_back(std::vector<Byte>(pic.pic, pic.pic + pic.size));
    }
  }
  bool flushed = false;
  for (int k = 0; k < 32; k++) {
    xvc_enc_nal_unit *n = NULL;
    int cn = 0;
    xvc_enc_pic_buffer pic = {NULL, 0};
    xvc_enc_return_code rc =
      api->encoder_flush(e, &n, &cn, &pic);
    if (rc != XVC_ENC_OK && rc != XVC_ENC_NO_MORE_OUTPUT) return 9;
    for (int i = 0; i < cn; i++) {
      out->nals.push_back(std::vector<Byte>(n[i].bytes, n[i].bytes + n[i].size));
    }
    if (pic.size != 0) {
      if (pic.size != 6144) return 10;
      out->rec.push_back(std::vector<Byte>(pic.pic, pic.pic + pic.size));
    }
    if (rc == XVC_ENC_NO_MORE_OUTPUT) {
      flushed = true;
      break;
    }
  }
  api->encoder_destroy(e);
  api->parameters_destroy(p);
  return (flushed && out->rec.size() == 5 && out->nals.size() >= 6) ? 0 : 11;
}

static int DecodeVerify(const TestStream &s) {
  const xvc_decoder_api *api = xvc_decoder_api_get();
  xvc_decoder_parameters *p = api->parameters_create();
  if (!p) return 1;
  if (api->parameters_set_default(p) != XVC_DEC_OK) return 2;
  p->threads = 0;
  p->simd_mask = 0;
  p->output_bitdepth = 8;
  p->output_width = 64;
  p->output_height = 64;
  p->output_chroma_format = XVC_DEC_CHROMA_FORMAT_420;
  p->dither = 0;
  xvc_decoder *d = api->decoder_create(p);
  if (!d) return 3;

  size_t count = 0;
  int drain_rc = 0;
  for (;;) {
    xvc_decoded_picture pic;
    std::memset(&pic, 0, sizeof(pic));
    xvc_dec_return_code rc = api->decoder_get_picture(d, &pic);
    if (rc == XVC_DEC_NO_DECODED_PIC) break;
    if (rc != XVC_DEC_OK) { drain_rc = 4; break; }
    if (pic.stats.width != 64 || pic.stats.height != 64 ||
        !pic.stats.conforming) { drain_rc = 5; break; }
    if (pic.size != 6144) { drain_rc = 6; break; }
    if (count >= s.rec.size()) { drain_rc = 7; break; }
    if (std::memcmp(pic.bytes, s.rec[count].data(), 6144) != 0) {
      drain_rc = 8;
      break;
    }
    ++count;
  }
  if (drain_rc == 0) {
    for (size_t i = 0; i < s.nals.size(); i++) {
      if (api->decoder_decode_nal(d, s.nals[i].data(), s.nals[i].size(), 0)
          != XVC_DEC_OK) {
        drain_rc = 9;
        break;
      }
      for (;;) {
        xvc_decoded_picture pic;
        std::memset(&pic, 0, sizeof(pic));
        xvc_dec_return_code rc = api->decoder_get_picture(d, &pic);
        if (rc == XVC_DEC_NO_DECODED_PIC) break;
        if (rc != XVC_DEC_OK) { drain_rc = 10; break; }
        if (pic.stats.width != 64 || pic.stats.height != 64 ||
            !pic.stats.conforming || pic.size != 6144) {
          drain_rc = 11;
          break;
        }
        if (count >= s.rec.size() ||
            std::memcmp(pic.bytes, s.rec[count].data(), 6144) != 0) {
          drain_rc = 12;
          break;
        }
        ++count;
      }
      if (drain_rc != 0) break;
    }
  }
  if (drain_rc == 0 && api->decoder_flush(d) != XVC_DEC_OK) drain_rc = 13;
  if (drain_rc == 0) {
    for (;;) {
      xvc_decoded_picture pic;
      std::memset(&pic, 0, sizeof(pic));
      xvc_dec_return_code rc = api->decoder_get_picture(d, &pic);
      if (rc == XVC_DEC_NO_DECODED_PIC) break;
      if (rc != XVC_DEC_OK) { drain_rc = 14; break; }
      if (pic.stats.width != 64 || pic.stats.height != 64 ||
          !pic.stats.conforming || pic.size != 6144) {
        drain_rc = 15;
        break;
      }
      if (count >= s.rec.size() ||
          std::memcmp(pic.bytes, s.rec[count].data(), 6144) != 0) {
        drain_rc = 16;
        break;
      }
      ++count;
    }
  }
  api->decoder_destroy(d);
  api->parameters_destroy(p);
  if (drain_rc != 0) return drain_rc;
  return count == 5 ? 0 : 17;
}

static int SegmentMajorVersion(const TestStream &s, int *major) {
  for (size_t i = 0; i < s.nals.size(); i++) {
    const std::vector<Byte> &nal = s.nals[i];
    if (nal.size() >= 7 && ((nal[0] >> 1) & 0x1F) == 16) {
      *major = (static_cast<int>(nal[4]) << 8) |
               static_cast<int>(nal[5]);
      return 0;
    }
  }
  return 1;
}

static bool StreamsIdentical(const TestStream &a, const TestStream &b) {
  if (a.nals.size() != b.nals.size()) return false;
  for (size_t i = 0; i < a.nals.size(); i++) {
    if (a.nals[i].size() != b.nals[i].size()) return false;
    if (std::memcmp(a.nals[i].data(), b.nals[i].data(),
                    a.nals[i].size()) != 0) {
      return false;
    }
  }
  return true;
}

static int ReferenceFourVideos() {
  const char *names[4] = {
    "correlated", "anti_correlated", "single_plane", "unrelated"
  };
  uint64_t total_joint_leaves = 0;
  uint64_t total_independent_leaves = 0;
  int intra_nal_count = 0;
  int inter_nal_count = 0;

  for (int kind = 0; kind < 4; kind++) {
    std::vector<std::vector<Byte> > frames;
    MakeVideo(kind, &frames);
    uint64_t nonzero = 0;
    for (size_t t = 0; t < frames.size(); t++) {
      for (size_t i = 0; i < frames[t].size(); i++) {
        if (frames[t][i] != 0) ++nonzero;
      }
    }
    TASK_CHECK(nonzero > 20000);

    xvc::JointChromaResetStats();
    TestStream joint_stream;
    TASK_CHECK(EncodeVideo(frames, 1, true, &joint_stream) == 0);
    TASK_CHECK(DecodeVerify(joint_stream) == 0);
    const xvc::JointChromaStats &stats = xvc::JointChromaGetStats();
    total_joint_leaves += stats.decoder_modes[1];
    total_independent_leaves += stats.decoder_modes[0];

    int major = 0;
    TASK_CHECK(SegmentMajorVersion(joint_stream, &major) == 0);
    TASK_CHECK(major == 3);

    for (size_t i = 0; i < joint_stream.nals.size(); i++) {
      const int nal_type = (joint_stream.nals[i][0] >> 1) & 0x1F;
      if (nal_type == 0 || nal_type == 1) ++intra_nal_count;
      if (nal_type >= 2 && nal_type <= 5) ++inter_nal_count;
    }

    // Disabled tool: original 2.0 signaling and pixel-exact decode.
    TestStream off_stream;
    TASK_CHECK(EncodeVideo(frames, 0, true, &off_stream) == 0);
    TASK_CHECK(DecodeVerify(off_stream) == 0);
    int off_major = 0;
    TASK_CHECK(SegmentMajorVersion(off_stream, &off_major) == 0);
    TASK_CHECK(off_major == 2);

    // Enabling the tool must change the actual bitstream.
    TASK_CHECK(!StreamsIdentical(joint_stream, off_stream));

    std::printf("Reference %-16s nonzero=%llu nals=%zu "
                "decoded_leaves joint=%llu independent=%llu\n",
                names[kind],
                static_cast<unsigned long long>(nonzero),
                joint_stream.nals.size(),
                static_cast<unsigned long long>(stats.decoder_modes[1]),
                static_cast<unsigned long long>(stats.decoder_modes[0]));
  }

  // Across the four diverse real videos both leaf modes must occur in the
  // actual decoded bitstreams.
  TASK_CHECK(total_joint_leaves > 0);
  TASK_CHECK(total_independent_leaves > 0);
  TASK_CHECK(intra_nal_count > 0);
  TASK_CHECK(inter_nal_count > 0);

  // Disabled path must be byte identical whether the setter was called with
  // 0 or never called (parameters default already has the tool off).
  std::vector<std::vector<Byte> > frames0;
  MakeVideo(0, &frames0);
  TestStream off_explicit;
  TestStream off_default;
  TASK_CHECK(EncodeVideo(frames0, 0, true, &off_explicit) == 0);
  TASK_CHECK(EncodeVideo(frames0, 0, false, &off_default) == 0);
  TASK_CHECK(StreamsIdentical(off_explicit, off_default));

  std::printf("Reference totals: real chroma leaves joint=%llu "
              "independent=%llu intra_nals=%d inter_nals=%d\n",
              static_cast<unsigned long long>(total_joint_leaves),
              static_cast<unsigned long long>(total_independent_leaves),
              intra_nal_count, inter_nal_count);
  return 0;
}

// Public setter contract and explicit rejection of unsupported configs.
static int CheckRejectedConfig(const xvc_encoder_api *api,
                               xvc_encoder_parameters *p, int chroma,
                               unsigned input_bd, unsigned internal_bd,
                               int threads, xvc_enc_return_code expected) {
  p->width = 64;
  p->height = 64;
  p->chroma_format = static_cast<xvc_enc_chroma_format>(chroma);
  p->input_bitdepth = input_bd;
  p->internal_bitdepth = internal_bd;
  p->threads = threads;
  p->simd_mask = 0;
  TASK_CHECK(xvc_encoder_set_joint_chroma(p, 1) == XVC_ENC_OK);
  TASK_CHECK(api->parameters_check(p) == expected);
  xvc_encoder *e = api->encoder_create(p);
  TASK_CHECK(e == 0);  // creation must fail for rejected configuration
  TASK_CHECK(xvc_encoder_set_joint_chroma(p, 0) == XVC_ENC_OK);
  return 0;
}

static int CheckAcceptedConfig(const xvc_encoder_api *api,
                               xvc_encoder_parameters *p, int chroma,
                               unsigned bd) {
  p->width = 64;
  p->height = 64;
  p->chroma_format = static_cast<xvc_enc_chroma_format>(chroma);
  p->input_bitdepth = bd;
  p->internal_bitdepth = bd;
  p->threads = 0;
  p->simd_mask = 0;
  TASK_CHECK(xvc_encoder_set_joint_chroma(p, 1) == XVC_ENC_OK);
  TASK_CHECK(api->parameters_check(p) == XVC_ENC_OK);
  xvc_encoder *e = api->encoder_create(p);
  TASK_CHECK(e != 0);
  if (e) api->encoder_destroy(e);
  return 0;
}

static int ReferenceSetterAndConfigValidation() {
  const xvc_encoder_api *api = xvc_encoder_api_get();
  TASK_CHECK(api != 0);

  // Null parameter and out-of-range values are rejected.
  TASK_CHECK(xvc_encoder_set_joint_chroma(NULL, 1) ==
             XVC_ENC_INVALID_ARGUMENT);
  TASK_CHECK(xvc_encoder_set_joint_chroma(NULL, 0) ==
             XVC_ENC_INVALID_ARGUMENT);

  xvc_encoder_parameters *p = api->parameters_create();
  TASK_CHECK(p != 0);
  TASK_CHECK(api->parameters_set_default(p) == XVC_ENC_OK);
  TASK_CHECK(p->joint_chroma_enabled == 0);  // default off

  TASK_CHECK(xvc_encoder_set_joint_chroma(p, 2) ==
             XVC_ENC_INVALID_ARGUMENT);
  TASK_CHECK(p->joint_chroma_enabled == 0);  // rejected request leaves default
  TASK_CHECK(xvc_encoder_set_joint_chroma(p, 1) == XVC_ENC_OK);
  TASK_CHECK(p->joint_chroma_enabled == 1);
  // An invalid request must not modify the previously accepted value.
  TASK_CHECK(xvc_encoder_set_joint_chroma(p, 9) ==
             XVC_ENC_INVALID_ARGUMENT);
  TASK_CHECK(p->joint_chroma_enabled == 1);
  TASK_CHECK(xvc_encoder_set_joint_chroma(p, 0) == XVC_ENC_OK);
  TASK_CHECK(p->joint_chroma_enabled == 0);

  // 4:2:2 and monochrome are not supported by the joint tool.
  TASK_CHECK(CheckRejectedConfig(api, p, XVC_ENC_CHROMA_FORMAT_422, 8, 8, 0,
                                 XVC_ENC_UNSUPPORTED_CHROMA_FORMAT) == 0);
  TASK_CHECK(CheckRejectedConfig(api, p, XVC_ENC_CHROMA_FORMAT_MONOCHROME,
                                 8, 8, 0,
                                 XVC_ENC_UNSUPPORTED_CHROMA_FORMAT) == 0);
  // Bit depths other than 8/10 are rejected.
  TASK_CHECK(CheckRejectedConfig(api, p, XVC_ENC_CHROMA_FORMAT_420, 12, 12, 0,
                                 XVC_ENC_BITDEPTH_OUT_OF_RANGE) == 0);
  TASK_CHECK(CheckRejectedConfig(api, p, XVC_ENC_CHROMA_FORMAT_420, 8, 12, 0,
                                 XVC_ENC_BITDEPTH_OUT_OF_RANGE) == 0);
  // Multi-threaded encoder path is not part of the supported scope.
  TASK_CHECK(CheckRejectedConfig(api, p, XVC_ENC_CHROMA_FORMAT_420, 8, 8, 2,
                                 XVC_ENC_INVALID_PARAMETER) == 0);

  // The supported configurations pass check and can be created.
  TASK_CHECK(CheckAcceptedConfig(api, p, XVC_ENC_CHROMA_FORMAT_420, 8) == 0);
  TASK_CHECK(CheckAcceptedConfig(api, p, XVC_ENC_CHROMA_FORMAT_420, 10) == 0);
  TASK_CHECK(CheckAcceptedConfig(api, p, XVC_ENC_CHROMA_FORMAT_444, 8) == 0);
  TASK_CHECK(CheckAcceptedConfig(api, p, XVC_ENC_CHROMA_FORMAT_444, 10) == 0);

  // With the tool off the configurations outside the joint scope remain
  // ordinary valid baseline parameters.
  TASK_CHECK(xvc_encoder_set_joint_chroma(p, 0) == XVC_ENC_OK);
  p->chroma_format = XVC_ENC_CHROMA_FORMAT_422;
  p->input_bitdepth = 8;
  p->internal_bitdepth = 8;
  p->threads = 0;
  TASK_CHECK(api->parameters_check(p) == XVC_ENC_OK);

  api->parameters_destroy(p);
  std::printf("Reference setter/config validation complete\n");
  return 0;
}

}  // namespace

const struct task_case task_cases[] = {
  { "Arithmetic", "integer_lifting_core", &ArithmeticIntegerCore },
  { "Arithmetic", "zero_cbf_cross_contribution_clip",
    &ArithmeticZeroCbfCrossAndClip },
  { "Decision", "fixed_leaf_two_candidate_decision",
    &DecisionFixedLeafBlock },
  { "Reference", "four_chroma_videos_ipb", &ReferenceFourVideos },
  { "Reference", "setter_and_config_validation",
    &ReferenceSetterAndConfigValidation },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
