// Bilateral refinement registered task cases.
//
// Uses task_support/check.h (task_cases / TASK_CHECK) and the production
// bilateral_refine selector plus the real codec public API and read-only
// white-box observation points. It never replaces the production decoder.

#include "check.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <climits>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <array>
#include <memory>
#include <random>
#include <algorithm>

#include "xvc_common_lib/bilateral_refine.h"
#include "xvc_common_lib/bilateral_refine_internal.h"
#include "xvc_common_lib/common.h"
#include "xvc_common_lib/cu_types.h"
#include "xvc_common_lib/coding_unit.h"
#include "xvc_common_lib/picture_data.h"
#include "xvc_common_lib/quantize.h"
#include "xvc_common_lib/yuv_pic.h"
#include "xvc_common_lib/sample_buffer.h"
#include "xvc_common_lib/inter_prediction.h"
#include "xvc_dec_lib/segment_header_reader.h"

namespace {

constexpr int kBS = 8;

// ---------------------------------------------------------------------------
// Small scalar reference for the selector SAD and tie order.
// ---------------------------------------------------------------------------
struct ScalarChoice { int dx; int dy; uint64_t sad; };

uint64_t ScalarSadBlock(const uint16_t* a, const uint16_t* b, int stride,
                        int w, int h) {
  uint64_t sad = 0;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      int d = static_cast<int>(a[y * stride + x]) -
              static_cast<int>(b[y * stride + x]);
      sad += static_cast<uint64_t>(std::abs(d));
    }
  }
  return sad;
}

ScalarChoice ScalarSelect(const uint16_t* const l0[9],
                          const uint16_t* const l1[9],
                          int stride, int w, int h) {
  ScalarChoice best{ 0, 0, UINT64_MAX };
  int best_rank = INT_MAX;
  auto rank = [](int dx, int dy) {
    if (dx == 0 && dy == 0) return -1;
    return (dy + 2) * 3 + (dx + 1);
  };
  for (int k = 0; k < 9; ++k) {
    int dy = k / 3 - 1, dx = k % 3 - 1;
    uint64_t sad = ScalarSadBlock(l0[k], l1[k], stride, w, h);
    int r = rank(dx, dy);
    if (sad < best.sad || (sad == best.sad && r < best_rank)) {
      best = { dx, dy, sad }; best_rank = r;
    }
  }
  return best;
}

// Build nine synthetic candidate pairs with per-candidate deterministic data.
struct NineBlocks {
  std::array<std::array<uint16_t, 64>, 9> a{};
  std::array<std::array<uint16_t, 64>, 9> b{};
  const uint16_t* pa[9];
  const uint16_t* pb[9];
  NineBlocks() {
    for (int k = 0; k < 9; ++k) {
      pa[k] = a[k].data(); pb[k] = b[k].data();
      for (int j = 0; j < 64; ++j) {
        a[k][j] = static_cast<uint16_t>(100 + ((j * 7 + k * 13) % 150));
        b[k][j] = static_cast<uint16_t>(a[k][j] + 1);
      }
    }
  }
};

int case_matching_nine_sad() {
  NineBlocks nb;
  // Make candidate 2 ((dx=+1,dy=-1)) exact -> unique zero SAD winner.
  for (int j = 0; j < 64; ++j) nb.b[2][j] = nb.a[2][j];
  xvc::BilateralOffset got =
    xvc::SelectBilateralOffset(nb.pa, nb.pb, kBS, kBS, kBS);
  ScalarChoice ref = ScalarSelect(nb.pa, nb.pb, kBS, kBS, kBS);
  TASK_CHECK(got.dx == ref.dx && got.dy == ref.dy && got.sad == ref.sad);
  TASK_CHECK(got.dx == 1 && got.dy == -1 && got.sad == 0);
  // Independent scalar SAD of the winning candidate.
  TASK_CHECK(got.sad == ScalarSadBlock(nb.pa[2], nb.pb[2], kBS, kBS, kBS));

  // All pairs identical: every SAD zero -> zero displacement wins.
  for (int k = 0; k < 9; ++k)
    for (int j = 0; j < 64; ++j) nb.b[k][j] = nb.a[k][j];
  got = xvc::SelectBilateralOffset(nb.pa, nb.pb, kBS, kBS, kBS);
  TASK_CHECK(got.dx == 0 && got.dy == 0 && got.sad == 0);

  // Edge sized 8x5 block, candidate 6 ((dx=-1,dy=+1)) exact.
  for (int k = 0; k < 9; ++k)
    for (int j = 0; j < 64; ++j) {
      nb.a[k][j] = static_cast<uint16_t>(40 + ((j * 3 + k * 11) % 200));
      nb.b[k][j] = static_cast<uint16_t>(nb.a[k][j] + 5);
    }
  for (int y = 0; y < 5; ++y)
    for (int x = 0; x < 8; ++x) nb.b[6][y * 8 + x] = nb.a[6][y * 8 + x];
  got = xvc::SelectBilateralOffset(nb.pa, nb.pb, kBS, 8, 5);
  ref = ScalarSelect(nb.pa, nb.pb, kBS, 8, 5);
  TASK_CHECK(got.dx == ref.dx && got.dy == ref.dy && got.sad == ref.sad);
  TASK_CHECK(got.dx == -1 && got.dy == 1 && got.sad == 0);
  return 0;
}

