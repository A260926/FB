#pragma once
#include <array>
#include <vector>
#include <memory>
#include <string>
#include <cstddef>
namespace transport {
using Vec3=std::array<double,3>;
using RGB=Vec3;
struct Cell { unsigned level,x,y,z; double extinction,albedo; RGB emission; };
struct FacePatch { size_t a,b; unsigned axis; int sign; double area; }; // b=SIZE_MAX: boundary
using Boundary=std::array<RGB,6>; // +X,-X,+Y,-Y,+Z,-Z incoming values
struct Options { double tolerance=1e-10; size_t max_applications=10000; };
struct Ray { Vec3 origin,direction; double tmin,tmax; };
struct TraceStats { size_t cell_tests=0; };
struct Balance { RGB incoming,outgoing,absorbed,emitted; };
class Field {
 public:
  std::vector<std::array<RGB,6>> radiance;
  std::vector<RGB> mean;
  double residual=0;
  size_t operator_applications=0;
  Balance balance() const;
  RGB integrate(const Ray&,RGB background,TraceStats* =nullptr) const;
 private:
  struct Impl; std::shared_ptr<const Impl> data_;
  friend class Medium;
};
class Medium {
 public:
  Medium(Vec3 origin,double side,const std::vector<Cell>&);
  Field solve(const Boundary&,const Options& ={}) const;
  const std::vector<FacePatch>& faces() const;
  size_t topology_tests() const;
 private:
  struct Impl; std::shared_ptr<const Impl> data_;
};
void write_transport_preview(const std::string& path,double albedo=0.85);
}
