#pragma once
#include <array>
#include <vector>
#include <memory>
extern "C" {
#include "gemsiv/nurb_polyg/nurbs.h"
}
namespace nurb_sampling {
struct UV { double u,v; };
struct Options { double relative_spread=0.2; unsigned max_depth=20; size_t max_cells=100000; };
struct Cell { std::array<UV,3> uv; double jmin,jmax,mass; };
struct Sample { UV uv; Point3 point,normal; double pdf_uv,pdf_area; size_t cell; };
class Sampler {
 public:
  Sampler(const NurbSurface&,const std::vector<std::vector<UV>>&,const Options& = {});
  Sample sample(double x,double y) const;
  double pdf_uv(UV) const;
  double pdf_area(UV) const;
  const std::vector<Cell>& cells() const;
  double mass() const;
 private:
  struct Impl; std::shared_ptr<const Impl> data_;
};
}