int case_matching_tie_order() {
  NineBlocks nb;
  // Force a three-way SAD tie at the minimum between zero (k4) and k0/k8 by
  // making every candidate pair identical for the sampled region: all SAD 0
  // -> zero must win even though k0 sorts first in index order.
  for (int k = 0; k < 9; ++k)
    for (int j = 0; j < 64; ++j) nb.b[k][j] = nb.a[k][j];
  xvc::BilateralOffset g =
    xvc::SelectBilateralOffset(nb.pa, nb.pb, 8, 8, 8);
  TASK_CHECK(g.dx == 0 && g.dy == 0 && g.sad == 0);

  // Tie between k0 (dx=-1,dy=-1) and k2 (dx=+1,dy=-1): same dy, dx asc -> k0.
  for (int k = 0; k < 9; ++k)
    for (int j = 0; j < 64; ++j) nb.b[k][j] = static_cast<uint16_t>(nb.a[k][j] + 9);
  for (int j = 0; j < 64; ++j) { nb.b[0][j] = nb.a[0][j]; nb.b[2][j] = nb.a[2][j]; }
  g = xvc::SelectBilateralOffset(nb.pa, nb.pb, 8, 8, 8);
  TASK_CHECK(g.dx == -1 && g.dy == -1 && g.sad == 0);

  // Tie between k0 (dy=-1) and k6 (dy=+1): dy asc -> k0.
  for (int k = 0; k < 9; ++k)
    for (int j = 0; j < 64; ++j) nb.b[k][j] = static_cast<uint16_t>(nb.a[k][j] + 9);
  for (int j = 0; j < 64; ++j) { nb.b[0][j] = nb.a[0][j]; nb.b[6][j] = nb.a[6][j]; }
  g = xvc::SelectBilateralOffset(nb.pa, nb.pb, 8, 8, 8);
  TASK_CHECK(g.dx == -1 && g.dy == -1 && g.sad == 0);

  // Fixed consumer style case: k6 has a single differing sample -> sad 1.
  for (int k = 0; k < 9; ++k)
    for (int j = 0; j < 64; ++j) nb.b[k][j] = static_cast<uint16_t>(nb.a[k][j] + 3);
  nb.b[6][0] = static_cast<uint16_t>(nb.a[6][0] + 1);
  for (int j = 1; j < 64; ++j) nb.b[6][j] = nb.a[6][j];
  g = xvc::SelectBilateralOffset(nb.pa, nb.pb, 8, 8, 8);
  TASK_CHECK(g.dx == -1 && g.dy == 1 && g.sad == 1);
  return 0;
}

// (The round-before-average discriminator is a white-box engine case defined
// after EngineEnv below: case_matching_round_average_discriminator.)

// ---------------------------------------------------------------------------
// White-box engine harness: real InterPrediction + real YuvPicture refs and a
// real CodingUnit/PictureData, with the read-only BilateralCuReport hook.
// ---------------------------------------------------------------------------
struct EngineEnv {
  std::shared_ptr<xvc::YuvPicture> pic0;
  std::shared_ptr<xvc::YuvPicture> pic1;
  xvc::YuvPicture rec;
  xvc::PictureData pd;
  xvc::SegmentHeader sh;
  xvc::Qp qp;
  xvc::InterPrediction::SimdFunc simd;
  explicit EngineEnv(xvc::ChromaFormat cf, int bd, int W, int H)
    : pic0(std::make_shared<xvc::YuvPicture>(cf, W, H, bd, true, 0, 0)),
      pic1(std::make_shared<xvc::YuvPicture>(cf, W, H, bd, true, 0, 0)),
      rec(cf, W, H, bd, true, 0, 0), pd(cf, W, H, bd),
      qp(27, cf, bd, 1.0) {
    sh.max_binary_split_depth = 2;
    sh.chroma_qp_offset_table = 1;
    pd.Init(sh, qp, false);
    pd.SetPoc(2);
    pd.GetRefPicLists()->SetRefPic(xvc::RefPicList::kL0, 0, 0, nullptr, pic0, nullptr);
    pd.GetRefPicLists()->SetRefPic(xvc::RefPicList::kL1, 0, 4, nullptr, pic1, nullptr);
  }
  void fillRandom(uint32_t seed) {
    std::mt19937 rng(seed);
    int bd = pic0->GetBitdepth(), maxv = (1 << bd) - 1;
    xvc::ChromaFormat cf = pic0->GetChromaFormat();
    for (int c = 0; c < 3; ++c) {
      int cw = c == 0 ? pic0->GetWidth(xvc::kY)
                      : (cf == xvc::ChromaFormat::k444 ? pic0->GetWidth(xvc::kU)
                                                       : pic0->GetWidth(xvc::kU));
      int ch = c == 0 ? pic0->GetHeight(xvc::kY) : pic0->GetHeight(xvc::kU);
      for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x) {
          pic0->GetSamplePtr(static_cast<xvc::YuvComponent>(c), x, y)[0] =
            static_cast<xvc::Sample>(rng() % static_cast<uint32_t>(maxv + 1));
          pic1->GetSamplePtr(static_cast<xvc::YuvComponent>(c), x, y)[0] =
            static_cast<xvc::Sample>(rng() % static_cast<uint32_t>(maxv + 1));
        }
    }
    pic0->PadBorder(); pic1->PadBorder();
  }
  std::unique_ptr<xvc::CodingUnit> makeCu(
      int x, int y, int w, int h,
      const xvc::MotionVector& mv0, const xvc::MotionVector& mv1) {
    std::unique_ptr<xvc::CodingUnit> cu(
      new xvc::CodingUnit(&pd, nullptr, xvc::CuTree::Primary, 0, x, y, w, h));
    cu->SetPredMode(xvc::PredictionMode::kInter);
    cu->SetInterDir(xvc::InterDir::kBi);
    cu->SetRefIdx(0, xvc::RefPicList::kL0);
    cu->SetRefIdx(0, xvc::RefPicList::kL1);
    cu->SetMv(mv0, xvc::RefPicList::kL0);
    cu->SetMv(mv1, xvc::RefPicList::kL1);
    return cu;
  }
};

