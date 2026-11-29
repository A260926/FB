#include <cassert>
#include <cmath>
#include <iostream>
#include <glm/glm.hpp>
#include "source/material/material.hpp"
#include "source/common/constants.hpp"
#include "source/material/ggx.hpp"
#include "source/integrator/path-tracer/path-tracer.hpp"
#include "source/sampling/sampler.hpp"
int main() {
  Material m;
  m.perfect_mirror=true;
  m.specular_roughness=0.25;
  m.specular_reflectance=glm::dvec3(0.8);
  m.computeProperties();
  double pdf=0;
  auto f=m.specularReflection(glm::dvec3(0,0,1),glm::dvec3(0,0,1),pdf);
  assert(std::abs(pdf-4.0/C::PI)<1e-12);
  assert(std::abs(f.x-3.2/C::PI)<1e-12);
  nlohmann::json j={
    {"num_render_threads",1},
    {"materials",{{"lamp",{{"emittance",{16.0,24.0,32.0}},{"reflectance",{0.0,0.0,0.0}}}}}},
    {"surfaces",nlohmann::json::array({{{"type","triangle"},{"material","lamp"},{"vertices",{{-2,-2,0},{2,-2,0},{0,2,0}}}}})}
  };
  PathTracer tracer(j);
  Sampler::initiate(123);Sampler::setIndex(0);
  auto L=tracer.sampleRay(Ray(glm::dvec3(0,0,1),glm::dvec3(0,0,-1),1.0));
  assert(std::abs(L.x-2.0)<1e-12&&std::abs(L.y-3.0)<1e-12&&std::abs(L.z-4.0)<1e-12);
  std::cout<<"RENDER_BASELINE GGX_pdf="<<pdf<<" GGX_f="<<f.x<<" radiance="<<L.x<<","<<L.y<<","<<L.z<<"\n";
}
