#include "headless/core.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <ctime>
#include <iomanip>
#include <string>

using PDE::smat;
using Eigen::VectorXd;
using Complex = std::complex<double>;

constexpr double pi = 3.14159265358979323846;
constexpr double width = 1.3;
constexpr double height = 0.9;

struct Mode {
  int kx, ky;
  Complex amplitude;
  Complex forcing;
};

struct Flow {
  double x, y, diffusion;
};

smat transport_for(Flow flow) {
  double hx = width/SIZE, hy = height/SIZE;
  auto x = glm::vec2(1, 0), y = glm::vec2(0, 1);
  smat matrix = (-flow.x/hx) * space::CFD(x,1);
  matrix += (-flow.y/hy) * space::CFD(y,1);
  matrix += (flow.diffusion/(hx*hx)) * space::CFD(x,2);
  matrix += (flow.diffusion/(hy*hy)) * space::CFD(y,2);
  matrix.makeCompressed();
  return matrix;
}

VectorXd field(const std::vector<Mode>& modes, bool forcing) {
  VectorXd out = VectorXd::Zero(SIZE*SIZE);
  for (int i=0; i<SIZE; ++i)
    for (int j=0; j<SIZE; ++j)
      for (const auto& mode : modes) {
        const Complex phase = std::polar(1.0,2*pi*(mode.kx*i+mode.ky*j)/SIZE);
        out(i*SIZE+j) += ((forcing ? mode.forcing : mode.amplitude)*phase).real();
      }
  return out;
}

Complex discrete_rate(const Mode& mode, Flow flow) {
  auto first = [](double t){return (8*std::sin(t)-std::sin(2*t))/6;};
  auto second = [](double t){return (-std::cos(2*t)+16*std::cos(t)-15)/6;};
  double sx = 2*pi*mode.kx/SIZE, sy = 2*pi*mode.ky/SIZE;
  double hx = width/SIZE, hy = height/SIZE;
  return {flow.diffusion*(second(sx)/(hx*hx)+second(sy)/(hy*hy)),
          -(flow.x*first(sx)/hx+flow.y*first(sy)/hy)};
}

void configure(int n) {
  SIZE = n;
  PDE::SE = alg::sparseIdentity();
  PDE::solver.setTolerance(1e-12);
  PDE::solver.setMaxIterations(600);
}

double compare(const VectorXd& data, const std::vector<Mode>& expected) {
  return (data-field(expected,false)).cwiseAbs().maxCoeff();
}

int main(int argc,char**argv) {
  if (argc!=5)
    return 2;
  const int n=std::stoi(argv[1]), variant=std::stoi(argv[2]), steps=std::stoi(argv[3]);
  const std::string mode(argv[4]);
  configure(n);
  std::vector<Mode> modes = {{0,0,{0.7,0.0},{0.02,0.0}},
                             {1+variant%2,1,{0.6,-0.18},{0.08,0.02}},
                             {1,2+variant%2,{-0.21,0.4},{-0.2,0.03}}};
  VectorXd values = field(modes,false);
  VectorXd source = field(modes,true);
  Flow flow = {0.49+variant*.01,-0.18,0.0002};
  smat matrix = transport_for(flow);
  double worst = 0;
  double timing = 0;
  const double step = 0.00375 + 0.000375*(variant%3);

  if (mode=="ee") {
    VectorXd reference = values + step*(matrix*values) + step*source;
    PDE::integrate<PDE::EE>(step,values,matrix,source);
    worst = (values-reference).cwiseAbs().maxCoeff();
  } else {
    if (mode=="exact") {
      for (auto& m : modes)
        m.forcing = 0;
      source.setZero();
      flow.diffusion = 0.009;
      matrix = transport_for(flow);
    }
    for (int i=0; i<steps; ++i) {
      double dt = step;
      if (mode=="exact") {
        dt = 0.20/steps;
      } else if (mode=="vary") {
        if (i == steps/3) {
          flow = {-flow.x, 1.7*flow.y, 1.7*flow.diffusion};
          matrix = transport_for(flow);
        }
        if (i == 2*steps/3) {
          flow.x *= 0.77;
          const smat update = transport_for(flow);
          for (int j=0; j<matrix.nonZeros(); ++j)
            matrix.valuePtr()[j] = update.valuePtr()[j];
          source *= 1.85;
          for (auto& m : modes)
            m.forcing *= 1.85;
        }
        if (i % 5 == 1)
          dt *= 1.71;
      }
      const std::clock_t start = std::clock();
      track_heap = mode=="bench" && i>=2;
      if (mode=="exact")
        PDE::integrate<PDE::CN>(dt,values,matrix);
      else
        PDE::integrate<PDE::CN>(dt,values,matrix,source);
      track_heap = false;
      timing += double(std::clock()-start)/CLOCKS_PER_SEC;
      for (auto& m : modes) {
        if (mode=="exact") {
          const double kx = 2*pi*m.kx/width, ky = 2*pi*m.ky/height;
          const Complex rate(-flow.diffusion*(kx*kx+ky*ky),-flow.x*kx-flow.y*ky);
          m.amplitude *= std::exp(dt*rate);
        } else {
          const Complex a = 0.5*dt*discrete_rate(m,flow);
          m.amplitude = ((1.0+a)*m.amplitude + dt*m.forcing)/(1.0-a);
        }
      }
      if (mode!="bench" && mode!="exact")
        worst = std::max(worst,compare(values,modes));
    }
    worst = std::max(worst,compare(values,modes));
  }
  const double memory = steps>2 ? double(requested_heap)/(SIZE*SIZE*(steps-2)) : 0;
  std::cout<<std::setprecision(16)<<worst<<' '<<memory<<' '<<timing<<' '<<values.sum()<<'\n';
}