// Production-vs-production equivalence: the bilateral final output for each
// reported cell must equal the ordinary (refinement disabled) bi path run on
// a cell CU with the selected shifted MVs. This validates chroma conversion,
// origins, strides and the internal AddAvg path without a hand-ported filter.
int case_chroma_samples_420_444() {
  int checked = 0;
  for (int variant = 0; variant < 4; ++variant) {
    xvc::ChromaFormat cf = (variant % 2 == 0) ? xvc::ChromaFormat::k420
                                              : xvc::ChromaFormat::k444;
    int bd = (variant < 2) ? 8 : 10;
    int shx = cf == xvc::ChromaFormat::k444 ? 0 : 1;
    int shy = shx;
    EngineEnv env(cf, bd, 64, 64);
    env.fillRandom(1000 + variant);
    int cuX = 16, cuY = 16, cuW = 16, cuH = 16;
    std::mt19937 rng(500 + variant);
    xvc::MotionVector mv0(16 * (2 + rng() % 4) + (rng() % 16),
                          16 * (2 + rng() % 4) + (rng() % 16));
    xvc::MotionVector mv1(16 * (2 + rng() % 4) + (rng() % 16),
                          16 * (2 + rng() % 4) + (rng() % 16));
    auto cu = env.makeCu(cuX, cuY, cuW, cuH, mv0, mv1);
    xvc::InterPrediction ipBil(env.simd, env.rec, bd);
    ipBil.SetBilateralRefinement(true);
    xvc::BilateralCuReport rep;
    ipBil.SetBilateralReport(&rep);
    xvc::SampleBufferStorage py(cuW, cuH);
    ipBil.MotionCompensation(*cu, xvc::kY, &py);
    xvc::SampleBufferStorage pu(cuW >> shx, cuH >> shy);
    xvc::SampleBufferStorage pv(cuW >> shx, cuH >> shy);
    ipBil.MotionCompensation(*cu, xvc::kU, &pu);
    ipBil.MotionCompensation(*cu, xvc::kV, &pv);
    TASK_CHECK(rep.num_subblocks == 4);

    xvc::InterPrediction ipPlain(env.simd, env.rec, bd);
    for (int ci = 0; ci < rep.num_subblocks; ++ci) {
      const auto& d = rep.subblocks[ci];
      xvc::MotionVector m0(mv0.x + d.dx * 16, mv0.y + d.dy * 16);
      xvc::MotionVector m1(mv1.x - d.dx * 16, mv1.y - d.dy * 16);
      // Luma cell reference via ordinary production bi path.
      {
        auto cc = env.makeCu(cuX + d.pos_x, cuY + d.pos_y,
                             d.width, d.height, m0, m1);
        xvc::SampleBufferStorage ref(d.width, d.height);
        ipPlain.MotionCompensation(*cc, xvc::kY, &ref);
        for (int y = 0; y < d.height; ++y)
          for (int x = 0; x < d.width; ++x) {
            uint16_t a = ref.GetDataPtr()[y * ref.GetStride() + x];
            uint16_t b = py.GetDataPtr()[(d.pos_y + y) * py.GetStride() +
                                         (d.pos_x + x)];
            TASK_CHECK(a == b); ++checked;
          }
      }
      // Chroma U/V share the luma displacement via existing sampling rules.
      int ox = d.pos_x >> shx, oy = d.pos_y >> shy;
      int bw = d.width >> shx, bh = d.height >> shy;
      if (bw > 0 && bh > 0) {
        auto cc = env.makeCu(cuX + d.pos_x, cuY + d.pos_y,
                             d.width, d.height, m0, m1);
        for (int comp = 1; comp <= 2; ++comp) {
          xvc::SampleBufferStorage ref(bw, bh);
          ipPlain.MotionCompensation(*cc, static_cast<xvc::YuvComponent>(comp),
                                     &ref);
          xvc::SampleBuffer& dst = (comp == 1) ? pu : pv;
          for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
              uint16_t a = ref.GetDataPtr()[y * ref.GetStride() + x];
              uint16_t b = dst.GetDataPtr()[(oy + y) * dst.GetStride() +
                                            (ox + x)];
              TASK_CHECK(a == b); ++checked;
            }
        }
      }
    }
  }
  TASK_CHECK(checked > 1000);
  return 0;
}

