// Copper pour: subtract via/pad clearances (some with thermal islands) from a
// densely sampled board outline and collect the result as a PolyTree.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

#include "clipper2/clipper.h"
#include "../../Utils/Timer.h"

using namespace Clipper2Lib;

static Path64 Ring(double cx, double cy, double r, int n, bool reversed)
{
  Path64 p;
  p.reserve(n);
  for (int i = 0; i < n; ++i)
  {
    double a = 2 * PI * i / n * (reversed ? -1 : 1);
    p.push_back(Point64(cx + r * std::cos(a), cy + r * std::sin(a)));
  }
  return p;
}

static Path64 BoardOutline(double w, double h, int n)
{
  Path64 p;
  p.reserve(n);
  for (int i = 0; i < n; ++i)
  {
    double a = 2 * PI * i / n, c = std::cos(a), s = std::sin(a);
    double x = w / 2 * (c < 0 ? -1 : 1) * std::pow(std::fabs(c), 0.3);
    double y = h / 2 * (s < 0 ? -1 : 1) * std::pow(std::fabs(s), 0.3);
    p.push_back(Point64(x * (1 + 0.01 * std::sin(a * 49)), y));
  }
  return p;
}

static void Pour(int rows, int cols, int outline_pts)
{
  std::mt19937 rng(2024);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  const double w = 2e6, h = 1.4e6;
  Paths64 board{ BoardOutline(w, h, outline_pts) }, clearances;
  double dx = w * 0.9 / cols, dy = h * 0.9 / rows;
  for (int r = 0; r < rows; ++r)
    for (int c = 0; c < cols; ++c)
    {
      double cx = -w * 0.45 + (c + 0.5 + 0.3 * (u(rng) - 0.5)) * dx;
      double cy = -h * 0.45 + (r + 0.5 + 0.3 * (u(rng) - 0.5)) * dy;
      double rad = std::min(dx, dy) * (0.25 + 0.2 * u(rng));
      int n = 12 + static_cast<int>(u(rng) * 12);
      clearances.push_back(Ring(cx, cy, rad, n, false));
      if (u(rng) < 0.3) clearances.push_back(Ring(cx, cy, rad * 0.5, n, true));
    }

  PolyTree64 tree;
  Paths64 open;
  Timer t;
  Clipper64 clipper;
  clipper.AddSubject(board);
  clipper.AddClip(clearances);
  clipper.Execute(ClipType::Difference, FillRule::NonZero, tree, open);
  int64_t us = t.elapsed_nano() / 1000;
  Paths64 out = PolyTreeToPaths64(tree);
  size_t pts = 0;
  for (const Path64& p : out) pts += p.size();
  std::printf("clearances %6zu  outline %6d pts  ->  rings %6zu  points %7zu  %9.1f ms\n",
    clearances.size(), outline_pts, out.size(), pts, us / 1000.0);
}

int main(int argc, char** argv)
{
  int outline = argc > 1 ? std::atoi(argv[1]) : 20000;
  Pour(15, 20, outline);
  Pour(30, 40, outline);
  Pour(60, 80, outline);
  return 0;
}
