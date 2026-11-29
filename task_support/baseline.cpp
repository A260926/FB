#include <cassert>
#include <cstdio>
#include <tinynurbs/tinynurbs.h>
int main() {
    tinynurbs::RationalSurface<float> s;
    s.degree_u=s.degree_v=1;
    s.knots_u=s.knots_v={0,0,1,1};
    s.control_points={2,2,{glm::vec3(0,0,0),glm::vec3(0,1,0),glm::vec3(1,0,0),glm::vec3(1,1,1)}};
    s.weights={2,2,{1,3,2,4}};
    const auto dv=tinynurbs::surfaceDerivatives(s,2,0.45f,0.35f);
    const float h=0.01f;
    const auto finite=(tinynurbs::surfacePoint(s,0.45f+h,0.35f)-tinynurbs::surfacePoint(s,0.45f-h,0.35f))/(2*h);
    assert(glm::length(dv(1,0)-finite)<0.001f);
    assert(glm::length(dv(2,0))>0.1f);
    auto refined=tinynurbs::surfaceKnotInsertU(s,0.4f);
    assert(refined.knots_u.size()==5 && refined.knots_v==s.knots_v);
    float maxdiff=0;
    for(int i=0;i<=8;i++) for(int j=0;j<=8;j++){
        const float u=i/8.0f,v=j/8.0f;
        const float d=glm::length(tinynurbs::surfacePoint(s,u,v)-tinynurbs::surfacePoint(refined,u,v));
        if(d>maxdiff) maxdiff=d;
    }
    assert(maxdiff<1e-6f);
    std::printf("insert_u_knots=%zu max_grid_diff=%g derivatives_order_2_checked=1\n",refined.knots_u.size(),maxdiff);
}
