// Drum-demo / evidence generator for the Mesh2D explicit-contour extension.
//
// Produces CSV traces (and 16-bit WAV tails) under task/out/:
//   l_shape.csv, hole.csv, rect_holepts.csv     - L / holed / rectangle runs
//   barrier.csv                                 - complete hole column (no leak)
//   parity_base.csv, parity_same_k{2,3}.csv     - parity round contour re-install
//   parity_chamfer_k{2,3}.csv                   - parity round topology edit
//   parity_barrier_k120.csv                     - rect -> barrier after energy
//   grid_cpp.csv                                - full per-cell velocity dump
//
// The independent cell-by-cell reference task/ref_mesh.py reproduces the
// same scenarios and its output is compared by task/compare.py.
//
// Build: task/run_all.sh
#include "Mesh2D.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

using stk::Mesh2D;
using stk::StkFloat;

static const int W = 11;   // velocity-node columns (NX_-1 with NX=12)
static const int H = 11;   // velocity-node rows    (NY_-1 with NY=12)
static const StkFloat R = 0.99; // per-direction reflection coefficient

struct Trace {
  std::vector<double> a;
  std::vector<double> b;
};

static void writeCsv2(const std::string& path, const std::string& h1,
                      const std::string& h2, const std::vector<int>& t,
                      const std::vector<double>& v1,
                      const std::vector<double>& v2) {
  std::ofstream f(path);
  f.precision(17);
  f << "t," << h1 << ',' << h2 << '\n';
  for (size_t i = 0; i < t.size(); ++i)
    f << t[i] << ',' << std::scientific << v1[i] << ',' << v2[i] << '\n';
}

static void writeWav(const std::string& path, const std::vector<double>& x,
                      int rate = 44100) {
  std::ofstream f(path, std::ios::binary);
  const uint32_t n = (uint32_t)x.size();
  const uint32_t dataBytes = n * 2;
  const uint32_t riffSize = 36 + dataBytes;
  auto put16 = [&](uint16_t v) { f.write((const char*)&v, 2); };
  auto put32 = [&](uint32_t v) { f.write((const char*)&v, 4); };
  f.write("RIFF", 4); put32(riffSize); f.write("WAVE", 4);
  f.write("fmt ", 4); put32(16); put16(1); put16(1);
  put32(rate); put32(rate*2); put16(2); put16(16);
  f.write("data", 4); put32(dataBytes);
  for (double s : x) {
    double y = s * 0.5; // conservative headroom
    if (y > 1.0) y = 1.0;
    if (y < -1.0) y = -1.0;
    put16((uint16_t)(int16_t)std::lround(y * 32767.0));
  }
}

// ---- Contour builders (kept in lock-step with task/ref_mesh.py) ----
static void rectContour(std::vector<unsigned char>& mask,
                        std::vector<StkFloat>& refl, StkFloat r = R) {
  mask.assign((size_t)W*H, 1);
  refl.assign((size_t)4*W*H, r);
}

// L-shape: full bottom arm (y<=5, all x) plus full left arm (x<=5, all y);
// the top-right 5x5 block is cut away.
static void lContour(std::vector<unsigned char>& mask,
                     std::vector<StkFloat>& refl, StkFloat r = R) {
  mask.assign((size_t)W*H, 0);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
      if (x <= 5 || y <= 5) mask[(size_t)y*W + x] = 1;
  refl.assign((size_t)4*W*H, r);
}

// Local square hole at x in [x0,x0+sx), y in [y0,y0+sy).
static void holeContour(std::vector<unsigned char>& mask,
                        std::vector<StkFloat>& refl, int x0, int y0,
                        int sx, int sy, StkFloat r = R) {
  rectContour(mask, refl, r);
  for (int y = y0; y < y0 + sy; ++y)
    for (int x = x0; x < x0 + sx; ++x)
      mask[(size_t)y*W + x] = 0;
}

// Complete inactive column at bx: two disconnected membrane islands.
static void barrierContour(std::vector<unsigned char>& mask,
                           std::vector<StkFloat>& refl, int bx,
                           StkFloat r = R) {
  rectContour(mask, refl, r);
  for (int y = 0; y < H; ++y) mask[(size_t)y*W + bx] = 0;
}

