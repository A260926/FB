#define main upstream_main
#include "../tinykaboom.cpp"
#undef main
#include <cassert>
int main(){
 auto a=palette_fire(0),b=palette_fire(1);assert(std::abs(a.x-.4f)<1e-6f&&std::abs(b.x-1.7f)<1e-6f);
 Vec3f hit;assert(sphere_trace(Vec3f(0,0,3),Vec3f(0,0,-1),hit));
 assert(hit.norm()>0&&hit.norm()<=sphere_radius);auto n=distance_field_normal(hit);assert(std::isfinite(n.x)&&std::abs(n.norm()-1)<1e-5f);
 assert(!sphere_trace(Vec3f(3,3,3),Vec3f(1,0,0),hit));
 size_t hits=0;double sum=0;const int w=32,h=24;
 for(int y=0;y<h;y++)for(int x=0;x<w;x++){
  auto dir=Vec3f(x+.5f-w/2.f,-(y+.5f)+h/2.f,-h/(2*std::tan(float(M_PI)/6))).normalize();
  Vec3f p,c(.2f,.7f,.8f);
  if(sphere_trace(Vec3f(0,0,3),dir,p)){++hits;float level=(sphere_radius-p.norm())/noise_amplitude;c=palette_fire((-.2f+level)*2)*std::max(.4f,(Vec3f(10,10,10)-p).normalize()*distance_field_normal(p));}
  for(int k=0;k<3;k++){assert(std::isfinite(c[k]));sum+=c[k];}
 }
 assert(hits>30&&hits<500&&sum>100);
 std::cout<<"BASELINE_TRACE center_hit=1 outside_miss=1 unit_normal=1 COMPLETE\n";
 std::cout<<"BASELINE_FRAME pixels="<<w*h<<" hits="<<hits<<" sum="<<sum<<" COMPLETE\n";
}
