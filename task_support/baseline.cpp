#include <cstdio>
#include <cmath>
#include "ray_tracer.hpp"
int main(){
    Camera camera(4.f,90.f,90.f);Lights lights;lights.AddAmbient(1.f);
    RayTracer tracer(camera,lights);tracer.SetBackground(7,11,13);
    Material m;m.color={255,0,0};m.specular=0.f;
    Sphere& s=tracer.AddObject<Sphere>(Vec3f{0,0,4},1.f,m);
    Ray ray(Vec3f{0,0,0},Vec3f{0,0,4});auto hit=s.Intersects(ray);
    if(!hit.is_hit||std::abs(hit.t-3.f)>1e-5)return 2;
    tracer.Trace(0);const auto& image=tracer.image();unsigned red=0,bg=0;
    for(const auto& c:image.data){if(c.x>c.y&&c.x>c.z)++red;if(c.x==7&&c.y==11&&c.z==13)++bg;}
    if(image.width<2||image.height<2||!red||!bg)return 3;
    std::printf("BASELINE Trace frame=%ux%u red=%u background=%u sphere_t=%.3f\n",image.width,image.height,red,bg,hit.t);
}