// Crafted integer-motion multi-subblock case: at least two 8x8 cells select
// different nonzero directions, and every final sample matches the exact
// integer internal-precision average expectation. Also covers negative
// displacements and edge border extension (CU near picture border).
int case_chroma_multi_direction() {
  const int W = 64, H = 64, bd = 8;
  EngineEnv env(xvc::ChromaFormat::k420, bd, W, H);
  std::mt19937 rng(77);
  std::vector<uint16_t> l0(W * H), l1(W * H);
  for (int i = 0; i < W * H; ++i) { l0[i] = rng() % 256; l1[i] = rng() % 256; }
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      env.pic0->GetSamplePtr(xvc::kY, x, y)[0] = l0[y * W + x];
      env.pic1->GetSamplePtr(xvc::kY, x, y)[0] = l1[y * W + x];
    }
  for (int c = 1; c < 3; ++c)
    for (int y = 0; y < H / 2; ++y)
      for (int x = 0; x < W / 2; ++x) {
        env.pic0->GetSamplePtr(static_cast<xvc::YuvComponent>(c), x, y)[0] = 128;
        env.pic1->GetSamplePtr(static_cast<xvc::YuvComponent>(c), x, y)[0] = 128;
      }
  env.pic0->PadBorder(); env.pic1->PadBorder();

  // CU sits at (8,8) size 16 -> four 8x8 cells, with room around for taps.
  int cuX = 8, cuY = 8, cuW = 16, cuH = 16;
  xvc::MotionVector mv0(2 * 16, 3 * 16);
  xvc::MotionVector mv1(-1 * 16, 2 * 16);
  auto cu = env.makeCu(cuX, cuY, cuW, cuH, mv0, mv1);
  xvc::InterPrediction ip(env.simd, env.rec, bd);
  ip.SetBilateralRefinement(true);
  xvc::BilateralCuReport rep;
  ip.SetBilateralReport(&rep);
  xvc::SampleBufferStorage pred(cuW, cuH);
  ip.MotionCompensation(*cu, xvc::kY, &pred);
  TASK_CHECK(rep.num_subblocks == 4);

  std::vector<std::pair<int, int>> dirs;
  bool has_nonzero = false;
  for (int i = 0; i < rep.num_subblocks; ++i) {
    const auto& d = rep.subblocks[i];
    dirs.emplace_back(d.dx, d.dy);
    if (d.dx != 0 || d.dy != 0) has_nonzero = true;
    // Exact integer expectation (frac=0 -> copy + internal AddAvg).
    auto avg = [](int s0, int s1) {
      int v = (((s0 << 6) - 8192) + ((s1 << 6) - 8192) + (64 + 2 * 8192)) >> 7;
      return static_cast<uint16_t>(std::max(0, std::min(255, v)));
    };
    int m0x = 2 + d.dx, m0y = 3 + d.dy;
    int m1x = -1 - d.dx, m1y = 2 - d.dy;
    for (int y = 0; y < 8; ++y)
      for (int x = 0; x < 8; ++x) {
        int rx0 = cuX + d.pos_x + m0x + x, ry0 = cuY + d.pos_y + m0y + y;
        int rx1 = cuX + d.pos_x + m1x + x, ry1 = cuY + d.pos_y + m1y + y;
        rx0 = std::max(0, std::min(W - 1, rx0)); ry0 = std::max(0, std::min(H - 1, ry0));
        rx1 = std::max(0, std::min(W - 1, rx1)); ry1 = std::max(0, std::min(H - 1, ry1));
        uint16_t exp = avg(l0[ry0 * W + rx0], l1[ry1 * W + rx1]);
        uint16_t got = pred.GetDataPtr()[(d.pos_y + y) * pred.GetStride() +
                                        (d.pos_x + x)];
        TASK_CHECK(exp == got);
      }
  }
  TASK_CHECK(has_nonzero);
  // At least two cells must pick different direction vectors.
  std::sort(dirs.begin(), dirs.end());
  bool different = false;
  for (size_t i = 1; i < dirs.size(); ++i)
    if (dirs[i] != dirs[0]) different = true;
  TASK_CHECK(different);

  // Border extension: a CU touching the picture edge with a negative shift
  // must still produce samples via the replicated reference border.
  EngineEnv edge(xvc::ChromaFormat::k420, bd, 32, 32);
  std::mt19937 rng2(5);
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 32; ++x) {
      edge.pic0->GetSamplePtr(xvc::kY, x, y)[0] = rng2() % 256;
      edge.pic1->GetSamplePtr(xvc::kY, x, y)[0] = rng2() % 256;
    }
  edge.pic0->PadBorder(); edge.pic1->PadBorder();
  xvc::MotionVector emv0(0, 0), emv1(0, 0);
  auto ecu = edge.makeCu(0, 0, 8, 8, emv0, emv1);
  xvc::InterPrediction eip(edge.simd, edge.rec, bd);
  eip.SetBilateralRefinement(true);
  xvc::BilateralCuReport erep; eip.SetBilateralReport(&erep);
  xvc::SampleBufferStorage ep(8, 8);
  eip.MotionCompensation(*ecu, xvc::kY, &ep);
  TASK_CHECK(erep.num_subblocks == 1);
  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 8; ++x)
      TASK_CHECK(ep.GetDataPtr()[y * ep.GetStride() + x] <= 255);
  return 0;
}

// Eligibility bypasses: unequal POC distances, same-POC refs, affine and LIC
// must leave the ordinary prediction path (report stays empty / output equals
// the refinement-disabled path).
int case_chroma_bypass_conditions() {
  int checks = 0;
  // Unequal distances: current POC 1 between 0 and 4.
  {
    EngineEnv env(xvc::ChromaFormat::k420, 8, 48, 48);
    env.fillRandom(11);
    env.pd.SetPoc(1);
    xvc::MotionVector mv(0, 0);
    auto cu = env.makeCu(8, 8, 8, 8, mv, mv);
    xvc::InterPrediction ip(env.simd, env.rec, 8);
    ip.SetBilateralRefinement(true);
    xvc::BilateralCuReport rep; ip.SetBilateralReport(&rep);
    xvc::SampleBufferStorage dst(8, 8);
    ip.MotionCompensation(*cu, xvc::kY, &dst);
    TASK_CHECK(rep.num_subblocks == 0); ++checks;
  }
  // Same POC on both lists.
  {
    EngineEnv env(xvc::ChromaFormat::k420, 8, 48, 48);
    env.fillRandom(12);
    env.pd.GetRefPicLists()->SetRefPic(xvc::RefPicList::kL1, 0, 0, nullptr,
                                       env.pic1, nullptr);
    xvc::MotionVector mv(0, 0);
    auto cu = env.makeCu(8, 8, 8, 8, mv, mv);
    xvc::InterPrediction ip(env.simd, env.rec, 8);
    ip.SetBilateralRefinement(true);
    xvc::BilateralCuReport rep; ip.SetBilateralReport(&rep);
    xvc::SampleBufferStorage dst(8, 8);
    ip.MotionCompensation(*cu, xvc::kY, &dst);
    TASK_CHECK(rep.num_subblocks == 0); ++checks;
  }
  // Affine CU: refinement must be bypassed.
  {
    EngineEnv env(xvc::ChromaFormat::k420, 8, 48, 48);
    env.fillRandom(13);
    xvc::MotionVector mv(0, 0);
    auto cu = env.makeCu(8, 8, 16, 16, mv, mv);
    cu->SetUseAffine(true);
    xvc::InterPrediction ipBil(env.simd, env.rec, 8);
    ipBil.SetBilateralRefinement(true);
    xvc::BilateralCuReport rep; ipBil.SetBilateralReport(&rep);
    xvc::SampleBufferStorage a(16, 16);
    ipBil.MotionCompensation(*cu, xvc::kY, &a);
    xvc::InterPrediction ipPlain(env.simd, env.rec, 8);
    xvc::SampleBufferStorage b(16, 16);
    ipPlain.MotionCompensation(*cu, xvc::kY, &b);
    TASK_CHECK(rep.num_subblocks == 0);
    for (int y = 0; y < 16; ++y)
      for (int x = 0; x < 16; ++x) {
        TASK_CHECK(a.GetDataPtr()[y * a.GetStride() + x] ==
                   b.GetDataPtr()[y * b.GetStride() + x]);
        ++checks;
      }
  }
  // LIC CU: refinement must be bypassed (ordinary LIC bi path).
  {
    EngineEnv env(xvc::ChromaFormat::k420, 8, 48, 48);
    env.fillRandom(14);
    env.pd.SetUseLocalIlluminationCompensation(true);
    xvc::MotionVector mv(0, 0);
    auto cu = env.makeCu(8, 8, 16, 16, mv, mv);
    cu->SetUseLic(true);
    xvc::InterPrediction ipBil(env.simd, env.rec, 8);
    ipBil.SetBilateralRefinement(true);
    xvc::BilateralCuReport rep; ipBil.SetBilateralReport(&rep);
    xvc::SampleBufferStorage a(16, 16);
    ipBil.MotionCompensation(*cu, xvc::kY, &a);
    TASK_CHECK(rep.num_subblocks == 0); ++checks;
  }
  TASK_CHECK(checks >= 4);
  return 0;
}