// 45-degree chamfer of the top-right outer corner: x + y >= 18 removed.
static void chamferContour(std::vector<unsigned char>& mask,
                           std::vector<StkFloat>& refl, StkFloat r = R) {
  rectContour(mask, refl, r);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
      if (x + y >= 18) mask[(size_t)y*W + x] = 0;
}

// Strike one identical short pulse (single-sample amplitude 1.0) and
// record node velocities at two grid points after every beat.
static Trace recordPair(const std::vector<unsigned char>& mask,
                        const std::vector<StkFloat>& refl,
                        int sx, int sy, int px, int py,
                        int qx, int qy, int T,
                        Mesh2D* prebuilt = 0) {
  Mesh2D local(W + 1, H + 1);
  Mesh2D& m = prebuilt ? *prebuilt : local;
  if (!prebuilt) {
    if (!m.setContour(mask, refl)) { std::cerr << "setContour failed\n"; std::exit(2); }
    m.strikeGrid(sx, sy, 1.0);
  }
  Trace tr;
  tr.a.reserve(T); tr.b.reserve(T);
  for (int t = 0; t < T; ++t) {
    m.tick();
    tr.a.push_back(m.sampleGrid(px, py));
    tr.b.push_back(m.sampleGrid(qx, qy));
  }
  return tr;
}

static std::vector<int> timeAxis(int T) {
  std::vector<int> t(T);
  for (int i = 0; i < T; ++i) t[i] = i + 1;
  return t;
}

