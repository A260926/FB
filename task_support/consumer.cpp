#include <cstdlib>
#include <cmath>
#include <stdexcept>
#include "motion_route.h"
#include "database.h"
static int fixed_api_probe() {
    database db;
    db.bone_positions.resize(2,1);db.bone_velocities.resize(2,1);
    db.bone_rotations.resize(2,1);db.bone_angular_velocities.resize(2,1);
    db.bone_parents.resize(1);db.bone_parents(0)=-1;
    db.range_starts.resize(1);db.range_stops.resize(1);db.range_starts(0)=0;db.range_stops(0)=2;
    db.features.resize(2,1);db.features.zero();
    db.features_offset.resize(1);db.features_offset(0)=0;db.features_scale.resize(1);db.features_scale(0)=1;
    db.contact_states.resize(2,0);
    for(int i=0;i<2;i++) {
      db.bone_positions(i,0)=vec3(float(i),0,0);db.bone_velocities(i,0)=vec3(1,0,0);
      db.bone_rotations(i,0)=quat();db.bone_angular_velocities(i,0)=vec3();
    }
    motion_route::request q;q.candidates={{1}};q.queries={{0}};
    q.targets={{1,0,0}};q.expansion_budget=32;
    auto r=motion_route::solve(db,{},q);
    if(!r.has_route||!r.optimal||r.frames.size()!=1||r.frames[0]!=1||std::fabs(r.cost)>1e-8) return 1;
    std::vector<vec3> p;std::vector<quat> rot;
    motion_route::sample(db,1,{2,0,0},p,rot);
    if(p.size()!=1||rot.size()!=1||std::fabs(p[0].x-3)>1e-5) return 2;
    return 0;
}
static const int fixed_api_result=[](){int r=fixed_api_probe();if(r)std::exit(80+r);return r;}();
