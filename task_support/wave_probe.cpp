#include "tilted_wave.hpp"
#include "wave_renderer.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <iostream>
#include <stdexcept>
#include <vector>
using C=std::complex<double>;
static void need(bool value){if(!value)throw std::runtime_error("wave production probe failed");}
static double loss(const TiltedWavePlan& p,const std::vector<double>& a,
                   const std::vector<double>& phase,const std::vector<double>& target){
    std::vector<C> u(a.size());
    for(size_t j=0;j<u.size();++j)u[j]=a[j]*std::exp(C(0,phase[j]));
    auto y=p.forward(u);
    need(y.size()==target.size());
    double result=0;
    for(size_t j=0;j<y.size();++j){double r=std::norm(y[j])-target[j];result+=.5*r*r;}
    return result;
}
int main(){try{
    const double pi=std::acos(-1.0);
    const WaveGrid grid{8,8,.5,.5};
    WaveGeometry geo{grid,grid,1.,Vec3(0,0,.3),
        std::array<Vec3,3>{Vec3(1,0,0),Vec3(0,1,0),Vec3(0,0,1)}};
    const TiltedWavePlan flat(geo);
    const std::vector<C> ones(64,C(1,0));
    auto plain=flat.forward(ones);
    need(plain.size()==64);
    const C expected=std::exp(C(0,2*pi*.3));
    for(auto value:plain)need(std::abs(value-expected)<2e-9);
    const double s=.25,c=std::sqrt(15.)/4.;
    geo.rotation={Vec3(c,0,-s),Vec3(0,1,0),Vec3(s,0,c)};
    geo.translation=Vec3(0,0,1.3);
    const TiltedWavePlan tilted(geo);
    std::vector<C> tone(64),v(64),u(64);
    for(int j=0;j<8;++j)for(int i=0;i<8;++i){
        int k=j*8+i;
        tone[k]=std::exp(C(0,2*pi*(i-4)/8))/8.;
        u[k]=C(.2+.01*k,.17-.003*k);
        v[k]=C(std::sin(.31*k),std::cos(.27*k));
    }
    auto wave=tilted.forward(tone);
    C dc=0;
    for(auto value:wave)dc+=value/8.;
    need(std::abs(dc-c*std::exp(C(0,2*pi*c*1.3)))<2e-9);
    auto pu=tilted.forward(u),av=tilted.adjoint(v);
    need(pu.size()==64 && av.size()==64);
    C lhs=0,rhs=0;
    for(size_t j=0;j<64;++j){lhs+=std::conj(pu[j])*v[j];rhs+=std::conj(u[j])*av[j];}
    need(std::abs(lhs-rhs)<2e-10*std::max({1.,std::abs(lhs),std::abs(rhs)}));
    std::vector<double> a(64),phase(64),target(64);
    for(size_t j=0;j<64;++j){a[j]=.8+.1*std::sin(.29*j);phase[j]=.3*std::cos(.37*j);target[j]=.15+.003*j;}
    auto gradient=tilted.phase_gradient(a,phase,target);
    need(gradient.gradient.size()==64);
    need(std::abs(gradient.loss-loss(tilted,a,phase,target))<1e-9);
    double magnitude=0;
    for(size_t j: {size_t(2),size_t(13),size_t(37)}){
        for(double h:{1e-5,5e-6}){
            auto plus=phase,minus=phase;plus[j]+=h;minus[j]-=h;
            double fd=(loss(tilted,a,plus,target)-loss(tilted,a,minus,target))/(2*h);
            need(std::abs(fd-gradient.gradient[j])<2e-5+2e-5*std::abs(fd));
        }
        magnitude+=std::abs(gradient.gradient[j]);
    }
    need(magnitude>1e-6);
    const std::array<Vec3,3> axes{Vec3(1,0,0),Vec3(0,0,-1),Vec3(0,1,0)};
    const WaveReceiver receiver(flat,ones,Vec3(0,1,0),axes);
    const Ray ray(Vec3(0,3,0),Vec3(0,-1,0));
    auto gray=get_wave_color(ray,{}, {},receiver);
    need(std::abs(gray.x-.5)<2e-9 && std::abs(gray.y-.5)<2e-9 && std::abs(gray.z-.5)<2e-9);
    std::vector<Sphere> balls{Sphere(Vec3(0,2.3,0),.2,Material(Vec3(.7,.3,.2),0,10))};
    std::vector<Light> lights{Light{Vec3(0,3,0),Vec3(1,1,1),.25,0}};
    auto original=get_color(ray,balls,lights,1);
    auto covered=get_wave_color(ray,balls,lights,receiver);
    need((covered-original).dot(covered-original)<1e-18);
    std::cout<<"WAVE_PRODUCTION_PROBE_COMPLETE dc="<<dc<<" adjoint_error="<<std::abs(lhs-rhs)<<"\n";
    return 0;
}catch(const std::exception& ex){std::cerr<<ex.what()<<"\n";return 1;}}
