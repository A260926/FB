#include <cmath>
#include <cstdio>
#include "ray_tracer.hpp"
#include "src/polar/texture.hpp"
#include "src/polar/transport.hpp"
#include "src/polar/inverse.hpp"
static bool close(double actual,double expected,double tolerance){
    return std::isfinite(actual)&&std::abs(actual-expected)<=tolerance;
}
static bool finite_state(polar::Stokes s){
    return std::isfinite(s.I)&&std::isfinite(s.Q)&&std::isfinite(s.U)&&std::isfinite(s.V);
}
static bool finite_tensor(const polar::Tensor& t){
    for(double x:t)if(!std::isfinite(x))return false;return true;
}
int main(){
    Camera camera(4.f,90.f,90.f);Lights lights;RayTracer tracer(camera,lights);tracer.SetBackground(255,255,255);
    std::vector<polar::Tensor> nodes(8,polar::Tensor{});
    polar::TensorTexture texture({2,2,2},Vec3f{-1,-1,1},Vec3f{1,1,2},nodes);
    polar::Observation obs{Ray(Vec3f{0,0,0},Vec3f{0,0,3}),Vec3f{1,0,0},polar::Stokes{1,0,0,1},0.,.5,1.};
    auto lin=tracer.LinearizePolar(texture,{obs},1);
    if(lin.values.size()!=1||lin.states.size()!=1||!close(lin.values[0],.5,1e-10)||!finite_state(lin.states[0])||!close(lin.states[0].V,1.,1e-10))return 21;
    std::vector<polar::Tensor> direction(8,polar::Tensor{});for(auto& x:direction)x[3]=1.;
    auto jv=lin.Jvp(direction);auto jt=lin.Vjp({1.});
    if(jv.size()!=1||jt.size()!=8||!close(jv[0],-1.,1e-9))return 22;
    double sum=0;for(auto x:jt){if(!finite_tensor(x))return 23;sum+=x[3];}if(!close(sum,-1.,1e-9))return 23;
    RayTracer cut(camera,lights);cut.SetBackground(255,255,255);Material white;white.color={255,255,255};
    cut.AddObject<Quad>(Vec3f{-1,-1,1.5f},Vec3f{-1,1,1.5f},Vec3f{1,1,1.5f},Vec3f{1,-1,1.5f},white);
    auto short_path=cut.LinearizePolar(texture,{obs},1).Jvp(direction);
    if(short_path.size()!=1||!close(short_path[0],-.5,1e-9))return 24;
    auto frame=tracer.RenderPolar(texture,obs.incident,obs.reference,0.,1);
    if(frame.width!=camera.width()||frame.height!=camera.height()||frame.intensity.size()!=camera.width()*camera.height()||frame.states.size()!=frame.intensity.size())return 25;
    for(double y:frame.intensity)if(!close(y,.5,1e-9))return 26;
    for(auto s:frame.states)if(!finite_state(s))return 26;
    polar::FitOptions options;auto fit=tracer.FitPolar(texture,{obs},options);
    if(!fit.converged||fit.accepted_steps!=0||fit.objective.size()!=1||!close(fit.objective[0],0.,1e-12)||!close(fit.gradient_inf,0.,1e-10)||!close(fit.normal_residual,0.,1e-10)||fit.texture.data().size()!=8)return 27;
    for(auto t:fit.texture.data())if(!finite_tensor(t))return 27;
    std::puts("API_PROBE_COMPLETE field/ordered-linearization/Jv/JT/scene/camera/fit");
}
