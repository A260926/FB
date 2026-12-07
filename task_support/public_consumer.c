#include "tiny_gltf_v3.h"
#include "tinygltf_animation_properties.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static unsigned char *readall(size_t *n){FILE*f=fopen("fixtures/property.gltf","rb");assert(f);fseek(f,0,SEEK_END);*n=(size_t)ftell(f);rewind(f);unsigned char*b=malloc(*n);assert(b&&fread(b,1,*n,f)==*n);fclose(f);return b;}
int main(void){size_t n;unsigned char*b=readall(&n);tg3_error_stack e;tg3_error_stack_init(&e);tg3_property_plan*p=NULL;assert(tg3_property_plan_create(b,n,NULL,&p,&e)==TG3_OK);free(b);tg3_property_frame f={0};assert(tg3_property_frame_init(p,&f)==TG3_OK);assert(tg3_property_plan_sample(p,0,1.0,2.0,&f,&e)==TG3_OK);assert(f.material_count==1&&f.camera_count==1);assert(fabs(f.materials[0].base_color_factor[0]-.5)<1e-6);assert(fabs(f.materials[0].base_color_factor[1]-.5)<1e-6);assert(fabs(f.materials[0].roughness_factor-.5)<1e-6);double shaded=f.materials[0].base_color_factor[0]*(1-.5*f.materials[0].roughness_factor);assert(fabs(shaded-.375)<1e-6);assert(tg3_property_plan_sample(p,0,2.0,2.0,&f,&e)==TG3_OK);assert(fabs(f.cameras[0].projection[5]-sqrt(3.0))<1e-5);assert(tg3_property_plan_sample(p,0,0.0,2.0,&f,&e)==TG3_OK);assert(fabs(f.materials[0].base_color_factor[0]-1)<1e-6);tg3_property_frame_uninit(&f);tg3_property_plan_free(p);tg3_error_stack_free(&e);puts("PUBLIC_CONSUMER case_4eefdaaa OK");return 0;}
