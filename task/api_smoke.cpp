// API smoke + invariant tests for the Mesh2D explicit-contour extension.
// Build: see task/run_all.sh (links src/Mesh2D.cpp src/OnePole.cpp src/Stk.cpp).
#include "Mesh2D.h"
#include <cmath>
#include <cstdio>
#include <iostream>
#include <vector>
#include <string>

using stk::Mesh2D;
using stk::StkFrames;
using stk::StkFloat;

static int g_failures = 0;

#define CHECK(cond) do { \
  if (!(cond)) { std::cerr << "CHECK failed: " << #cond \
                           << " at " << __FILE__ << ':' << __LINE__ << '\n'; \
    ++g_failures; } \
} while (0)

static void fillRect(std::vector<unsigned char>& mask,
                     std::vector<StkFloat>& refl,
                     int W, int H, StkFloat r) {
  mask.assign((size_t)W*H, 1);
  refl.assign((size_t)4*W*H, r);
}

// Rectangle with a complete inactive column at x=barrierX (two islands).
static void fillBarrier(std::vector<unsigned char>& mask,
                        std::vector<StkFloat>& refl,
                        int W, int H, int barrierX, StkFloat r) {
  mask.assign((size_t)W*H, 1);
  for (int y=0; y<H; ++y) mask[(size_t)y*W + barrierX] = 0;
  refl.assign((size_t)4*W*H, r);
  for (int y=0; y<H; ++y)
    for (int x=0; x<W; ++x)
      if (!mask[(size_t)y*W+x])
        for (int d=0; d<4; ++d) refl[((size_t)y*W+x)*4+d] = 0.0;
}

// Rectangle with a square hole.
static void fillHole(std::vector<unsigned char>& mask,
                     std::vector<StkFloat>& refl,
                     int W, int H, int x0, int y0, int sx, int sy,
                     StkFloat r) {
  mask.assign((size_t)W*H, 1);
  for (int y=y0; y<y0+sy; ++y)
    for (int x=x0; x<x0+sx; ++x)
      mask[(size_t)y*W+x] = 0;
  refl.assign((size_t)4*W*H, r);
}

static std::vector<StkFloat> runTrace(Mesh2D& m, int ticks, int px, int py) {
  std::vector<StkFloat> tr;
  tr.reserve(ticks);
  for (int i=0; i<ticks; ++i) {
    m.tick();
    tr.push_back(m.sampleGrid(px, py));
  }
  return tr;
}

