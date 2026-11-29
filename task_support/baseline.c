#include <stdio.h>
#include <float.h>
#include <math.h>
#include <datatypes/scene.h>
#include <accelerators/bvh.h>
int main(void) {
 struct mesh m={0};
 v_arr_add(m.vbuf.vertices,((struct vector){-2,-2,0}));
 v_arr_add(m.vbuf.vertices,((struct vector){2,-2,0}));
 v_arr_add(m.vbuf.vertices,((struct vector){0,2,0}));
 struct poly p={.vertexIndex={0,1,2},.textureIndex={-1,-1,-1},.materialIndex=0};
 v_arr_add(m.polygons,p);m.bvh=build_mesh_bvh(&m);
 struct mesh *meshes=NULL;v_arr_add(meshes,m);
 struct bsdf_buffer b={0};v_arr_add(b.bsdfs,((const struct bsdfNode*)NULL));
 struct instance *instances=NULL;struct instance i=new_mesh_instance(&meshes,0,NULL,NULL);i.bbuf=&b;
 v_arr_add(instances,i);struct bvh *top=build_top_level_bvh(instances);
 struct lightRay front={.start={0,0,2},.direction={0,0,-1}},back={.start={0,0,-2},.direction={0,0,1}};
 struct hitRecord a={.distance=FLT_MAX,.instIndex=-1},z=a;
 int f=traverse_top_level_bvh(instances,top,&front,&a,NULL),g=traverse_top_level_bvh(instances,top,&back,&z,NULL);
 printf("LEGACY_DOUBLE_SIDED front=%d back=%d material=%u\n",f,g,f?a.polygon->materialIndex:999);
 int ok=f&&g&&a.polygon==&meshes[0].polygons[0]&&z.polygon==a.polygon&&fabsf(a.distance-z.distance)<1e-5f;
 destroy_bvh(top);v_arr_free(instances);mesh_free(&meshes[0]);v_arr_free(meshes);v_arr_free(b.bsdfs);
 if(!ok)return 1;puts("BASELINE_PRODUCTION_OK");return 0;
}