int main(int argc, char** argv) {
  std::string outDir = (argc > 1) ? argv[1] : "task/out";
  std::cout << "drum_demo: writing evidence to " << outDir << "\n";

  std::vector<unsigned char> mask;
  std::vector<StkFloat> refl;

  const int T_MAIN = 8192;

  // ---- 1. L-shaped membrane: one pulse at (2,8), two sample points ----
  lContour(mask, refl);
  Trace l = recordPair(mask, refl,
                       2, 8,          // strike: upper part of left arm
                       2, 9,          // probe A: near tip of left arm
                       9, 2,          // probe B: far tip of bottom arm (bend)
                       T_MAIN);
  writeCsv2(outDir + "/l_shape.csv", "probe_near_2_9", "probe_far_9_2",
            timeAxis(T_MAIN), l.a, l.b);
  writeWav(outDir + "/l_probeNear_2_9.wav", l.a);
  writeWav(outDir + "/l_probeFar_9_2.wav", l.b);

  // ---- 2. Holed membrane: pulse left of a 3x3 hole, two samples ----
  holeContour(mask, refl, 4, 4, 3, 3);
  Trace hole = recordPair(mask, refl,
                          1, 5,         // strike left of the hole
                          2, 5,         // probe A: source side
                          9, 5,         // probe B: far side (wave detours)
                          T_MAIN);
  writeCsv2(outDir + "/hole.csv", "probe_srcSide_2_5", "probe_farSide_9_5",
            timeAxis(T_MAIN), hole.a, hole.b);
  writeWav(outDir + "/hole_probeSrc_2_5.wav", hole.a);
  writeWav(outDir + "/hole_probeFar_9_5.wav", hole.b);

  // ---- 3. Same points on the unedited full rectangle baseline ----
  rectContour(mask, refl);
  Trace rect = recordPair(mask, refl, 1, 5, 2, 5, 9, 5, T_MAIN);
  writeCsv2(outDir + "/rect_holepts.csv", "probe_2_5", "probe_9_5",
            timeAxis(T_MAIN), rect.a, rect.b);

  // ---- 4. Complete hole column barrier: exact no-transmission proof ----
  barrierContour(mask, refl, 5);
  const int T_BAR = 4096;
  Trace bar = recordPair(mask, refl, 2, 5, 2, 5, 8, 5, T_BAR);
  writeCsv2(outDir + "/barrier.csv", "left_island_2_5", "right_island_8_5",
            timeAxis(T_BAR), bar.a, bar.b);
  double barRightMax = 0.0;
  for (double v : bar.b) barRightMax = std::max(barRightMax, std::fabs(v));
  std::cout << "  barrier right-island max|v| over " << T_BAR
            << " beats = " << barRightMax << "\n";

  // ---- 5. Parity-round contour replacement vs unedited rectangle ----
  const int T_PAR = 520;
  rectContour(mask, refl);
  Trace base = recordPair(mask, refl, 2, 2, 8, 8, 3, 3, T_PAR);
  writeCsv2(outDir + "/parity_base.csv", "p_8_8", "p_3_3",
            timeAxis(T_PAR), base.a, base.b);

  auto paritySame = [&](int K, const std::string& name) {
    Mesh2D m(W + 1, H + 1);
    std::vector<unsigned char> m0; std::vector<StkFloat> r0;
    rectContour(m0, r0);
    m.setContour(m0, r0);
    m.strikeGrid(2, 2, 1.0);
    std::vector<double> p1, p2;
    p1.reserve(T_PAR); p2.reserve(T_PAR);
    for (int t = 0; t < K; ++t) { m.tick();
      p1.push_back(m.sampleGrid(8, 8)); p2.push_back(m.sampleGrid(3, 3)); }
    // Replace with a topologically identical contour between ticks.
    m.setContour(m0, r0);
    for (int t = K; t < T_PAR; ++t) { m.tick();
      p1.push_back(m.sampleGrid(8, 8)); p2.push_back(m.sampleGrid(3, 3)); }
    writeCsv2(outDir + "/" + name + ".csv", "p_8_8", "p_3_3",
              timeAxis(T_PAR), p1, p2);
    double d1 = 0, d2 = 0;
    for (int i = 0; i < T_PAR; ++i) {
      d1 = std::max(d1, std::fabs(p1[i] - base.a[i]));
      d2 = std::max(d2, std::fabs(p2[i] - base.b[i]));
    }
    std::cout << "  parity same-reinstall K=" << K
              << " max diff vs baseline: p88=" << d1 << " p33=" << d2 << "\n";
  };
  paritySame(2, "parity_same_k2"); // even counter phase at replacement
  paritySame(3, "parity_same_k3"); // odd counter phase

  auto parityEdit = [&](int K, const std::vector<unsigned char>& nm,
                        const std::vector<StkFloat>& nr,
                        const std::string& name) {
    Mesh2D m(W + 1, H + 1);
    std::vector<unsigned char> m0; std::vector<StkFloat> r0;
    rectContour(m0, r0);
    m.setContour(m0, r0);
    m.strikeGrid(2, 2, 1.0);
    std::vector<double> p1, p2;
    for (int t = 0; t < K; ++t) { m.tick();
      p1.push_back(m.sampleGrid(8, 8)); p2.push_back(m.sampleGrid(3, 3)); }
    bool ok = m.setContour(nm, nr);
    if (!ok) { std::cerr << "edit setContour failed\n"; std::exit(2); }
    for (int t = K; t < T_PAR; ++t) { m.tick();
      p1.push_back(m.sampleGrid(8, 8)); p2.push_back(m.sampleGrid(3, 3)); }
    writeCsv2(outDir + "/" + name + ".csv", "p_8_8", "p_3_3",
              timeAxis(T_PAR), p1, p2);
  };
  chamferContour(mask, refl);
  parityEdit(2, mask, refl, "parity_chamfer_k2");
  parityEdit(3, mask, refl, "parity_chamfer_k3");
  barrierContour(mask, refl, 5);
  parityEdit(120, mask, refl, "parity_barrier_k120");

  // ---- 6. Full per-cell velocity dump for the short hole reference ----
  holeContour(mask, refl, 4, 4, 3, 3);
  {
    Mesh2D m(W + 1, H + 1);
    m.setContour(mask, refl);
    m.strikeGrid(1, 5, 1.0);
    const int TG = 24;
    std::ofstream f(outDir + "/grid_cpp.csv");
    f.precision(17);
    f << "t,x,y,v\n";
    for (int t = 1; t <= TG; ++t) {
      m.tick();
      for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
          f << t << ',' << x << ',' << y << ',' << std::scientific
            << m.sampleGrid(x, y) << '\n';
    }
  }

  std::cout << "drum_demo: done\n";
  return 0;
}