// Discriminator for the forbidden implementation that averages the already
// rounded SAD candidate buffers instead of re-running the internal-precision
// bi interpolation + AddAvgBi. On fractional motion the two results differ.
int case_matching_round_average_discriminator() {
  bool observed_difference = false;
  int engine_matches_plain = 0;
  for (int variant = 0; variant < 3; ++variant) {
    EngineEnv env(xvc::ChromaFormat::k420, 8, 64, 64);
    env.fillRandom(300 + variant);
    int cuX = 16, cuY = 16, cuW = 16, cuH = 16;
    std::mt19937 rng(400 + variant);
    xvc::MotionVector mv0(16 * (2 + rng() % 4) + (rng() % 16),
                          16 * (2 + rng() % 4) + (rng() % 16));
    xvc::MotionVector mv1(16 * (2 + rng() % 4) + (rng() % 16),
                          16 * (2 + rng() % 4) + (rng() % 16));
    auto cu = env.makeCu(cuX, cuY, cuW, cuH, mv0, mv1);
    xvc::InterPrediction ipBil(env.simd, env.rec, 8);
    ipBil.SetBilateralRefinement(true);
    xvc::BilateralCuReport rep;
    ipBil.SetBilateralReport(&rep);
    xvc::SampleBufferStorage pred(cuW, cuH);
    ipBil.MotionCompensation(*cu, xvc::kY, &pred);
    xvc::InterPrediction ipPlain(env.simd, env.rec, 8);
    xvc::InterPrediction ipRounded(env.simd, env.rec, 8);
    for (int ci = 0; ci < rep.num_subblocks; ++ci) {
      const auto& d = rep.subblocks[ci];
      xvc::MotionVector m0(mv0.x + d.dx * 16, mv0.y + d.dy * 16);
      xvc::MotionVector m1(mv1.x - d.dx * 16, mv1.y - d.dy * 16);
      auto cc = env.makeCu(cuX + d.pos_x, cuY + d.pos_y,
                           d.width, d.height, m0, m1);
      // Correct path: ordinary internal-precision bi prediction.
      xvc::SampleBufferStorage correct(d.width, d.height);
      ipPlain.MotionCompensation(*cc, xvc::kY, &correct);
      // Wrong path ingredients: the rounded uni SAD candidate blocks for the
      // chosen displacement, naively averaged after rounding.
      xvc::SampleBufferStorage r0(d.width, d.height);
      xvc::SampleBufferStorage r1(d.width, d.height);
      ipRounded.MotionCompensationMv(*cc, xvc::kY, *env.pic0, m0, false, &r0);
      ipRounded.MotionCompensationMv(*cc, xvc::kY, *env.pic1, m1, false, &r1);
      for (int y = 0; y < d.height; ++y)
        for (int x = 0; x < d.width; ++x) {
          uint16_t c = correct.GetDataPtr()[y * correct.GetStride() + x];
          uint16_t g = pred.GetDataPtr()[(d.pos_y + y) * pred.GetStride() +
                                        (d.pos_x + x)];
          TASK_CHECK(c == g);
          ++engine_matches_plain;
          uint16_t a = r0.GetDataPtr()[y * r0.GetStride() + x];
          uint16_t b = r1.GetDataPtr()[y * r1.GetStride() + x];
          int wrong = (static_cast<int>(a) + static_cast<int>(b) + 1) >> 1;
          wrong = std::max(0, std::min(255, wrong));
          if (g != static_cast<uint16_t>(wrong)) observed_difference = true;
        }
    }
  }
  TASK_CHECK(engine_matches_plain > 100);
  TASK_CHECK(observed_difference);
  return 0;
}

// Base motion vectors must never be overwritten by the subblock results.
int case_rdo_base_mv_untouched() {
  EngineEnv env(xvc::ChromaFormat::k420, 8, 64, 64);
  env.fillRandom(21);
  xvc::MotionVector mv0(3 * 16 + 7, -2 * 16 + 3);
  xvc::MotionVector mv1(-1 * 16 + 11, 4 * 16 + 5);
  auto cu = env.makeCu(16, 16, 16, 16, mv0, mv1);
  xvc::MotionVector snap0[4], snap1[4];
  for (int c = 0; c < 4; ++c) {
    snap0[c] = cu->GetMv(xvc::RefPicList::kL0, static_cast<xvc::MvCorner>(c));
    snap1[c] = cu->GetMv(xvc::RefPicList::kL1, static_cast<xvc::MvCorner>(c));
  }
  xvc::InterPrediction ip(env.simd, env.rec, 8);
  ip.SetBilateralRefinement(true);
  xvc::BilateralCuReport rep; ip.SetBilateralReport(&rep);
  xvc::SampleBufferStorage dst(16, 16);
  ip.MotionCompensation(*cu, xvc::kY, &dst);
  ip.MotionCompensation(*cu, xvc::kU, &dst);
  ip.MotionCompensation(*cu, xvc::kV, &dst);
  for (int c = 0; c < 4; ++c) {
    TASK_CHECK(cu->GetMv(xvc::RefPicList::kL0, static_cast<xvc::MvCorner>(c)) ==
              snap0[c]);
    TASK_CHECK(cu->GetMv(xvc::RefPicList::kL1, static_cast<xvc::MvCorner>(c)) ==
              snap1[c]);
  }
  xvc_bilateral_stats st{};
  // Observation must stay read-only and report zero base changes by design.
  ip.ObserveBilateralCu(*cu, &st);
  TASK_CHECK(st.base_mv_changes == 0);
  TASK_CHECK(st.eligible_blocks == 1);
  TASK_CHECK(st.refined_blocks == 4);
  return 0;
}

