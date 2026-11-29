#include <assert.h>
#include <stdio.h>
#define VOXELIZER_IMPLEMENTATION
#include "voxelizer.h"
int main(void) {
    vx_mesh_t *m=vx_mesh_alloc(3,3);
    m->vertices[0]=(vx_vertex_t){ .x=-0.6f,.y=0.1f,.z=0 };
    m->vertices[1]=(vx_vertex_t){ .x=1.6f,.y=0.1f,.z=0 };
    m->vertices[2]=(vx_vertex_t){ .x=0.3f,.y=1.4f,.z=0 };
    for(int i=0;i<3;++i) m->indices[i]=i;
    vx_point_cloud_t *p=vx_voxelize_pc(m,1,1,1,0.01f);
    assert(p && p->nvertices>0);
    for(size_t i=0;i<p->nvertices;++i) assert(p->vertices[i].z==0);
    vx_point_cloud_free(p); vx_mesh_free(m);
    m=vx_color_mesh_alloc(3,3);
    m->vertices[0]=(vx_vertex_t){.x=-1.0f,.y=-1.0f,.z=-1.0f};
    m->vertices[1]=(vx_vertex_t){.x=1.0f,.y=-0.7f,.z=0.75f};
    m->vertices[2]=(vx_vertex_t){.x=-0.5f,.y=1.0f,.z=0.2f};
    for(int i=0;i<3;++i) { m->indices[i]=i; m->colors[i].r=1.0f; }
    unsigned int *g=vx_voxelize_snap_3dgrid(m,5,4,3);
    int hits=0, gaps=0;
    for(int i=0;i<60;++i) {
        if(!g[i]) ++gaps;
        else {
            assert((g[i]>>24)==255 && (g[i]&255)>=250);
            ++hits;
        }
    }
    assert(hits>0 && gaps>0);
    free(g); vx_mesh_free(m);
    puts("BASELINE mesh-to-point-cloud=ok rgba8-layout=ok");
}
