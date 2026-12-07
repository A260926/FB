#include "tiny_gltf_v3.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
int main(void){FILE*f=fopen("fixtures/property.gltf","rb");assert(f);fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);uint8_t*b=malloc((size_t)n);assert(b&&fread(b,1,(size_t)n,f)==(size_t)n);fclose(f);tg3_model m={0};tg3_error_stack e;tg3_error_stack_init(&e);tg3_parse_options o;tg3_parse_options_init(&o);tg3_error_code r=tg3_parse(&m,&e,b,(uint64_t)n,NULL,0,&o);assert(r==TG3_OK);assert(m.materials_count==1&&m.cameras_count==1&&m.animations_count==1);assert(m.animations[0].channels_count==3);assert(fabs(m.materials[0].pbr_metallic_roughness.roughness_factor-.25)<1e-9);assert(m.buffers_count==1&&m.buffers[0].data.count==32);tg3_model_free(&m);tg3_error_stack_free(&e);free(b);puts("BASELINE case_4eefdaaa OK");return 0;}