// ---------------------------------------------------------------------------
// Real codec nine-frame deterministic chain (public API only).
// ---------------------------------------------------------------------------
static std::vector<uint8_t> ReadFile(const std::string& path) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return {};
  std::vector<uint8_t> d;
  std::fseek(f, 0, SEEK_END);
  long n = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  if (n > 0) {
    d.resize(static_cast<size_t>(n));
    if (std::fread(d.data(), 1, d.size(), f) != d.size()) {
      std::fclose(f);
      return {};
    }
  }
  std::fclose(f);
  return d;
}

static std::string FindTaskFile(const std::string& name) {
  std::vector<std::string> candidates = {
    name,
    "task_support/" + name,
    "../task_support/" + name,
    "../../task_support/" + name,
  };
  for (const std::string& p : candidates) {
    FILE* f = std::fopen(p.c_str(), "rb");
    if (f) { std::fclose(f); return p; }
  }
  return name;
}

int case_rdo_chain_nine_frames() {
  const auto* e = xvc_encoder_api_get();
  const auto* d = xvc_decoder_api_get();
  xvc_encoder_parameters* ep = e->parameters_create();
  TASK_CHECK(ep != nullptr);
  TASK_CHECK(e->parameters_set_default(ep) == XVC_ENC_OK);
  TASK_CHECK(ep->bilateral_refine == 0);
  ep->width = 64; ep->height = 64;
  ep->input_bitdepth = 8; ep->internal_bitdepth = 8;
  ep->sub_gop_length = 4; ep->max_keypic_distance = 64;
  ep->threads = 0; ep->simd_mask = 0; ep->qp = 27; ep->speed_mode = 2;
  ep->bilateral_refine = 1;
  TASK_CHECK(e->parameters_check(ep) == XVC_ENC_OK);
  xvc_encoder* enc = e->encoder_create(ep);
  TASK_CHECK(enc != nullptr);
  xvc_enc_pic_buffer* rec = e->picture_create(enc);
  TASK_CHECK(rec != nullptr);

  std::vector<std::vector<uint8_t>> nals;
  std::vector<std::vector<uint8_t>> recon;
  std::vector<uint8_t> in(6144);
  for (int f = 0; f < 9; ++f) {
    for (int y = 0; y < 64; ++y)
      for (int x = 0; x < 64; ++x) {
        int xx = (x + ((y / 16) % 2 ? f * 2 : -f * 2) + 128) % 64;
        in[y * 64 + x] = static_cast<uint8_t>(
          24 + ((xx * 17 + y * 29 + (xx * y) % 37 + ((f + x / 8) % 3) * 7) % 208));
      }
    for (int i = 4096; i < 6144; ++i)
      in[i] = static_cast<uint8_t>(64 + (i * 7 + i / 32 + f * 3) % 128);
    xvc_enc_nal_unit* out = nullptr; int n = 0;
    TASK_CHECK(e->encoder_encode(enc, in.data(), &out, &n, rec) == XVC_ENC_OK);
    for (int j = 0; j < n; ++j) {
      TASK_CHECK(out[j].size > 0);
      nals.emplace_back(out[j].bytes, out[j].bytes + out[j].size);
    }
    if (rec->size == 6144)
      recon.emplace_back(rec->pic, rec->pic + rec->size);
  }
  for (int k = 0; k < 20; ++k) {
    xvc_enc_nal_unit* out = nullptr; int n = 0;
    auto r = e->encoder_flush(enc, &out, &n, rec);
    for (int j = 0; j < n; ++j) {
      TASK_CHECK(out[j].size > 0);
      nals.emplace_back(out[j].bytes, out[j].bytes + out[j].size);
    }
    if (rec->size == 6144)
      recon.emplace_back(rec->pic, rec->pic + rec->size);
    if (r == XVC_ENC_NO_MORE_OUTPUT) break;
    TASK_CHECK(r == XVC_ENC_OK);
    TASK_CHECK(k < 19);
  }
  TASK_CHECK(nals.size() >= 9);
  TASK_CHECK(nals[0].size() >= 8);
  unsigned major = (static_cast<unsigned>(nals[0][4]) << 8) | nals[0][5];
  TASK_CHECK(major > 2);

  xvc_decoder_parameters* dp = d->parameters_create();
  TASK_CHECK(d->parameters_set_default(dp) == XVC_DEC_OK);
  dp->threads = 0; dp->simd_mask = 0; dp->output_bitdepth = 8;
  xvc_decoder* dec = d->decoder_create(dp);
  TASK_CHECK(dec != nullptr);
  xvc_decoded_picture* pic = d->picture_create(dec);
  TASK_CHECK(pic != nullptr);
  std::vector<uint8_t> decoded;
  unsigned frames = 0;
  auto drain = [&]() {
    while (d->decoder_get_picture(dec, pic) == XVC_DEC_OK) {
      TASK_CHECK(pic->stats.poc == frames);
      TASK_CHECK(pic->stats.width == 64 && pic->stats.height == 64);
      TASK_CHECK(pic->stats.bitdepth == 8);
      for (int c = 0; c < 3; ++c) {
        int w = c == 0 ? 64 : 32, h = c == 0 ? 64 : 32;
        for (int y = 0; y < h; ++y)
          for (int x = 0; x < w; ++x)
            decoded.push_back(static_cast<uint8_t>(
              pic->planes[c][y * pic->stride[c] + x]));
      }
      ++frames;
    }
  };
  for (const auto& n : nals) {
    TASK_CHECK(d->decoder_decode_nal(dec, n.data(), n.size(), 0) == XVC_DEC_OK);
    drain();
  }
  TASK_CHECK(d->decoder_flush(dec) == XVC_DEC_OK);
  drain();
  TASK_CHECK(frames == 9);
  int bad = -1;
  TASK_CHECK(d->decoder_check_conformance(dec, &bad) == XVC_DEC_OK);
  TASK_CHECK(bad == 0);
  TASK_CHECK(decoded.size() == 6144 * 9);

  // Per-POC encoder reconstruction vs decoded I420 (display order).
  TASK_CHECK(recon.size() == 9);
  for (unsigned f = 0; f < 9; ++f) {
    TASK_CHECK(recon[f].size() == 6144);
    for (size_t i = 0; i < 6144; ++i)
      TASK_CHECK(recon[f][i] == decoded[f * 6144 + i]);
  }

  xvc_bilateral_stats es{}, ds{};
  TASK_CHECK(xvc_encoder_get_bilateral_stats(enc, &es) == 0);
  TASK_CHECK(xvc_decoder_get_bilateral_stats(dec, &ds) == 0);
  TASK_CHECK(es.eligible_blocks > 0 && es.refined_blocks > 0);
  TASK_CHECK(es.residual_blocks > 0);
  TASK_CHECK(es.base_mv_changes == 0);
  TASK_CHECK(ds.eligible_blocks == es.eligible_blocks);
  TASK_CHECK(ds.refined_blocks == es.refined_blocks);
  TASK_CHECK(ds.nonzero_offsets == es.nonzero_offsets);
  TASK_CHECK(ds.residual_blocks == es.residual_blocks);
  TASK_CHECK(ds.base_mv_changes == 0);
  // Invalid pointers must be rejected without mutating anything.
  TASK_CHECK(xvc_encoder_get_bilateral_stats(nullptr, &es) != 0);
  TASK_CHECK(xvc_encoder_get_bilateral_stats(enc, nullptr) != 0);
  TASK_CHECK(xvc_decoder_get_bilateral_stats(nullptr, &ds) != 0);
  TASK_CHECK(xvc_decoder_get_bilateral_stats(dec, nullptr) != 0);

  d->picture_destroy(pic); d->decoder_destroy(dec); d->parameters_destroy(dp);
  e->picture_destroy(rec); e->encoder_destroy(enc); e->parameters_destroy(ep);
  return 0;
}

