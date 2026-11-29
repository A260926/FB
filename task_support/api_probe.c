/* Fixed API consumer; no production algorithm. */
#include <c-ray/c-ray.h>
#include <datatypes/scene.h>
#include <accelerators/bvh.h>
#include <float.h>
#include <math.h>
/* One ordinary front-facing triangle: binds the public statistics entry,
   checks actual hit/miss results and that poisoned counters are reset. */
static int probe_traversal_stats(void) {
 struct mesh mesh={0};
 v_arr_add(mesh.vbuf.vertices,((struct vector){-2,-2,0}));
 v_arr_add(mesh.vbuf.vertices,((struct vector){2,-2,0}));
 v_arr_add(mesh.vbuf.vertices,((struct vector){0,2,0}));
 struct poly poly={.vertexIndex={0,1,2},.textureIndex={-1,-1,-1},.materialIndex=0};
 v_arr_add(mesh.polygons,poly);mesh.bvh=build_mesh_bvh(&mesh);
 struct mesh *meshes=NULL;v_arr_add(meshes,mesh);
 struct bsdf_buffer materials={0};v_arr_add(materials.bsdfs,((const struct bsdfNode*)NULL));
 struct instance *instances=NULL;struct instance instance=new_mesh_instance(&meshes,0,NULL,NULL);instance.bbuf=&materials;
 v_arr_add(instances,instance);struct bvh *top=build_top_level_bvh(instances);
 struct lightRay rays[2]={{.start={0,0,2},.direction={0,0,-1}},
                         {.start={10,10,2},.direction={0,0,-1}}};
 for(int k=0;k<2;k++) {
   struct hitRecord hit={.distance=FLT_MAX,.instIndex=-1}, reference=hit;
   bool reference_found=traverse_top_level_bvh(instances,top,&rays[k],&reference,NULL);
   struct bvh_query_stats stats={(size_t)-1,(size_t)-1,(size_t)-1};
   bool found=traverse_top_level_bvh_stats(instances,top,&rays[k],&hit,NULL,&stats);
   if(found!=(k==0) || found!=reference_found)return 31;
   if(stats.node_tests==(size_t)-1 || stats.triangle_tests==(size_t)-1 || stats.cone_rejects!=0)return 32;
   if(k==0 && (!stats.triangle_tests || hit.polygon!=reference.polygon || fabsf(hit.distance-reference.distance)>1e-5f))return 33;
 }
 destroy_bvh(top);v_arr_free(instances);mesh_free(&meshes[0]);v_arr_free(meshes);v_arr_free(materials.bsdfs);
 return 0;
}
int main(void){
 struct world *w=scene_new();struct cr_scene *s=(struct cr_scene*)w;
 cr_material_set set=cr_scene_new_material_set(s);
 struct cr_shader_node d={.type=cr_bsdf_diffuse};cr_material m=cr_material_set_add(s,set,&d);
 bool value=false;
 if(!cr_material_get_sidedness(s,set,m,&value)||!value)return 21;
 if(!cr_material_set_sidedness(s,set,m,false))return 22;
 if(!cr_material_get_sidedness(s,set,m,&value)||value)return 23;
 if(cr_material_set_sidedness(s,set,-1,true))return 24;
 if(cr_material_get_sidedness(s,set,m,NULL))return 25;
 int stats_result=probe_traversal_stats();if(stats_result)return stats_result;
 scene_destroy(w);return 0;
}