int main() {
  const int W = 11, H = 11;

  // ---- 1. Basic contour install + finite evolution + energy ----
  {
    Mesh2D m(W+1, H+1); // NX_=12 -> node grid 11x11
    std::vector<unsigned char> mask;
    std::vector<StkFloat> refl;
    fillRect(mask, refl, W, H, 0.99);
    CHECK(m.setContour(mask, refl) == true);
    CHECK(m.hasContour());
    CHECK(m.contourNodeNX() == W && m.contourNodeNY() == H);
    CHECK(m.isGridActive(0,0) && m.isGridActive(W-1,H-1));
    CHECK(!m.isGridActive(-1,0) && !m.isGridActive(W,0));

    m.strikeGrid(2, 2, 1.0);
    CHECK(m.sampleGrid(2,2) == 0.0); // before the scattering beat
    StkFloat v0 = m.strikeGridTick(2, 2, 1.0); // second strike + one beat
    CHECK(std::isfinite(v0));
    CHECK(v0 > 0.0);
    bool finite = true;
    StkFloat e = 0.0;
    for (int i=0; i<2000; ++i) {
      m.tick();
      if (!std::isfinite(m.sampleGrid(i % W, i % H))) finite = false;
      e += m.energy();
    }
    CHECK(finite);
    CHECK(e > 0.0);
  }

  // ---- 2. Invalid contour params preserve the entire old scene ----
  {
    Mesh2D m(W+1, H+1);
    std::vector<unsigned char> mask;
    std::vector<StkFloat> refl;
    fillRect(mask, refl, W, H, 0.99);
    CHECK(m.setContour(mask.data(), refl.data()));
    m.strikeGrid(2, 2, 1.0);
    std::vector<StkFloat> good = runTrace(m, 40, 5, 5);

    // Rebuild an identical scene and corrupt the coefficient array.
    Mesh2D bad(W+1, H+1);
    CHECK(bad.setContour(mask.data(), refl.data()));
    bad.strikeGrid(2, 2, 1.0);
    for (int i=0; i<10; ++i) bad.tick();

    std::vector<StkFloat> badRefl = refl;
    badRefl[12] = std::nan(""); // non-finite coefficient
    CHECK(bad.setContour(mask.data(), badRefl.data()) == false);
    CHECK(bad.hasContour()); // contour stays installed
    // Out-of-range coefficient at an inactive... here all active; use -2.
    badRefl[12] = 1.5;
    CHECK(bad.setContour(mask.data(), badRefl.data()) == false);
    // Size mismatch via vector overload.
    std::vector<unsigned char> smallMask(W*H-1, 1);
    CHECK(bad.setContour(smallMask, refl) == false);
    std::vector<StkFloat> smallRefl(4*W*H-1, 0.9);
    CHECK(bad.setContour(mask, smallRefl) == false);

    std::vector<StkFloat> afterBad = runTrace(bad, 30, 5, 5);
    for (size_t i=0; i<afterBad.size(); ++i)
      CHECK(afterBad[i] == good[10 + i]); // exact state preservation
  }

  // ---- 3. Strike / sample in holes are gated to zero ----
  {
    Mesh2D m(W+1, H+1);
    std::vector<unsigned char> mask;
    std::vector<StkFloat> refl;
    fillHole(mask, refl, W, H, 4, 4, 3, 3, 0.99);
    CHECK(m.setContour(mask, refl));
    // Strike inside the 3x3 hole must be ignored.
    m.strikeGrid(5, 5, 1.0);
    CHECK(m.strikeGridTick(5, 5, 1.0) == 0.0);
    // The real pulse is struck on the source side of the hole.
    m.strikeGrid(1, 5, 1.0);
    bool holeAlwaysZero = true;
    bool farGotSignal = false;
    for (int t=0; t<2000; ++t) {
      m.tick();
      for (int y=4; y<=6; ++y)
        for (int x=4; x<=6; ++x)
          if (m.sampleGrid(x,y) != 0.0) holeAlwaysZero = false;
      if (std::fabs(m.sampleGrid(9,5)) > 1e-8) farGotSignal = true;
    }
    CHECK(holeAlwaysZero);
    CHECK(farGotSignal); // wave detours around the hole and reaches far side
  }

  // ---- 4. Complete hole column isolates two islands: no transmission ----
  {
    Mesh2D m(W+1, H+1);
    std::vector<unsigned char> mask;
    std::vector<StkFloat> refl;
    fillBarrier(mask, refl, W, H, 5, 0.99);
    CHECK(m.setContour(mask, refl));
    m.strikeGrid(2, 5, 1.0); // left island
    bool rightSilent = true;
    bool leftAlive = false;
    for (int t=0; t<4000; ++t) {
      m.tick();
      if (m.sampleGrid(8,5) != 0.0) rightSilent = false;
      if (std::fabs(m.sampleGrid(2,5)) > 1e-12) leftAlive = true;
      for (int y=0; y<H; ++y)
        if (m.sampleGrid(5,y) != 0.0) rightSilent = false;
    }
    CHECK(rightSilent);
    CHECK(leftAlive);

    // Control: without the barrier the same strike reaches the right side.
    Mesh2D c(W+1, H+1);
    std::vector<unsigned char> rm; std::vector<StkFloat> rr;
    fillRect(rm, rr, W, H, 0.99);
    CHECK(c.setContour(rm, rr));
    c.strikeGrid(2, 5, 1.0);
    bool controlArrives = false;
    for (int t=0; t<400; ++t) { c.tick();
      if (std::fabs(c.sampleGrid(8,5)) > 1e-6) controlArrives = true; }
    CHECK(controlArrives);
  }

  // ---- 5. Identity-preserving contour re-install at even/odd parity ----
  for (int K : {0, 1, 2, 3, 7}) {
    Mesh2D base(W+1, H+1);
    Mesh2D edit(W+1, H+1);
    std::vector<unsigned char> mask;
    std::vector<StkFloat> refl;
    fillRect(mask, refl, W, H, 0.99);
    CHECK(base.setContour(mask, refl));
    CHECK(edit.setContour(mask, refl));
    base.strikeGrid(2, 2, 1.0);
    edit.strikeGrid(2, 2, 1.0);

    std::vector<StkFloat> baseTrace;
    for (int t=0; t<K+120; ++t) {
      base.tick();
      baseTrace.push_back(base.sampleGrid(8, 8));
    }
    std::vector<StkFloat> editBefore;
    for (int t=0; t<K; ++t) {
      edit.tick();
      editBefore.push_back(edit.sampleGrid(8,8));
    }
    // Replace with a topologically identical contour between ticks.
    std::vector<unsigned char> mask2 = mask;
    std::vector<StkFloat> refl2 = refl;
    CHECK(edit.setContour(mask2, refl2));
    std::vector<StkFloat> editTrace = editBefore;
    for (int t=0; t<120; ++t) {
      edit.tick();
      editTrace.push_back(edit.sampleGrid(8, 8));
    }
    CHECK(editTrace.size() == baseTrace.size());
    StkFloat maxDiff = 0.0;
    for (size_t i=0; i<baseTrace.size(); ++i)
      maxDiff = std::max(maxDiff, std::fabs(editTrace[i]-baseTrace[i]));
    std::cout << "  parity K=" << K << " max re-install trace diff = "
              << maxDiff << "\n";
    CHECK(maxDiff == 0.0); // unchanged identities -> waves/filters retained
  }

  // ---- 6. Coefficient extremes stay finite and stable ----
  for (StkFloat r : {1.0, -1.0, 0.0, 0.5, -0.5}) {
    Mesh2D m(W+1, H+1);
    std::vector<unsigned char> mask;
    std::vector<StkFloat> refl;
    fillRect(mask, refl, W, H, r);
    CHECK(m.setContour(mask, refl));
    m.strikeGrid(5, 5, 1.0);
    bool finite = true;
    for (int t=0; t<1000; ++t) { m.tick();
      if (!std::isfinite(m.sampleGrid(5,5))) finite = false; }
    CHECK(finite);
  }

  // ---- 7. StkFrames scalar/vector calls work in contour mode ----
  {
    Mesh2D m(W+1, H+1);
    std::vector<unsigned char> mask; std::vector<StkFloat> refl;
    fillRect(mask, refl, W, H, 0.99);
    m.setContour(mask, refl);
    m.strikeGrid(2, 2, 1.0);
    StkFrames frames(256, 1);
    m.tick(frames, 0);
    bool finite = true;
    for (unsigned i=0; i<frames.frames(); ++i)
      if (!std::isfinite(frames[i])) finite = false;
    CHECK(finite);
    CHECK(m.lastOut() == m.sampleGrid(m.gridSampleX(), m.gridSampleY()));
  }

  // ---- 8. Legacy API behavior is untouched when contour disabled ----
  {
    Mesh2D m(5, 4);
    m.setInputPosition(0.4, 0.3);
    m.noteOn(220.0, 0.75);
    StkFloat energy = 0.0;
    for (int i=0; i<180; ++i) {
      StkFloat y = m.tick();
      CHECK(std::isfinite(y));
      energy += y*y;
    }
    CHECK(energy > 0.0);
    m.clear();
    for (int i=0; i<17; ++i) CHECK(m.tick() == 0.0);
    // setNX/setNY validation warnings do not corrupt dimensions.
    m.setNX(1); // below minimum -> warning, NX_ stays 5
    m.setNY(100); // above maximum -> warning, NY_ stays 4
    CHECK(m.contourNodeNX() == 4 && m.contourNodeNY() == 3);
  }

  // ---- 9. Alternative call shapes / short aliases compile and work ----
  {
    Mesh2D m(W+1, H+1);
    int imask[W*H];
    unsigned char umask[W*H];
    StkFloat r4[4*W*H];
    for (int i=0; i<W*H; ++i) { imask[i] = 1; umask[i] = 1; }
    for (int i=0; i<4*W*H; ++i) r4[i] = 0.99;
    CHECK(m.setContour(imask, r4));           // int* mask overload
    std::vector<int> vm(W*H, 1);
    std::vector<StkFloat> vr(4*W*H, 0.99);
    CHECK(m.setContour(vm, vr));             // vector<int> overload
    CHECK(m.setMask(umask, r4));             // unsigned-char alias
    m.strike(2, 2, 1.0);                     // short strike alias
    m.hitGrid(3, 3, 1.0);
    for (int i=0; i<64; ++i) m.tick();
    CHECK(std::isfinite(m.sample(8, 8)));    // short sample alias
    CHECK(m.gridSample(8, 8) == m.sampleGrid(8, 8));
    CHECK(m.gridVelocity(8, 8) == m.sampleGrid(8, 8));
    CHECK(m.sampleAtGrid(8, 8) == m.sampleGrid(8, 8));
    CHECK(m.isGridActive(0, 0));
    CHECK(m.gridReflection(0, 0, Mesh2D::GRID_POS_X) == 0.99);
    auto maskCopy = m.contourMask();
    auto reflCopy = m.contourReflections();
    CHECK(maskCopy.size() == (size_t)W*H);
    CHECK(reflCopy.size() == (size_t)4*W*H);
    m.clearContour();
    CHECK(!m.hasContour());
    CHECK(m.sampleGrid(0, 0) == 0.0);
  }

  if (g_failures == 0) {
    std::cout << "API_SMOKE_OK\n";
    return 0;
  }
  std::cerr << g_failures << " check(s) failed\n";
  return 1;
}