// ---------------------------------------------------------------------------
// Compatibility: legacy 2.0 fixture decode + off-mode byte identity + gates.
// ---------------------------------------------------------------------------
int case_compat_legacy_20_decode() {
  std::string nals_path = FindTaskFile("legacy.nals");
  std::string yuv_path = FindTaskFile("legacy.yuv");
  std::vector<uint8_t> stream = ReadFile(nals_path);
  std::vector<uint8_t> golden = ReadFile(yuv_path);
  TASK_CHECK(!stream.empty() && golden.size() == 13824);
  const auto* d = xvc_decoder_api_get();
  xvc_decoder_parameters* dp = d->parameters_create();
  TASK_CHECK(d->parameters_set_default(dp) == XVC_DEC_OK);
  dp->threads = 0; dp->simd_mask = 0; dp->output_bitdepth = 8;
  xvc_decoder* dec = d->decoder_create(dp);
  TASK_CHECK(dec != nullptr);
  xvc_decoded_picture* pic = d->picture_create(dec);
  TASK_CHECK(pic != nullptr);
  std::vector<uint8_t> out;
  unsigned frames = 0;
  auto drain = [&]() {
    while (d->decoder_get_picture(dec, pic) == XVC_DEC_OK) {
      TASK_CHECK(pic->stats.poc == frames);
      TASK_CHECK(pic->stats.width == 32 && pic->stats.height == 32);
      for (int c = 0; c < 3; ++c) {
        int w = c ? 16 : 32, h = c ? 16 : 32;
        for (int y = 0; y < h; ++y)
          for (int x = 0; x < w; ++x)
            out.push_back(static_cast<uint8_t>(
              pic->planes[c][y * pic->stride[c] + x]));
      }
      ++frames;
    }
  };
  size_t off = 0;
  while (off < stream.size()) {
    TASK_CHECK(off + 4 <= stream.size());
    uint32_t n = static_cast<uint32_t>(stream[off]) |
                 (static_cast<uint32_t>(stream[off + 1]) << 8) |
                 (static_cast<uint32_t>(stream[off + 2]) << 16) |
                 (static_cast<uint32_t>(stream[off + 3]) << 24);
    off += 4;
    TASK_CHECK(n > 0 && off + n <= stream.size());
    std::vector<uint8_t> nal(stream.begin() + off,
                            stream.begin() + off + n);
    off += n;
    TASK_CHECK(d->decoder_decode_nal(dec, nal.data(), nal.size(), 0) ==
               XVC_DEC_OK);
    drain();
  }
  TASK_CHECK(d->decoder_flush(dec) == XVC_DEC_OK);
  drain();
  TASK_CHECK(frames == 9);
  int bad = -1;
  TASK_CHECK(d->decoder_check_conformance(dec, &bad) == XVC_DEC_OK && bad == 0);
  TASK_CHECK(out.size() == golden.size());
  for (size_t i = 0; i < golden.size(); ++i) TASK_CHECK(out[i] == golden[i]);
  d->picture_destroy(pic); d->decoder_destroy(dec); d->parameters_destroy(dp);
  return 0;
}

