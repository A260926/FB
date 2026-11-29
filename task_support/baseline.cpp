#include <cstdlib>
#include <cassert>
#include <cmath>
#include <cstdio>
#include "character.h"
#include "database.h"
int main() {
    database db;
    db.bone_positions.resize(4,2); db.bone_velocities.resize(4,2);
    db.bone_rotations.resize(4,2); db.bone_angular_velocities.resize(4,2);
    db.bone_parents.resize(2); db.bone_parents(0)=-1; db.bone_parents(1)=0;
    db.range_starts.resize(1); db.range_stops.resize(1);
    db.range_starts(0)=0; db.range_stops(0)=4;
    db.features.resize(4,1); db.features_offset.resize(1); db.features_scale.resize(1);
    db.features_offset(0)=10; db.features_scale(0)=2;
    db.contact_states.resize(4,0);
    for(int f=0;f<4;f++) {
        db.features(f,0)=float(f);
        db.bone_positions(f,0)=vec3(float(f),0,0); db.bone_positions(f,1)=vec3(0,1,0);
        for(int b=0;b<2;b++) {
            db.bone_rotations(f,b)=quat(); db.bone_velocities(f,b)=vec3();
            db.bone_angular_velocities(f,b)=vec3();
        }
    }
    database_build_bounds(db);
    array1d<float> query(1);query(0)=14;
    int best=-1;float cost=FLT_MAX;database_search(best,cost,db,query,0,0,0);
    assert(best==2 && std::fabs(cost)<1e-6);
    array1d<vec3> gp(2);array1d<quat> gr(2);
    forward_kinematics_full(gp,gr,db.bone_positions(best),db.bone_rotations(best),db.bone_parents);
    assert(std::fabs(gp(1).x-2)<1e-6 && std::fabs(gp(1).y-1)<1e-6);
    array1d<vec3> restp(2);array1d<quat> restr(2);restp(0)=vec3();restp(1)=vec3(0,1,0);restr.set(quat());
    array1d<vec3> vin(1),vout(1);vin(0)=vec3(0,2,0);
    array2d<float> weights(1,1);weights(0,0)=1;
    array2d<unsigned short> indices(1,1);indices(0,0)=1;
    linear_blend_skinning_positions(vout,vin,weights,indices,restp,restr,gp,gr);
    assert(std::fabs(vout(0).x-2)<1e-6 && std::fabs(vout(0).y-2)<1e-6);
    printf("SEARCH frame=%d cost=%.6f\n",best,cost);
    printf("FK child=(%.3f,%.3f,%.3f)\n",gp(1).x,gp(1).y,gp(1).z);
    printf("SKIN vertex=(%.3f,%.3f,%.3f)\n",vout(0).x,vout(0).y,vout(0).z);
    puts("BASELINE_COMPLETE motion_matching_fk_skin");
}
