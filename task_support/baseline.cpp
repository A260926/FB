#include <iostream>
#include "legacy.hpp"
#include <cassert>
int main(){
 const Material red(Vec3(.7,.3,.2),0,10);
 const std::vector<Sphere> spheres{Sphere(Vec3(0,1,2),1,red)};
 const std::vector<Light> no_lights;
 double t=-1;
 assert(spheres[0].intersect(Ray(Vec3(0,1,-3),Vec3(0,0,1)),t));
 assert(std::abs(t-4)<1e-12);
 double g=-1;
 assert(check_ground_intersection(Ray(Vec3(0,2,0),Vec3(0,-1,0)),g));
 assert(std::abs(g-2)<1e-12);
 Vec3 sky=get_color(Ray(Vec3(0,1,-3),Vec3(0,1,0)),spheres,no_lights,2);
 assert(std::abs(sky.x-.5)<1e-12 && std::abs(sky.y-.7)<1e-12 && std::abs(sky.z-1)<1e-12);
 const std::vector<Light> lights{Light{Vec3(0,1,-3),Vec3(1,1,1),.25,0}};
 Vec3 c=get_color(Ray(Vec3(0,1,-3),Vec3(0,0,1)),spheres,lights,2);
 assert(std::abs(c.x-.35)<1e-12 && std::abs(c.y-.15)<1e-12 && std::abs(c.z-.1)<1e-12);
 Vec3 mirror=get_color(Ray(Vec3(0,1,-3),Vec3(0,0,1)),{Sphere(Vec3(0,1,2),1,Material(Vec3(),1,10))},no_lights,2);
 assert(std::abs(mirror.x-.75)<1e-12 && std::abs(mirror.y-.85)<1e-12 && std::abs(mirror.z-1)<1e-12);
 unsigned char rgb[3]={static_cast<unsigned char>(255*c.x),static_cast<unsigned char>(255*c.y),static_cast<unsigned char>(255*c.z)};
 assert(stbi_write_png(".task-build/baseline.png",1,1,3,rgb,3));
 std::cout<<"LEGACY_BASELINE_COMPLETE sphere_t="<<t<<" ground_t="<<g<<" lit_rgb="<<c.x<<","<<c.y<<","<<c.z<<" mirror_rgb="<<mirror.x<<","<<mirror.y<<","<<mirror.z<<"\n";
}