int case_compat_off_bytes() {
  // Exact reproduction of task_support/baseline.cc 32x32 nine-frame clip with
  // bilateral_refine left at its default 0; the raw NAL sequence must match
  // the bundled task_support/legacy.nals fixture (the run.sh also cmps the
  // length-prefixed file).
  std::string nals_path = FindTaskFile("legacy.nals");
  std::vector<uint8_t> stream = ReadFile(nals_path);
  std::vector<std::vector<uint8_t>> golden_nals;
  size_t off = 0;
  while (off < stream.size()) {
    uint32_t n = static_cast<uint32_t>(stream[off]) |
                 (static_cast<uint32_t>(stream[off + 1]) << 8) |
                 (static_cast<uint32_t>(stream[off + 2]) << 16) |
                 (static_cast<uint32_t>(stream[off + 3]) << 24);
    off += 4;
    golden_nals.emplace_back(stream.begin() + off, stream.begin() + off + n);
    off += n;
  }
  const auto* e = xvc_encoder_api_get();
  auto* ep = e->parameters_create();
  TASK_CHECK(e->parameters_set_default(ep) == XVC_ENC_OK);
  ep->width = 32; ep->height = 32; ep->input_bitdepth = 8; ep->internal_bitdepth = 8;
  ep->sub_gop_length = 4; ep->max_keypic_distance = 64; ep->threads = 0;
  ep->simd_mask = 0; ep->qp = 27; ep->speed_mode = 2;
  TASK_CHECK(ep->bilateral_refine == 0);
  TASK_CHECK(e->parameters_check(ep) == XVC_ENC_OK);
  auto* enc = e->encoder_create(ep);
  TASK_CHECK(enc != nullptr);
  auto* rec = e->picture_create(enc);
  std::vector<std::vector<uint8_t>> nals;
  std::vector<uint8_t> in(1536);
  for (int f = 0; f < 9; ++f) {
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < 32; ++x)
        in[y * 32 + x] = static_cast<uint8_t>(
          24 + ((x + f * 2) % 24) * 5 + y * 2);
    for (int i = 1024; i < 1536; ++i)
      in[i] = static_cast<uint8_t>(80 + (i % 29) + f);
    xvc_enc_nal_unit* out = nullptr; int n = 0;
    TASK_CHECK(e->encoder_encode(enc, in.data(), &out, &n, rec) == XVC_ENC_OK);
    for (int j = 0; j < n; ++j)
      nals.emplace_back(out[j].bytes, out[j].bytes + out[j].size);
  }
  for (int k = 0; k < 20; ++k) {
    xvc_enc_nal_unit* out = nullptr; int n = 0;
    auto r = e->encoder_flush(enc, &out, &n, rec);
    for (int j = 0; j < n; ++j)
      nals.emplace_back(out[j].bytes, out[j].bytes + out[j].size);
    if (r == XVC_ENC_NO_MORE_OUTPUT) break;
    TASK_CHECK(r == XVC_ENC_OK);
  }
  TASK_CHECK(nals.size() == golden_nals.size());
  for (size_t i = 0; i < nals.size(); ++i) {
    TASK_CHECK(nals[i].size() == golden_nals[i].size());
    for (size_t j = 0; j < nals[i].size(); ++j)
      TASK_CHECK(nals[i][j] == golden_nals[i][j]);
  }
  e->picture_destroy(rec); e->encoder_destroy(enc); e->parameters_destroy(ep);
  return 0;
}

int case_compat_version_gate() {
  // Supported version table keeps 1.0 and the original 2.0 streams.
  TASK_CHECK(xvc::SegmentHeaderReader::SupportedBitstreamVersion(1, 0));
  TASK_CHECK(xvc::SegmentHeaderReader::SupportedBitstreamVersion(2, 0));
  TASK_CHECK(xvc::SegmentHeaderReader::SupportedBitstreamVersion(3, 0));
  TASK_CHECK(!xvc::SegmentHeaderReader::SupportedBitstreamVersion(4, 0));
  TASK_CHECK(xvc::constants::kXvcMajorVersion == 3);

  // A segment header advertising major 99 must be explicitly rejected by the
  // production decoder with the version-too-high return code (the same gate
  // an old 2.0 decoder applies to a major 3 stream).
  const auto* d = xvc_decoder_api_get();
  auto* dp = d->parameters_create();
  d->parameters_set_default(dp);
  dp->threads = 0; dp->simd_mask = 0;
  auto* dec = d->decoder_create(dp);
  TASK_CHECK(dec != nullptr);
  // NAL header 0xa1: xvc_bit_one=1, rfe=0, type=16 (segment header), rfl=1.
  uint8_t hdr[8] = { 0xa1, 'x', 'v', 'c', 0x00, 0x63, 0x00, 0x00 };
  xvc_dec_return_code rc = d->decoder_decode_nal(dec, hdr, sizeof(hdr), 0);
  TASK_CHECK(rc == XVC_DEC_BITSTREAM_VERSION_HIGHER_THAN_DECODER);
  d->decoder_destroy(dec); d->parameters_destroy(dp);

  // Parameter validation rejects unsupported bilateral values.
  const auto* e = xvc_encoder_api_get();
  auto* ep = e->parameters_create();
  e->parameters_set_default(ep);
  ep->bilateral_refine = -1;
  TASK_CHECK(e->parameters_check(ep) != XVC_ENC_OK);
  ep->bilateral_refine = 2;
  TASK_CHECK(e->parameters_check(ep) != XVC_ENC_OK);
  ep->bilateral_refine = 1;
  ep->width = 64; ep->height = 64;
  TASK_CHECK(e->parameters_check(ep) == XVC_ENC_OK);
  e->parameters_destroy(ep);
  return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// Registered table consumed by task_support/driver.c.
// ---------------------------------------------------------------------------
const struct task_case task_cases[] = {
  { "matching", "nine_candidate_sad_and_tie", case_matching_nine_sad },
  { "matching", "tie_order_zero_dy_dx",      case_matching_tie_order },
  { "matching", "round_before_average_discriminator",
    case_matching_round_average_discriminator },
  { "chroma", "luma_chroma_samples_420_444_8_10bit",
    case_chroma_samples_420_444 },
  { "chroma", "multi_subblock_different_directions",
    case_chroma_multi_direction },
  { "chroma", "eligibility_bypasses",        case_chroma_bypass_conditions },
  { "rdo_chain", "nine_frame_codec_chain",   case_rdo_chain_nine_frames },
  { "rdo_chain", "base_motion_state_untouched",
    case_rdo_base_mv_untouched },
  { "compat", "legacy_2_0_stream_decode",    case_compat_legacy_20_decode },
  { "compat", "off_mode_byte_identical",     case_compat_off_bytes },
  { "compat", "version_gate_and_params",     case_compat_version_gate },
};
const size_t task_case_count =
  sizeof(task_cases) / sizeof(task_cases[0]);
