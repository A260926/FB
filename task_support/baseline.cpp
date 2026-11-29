#include "tiny-gizmo.hpp"
#include <cstdio>
#include <cmath>
#include <stdexcept>
using namespace tinygizmo;
using namespace minalg;
static void need_impl(bool ok,int line) { if(!ok) { std::fprintf(stderr,"baseline assertion line=%d\n",line); throw std::runtime_error("baseline assertion"); } }
#define need(x) need_impl((x),__LINE__)
int main() {
    gizmo_context context; rigid_transform object; gizmo_application_state s{};
    s.viewport_size={640,480}; s.cam.position={0,0,5}; s.cam.orientation={0,0,0,1};
    s.cam.yfov=1; s.cam.near_clip=.1f; s.cam.far_clip=100;
    s.ray_origin={8,8,5}; s.ray_direction={0,0,-1};
    geometry_mesh prior; size_t frames=0,vertices=0,triangles=0; double maxError=0;
    context.render=[&](const geometry_mesh& mesh) {
        ++frames; vertices=mesh.vertices.size(); triangles=mesh.triangles.size(); need(vertices>0 && triangles>0);
        for(const auto& v:mesh.vertices) for(int i=0;i<3;++i) need(std::isfinite(v.position[i]));
        for(const auto& t:mesh.triangles) for(int i=0;i<3;++i) need(t[i]<vertices);
        if(frames==1) prior=mesh;
        else {
            need(mesh.vertices.size()==prior.vertices.size());
            for(size_t j=0;j<vertices;++j) for(int i=0;i<3;++i)
                maxError=std::max(maxError, double(std::abs(mesh.vertices[j].position[i]-prior.vertices[j].position[i]-object.position[i])));
        }
    };
    context.update(s); transform_gizmo("object",context,object); context.draw();
    object.position={2,3,4};
    context.update(s); transform_gizmo("object",context,object); context.draw();
    need(maxError<1e-5 && frames==2); const auto m=object.matrix(); need(m.w.x==2 && m.w.y==3 && m.w.z==4 && m.w.w==1);
    std::printf("LEGACY_TRANSFORM x=%.6f y=%.6f z=%.6f max_error=%.9f\n",object.position.x,object.position.y,object.position.z,maxError);
    std::printf("LEGACY_MESH vertices=%zu triangles=%zu frames=%zu\n",vertices,triangles,frames);
    std::puts("BASELINE_OK");
}
