#include <stdio.h>
#include <stdlib.h>
#include "mpeg2ivtc.h"
#include "witness_contract.h"
struct state {const struct witness_spec*w;unsigned frames;uint64_t fields;unsigned counts[2];int failed;};
static int reject(struct state*s,const char*what){s->failed=1;fprintf(stderr,"IVTC_API_MISMATCH case=%s frame=%u component=%s\n",s->w->name,s->frames,what);return -1;}
static int emit(void*v,const mpeg2_ivtc_frame_t*f){
 struct state*s=v;const struct witness_spec*w=s->w;
 if(!f||s->frames>=2||f->width!=w->width||f->height!=w->height)return reject(s,"frame_shape");
 unsigned n=s->counts[s->frames];
 if(f->first_field!=s->fields||f->field_count!=n||f->start27!=s->fields*450450||f->end27!=(s->fields+n)*450450)return reject(s,"selected_segment_or_time");
 for(unsigned p=0;p<3;p++){
  if(!f->planes[p])return reject(s,"null_plane");
  unsigned count=p?w->width*w->height/4:w->width*w->height;
  for(unsigned j=0;j<count;j++)if(f->planes[p][j]!=w->color[p]){
   fprintf(stderr,"IVTC_API_PIXEL case=%s plane=%u offset=%u expected=%u actual=%u\n",w->name,p,j,w->color[p],f->planes[p][j]);return reject(s,"pixel");
  }
 }
 s->fields+=n;s->frames++;return 0;
}
static int check(const struct witness_spec*w,int zero_bob){
 FILE*f=fopen(w->path,"rb");if(!f)return 2;
 if(fseek(f,0,SEEK_END)){fclose(f);return 3;}long n=ftell(f);rewind(f);if(n<=0){fclose(f);return 4;}
 unsigned char*p=malloc((size_t)n);if(!p){fclose(f);return 5;}
 if(fread(p,1,(size_t)n,f)!=(size_t)n){free(p);fclose(f);return 5;}fclose(f);
 mpeg2_ivtc_options_t o={zero_bob?0:16384,4,4096};struct state s={w,0,0,{zero_bob?3:2,zero_bob?1:2},0};
 int rc=mpeg2_ivtc(p,(size_t)n,&o,emit,&s);free(p);
 if(rc||s.failed||s.frames!=2||s.fields!=4){fprintf(stderr,"IVTC_API_INCOMPLETE case=%s zero_bob=%d rc=%d frames=%u fields=%llu\n",w->name,zero_bob,rc,s.frames,(unsigned long long)s.fields);return 6;}
 printf("IVTC_API_CONTENT case=%s bob_cost=%u segments=%u+%u frames=2 fields=4 end27=1801800 pixels=PASS\n",w->name,o.bob_cost,s.counts[0],s.counts[1]);return 0;
}
/* Keep the original ten-picture API path as an additional shape/clock check.
 * Its optimum is not certified by this limited check; the finite witnesses above
 * provide the independent selected-segment and complete-pixel assertions. */
struct stream_state {unsigned frames;uint64_t fields;int failed;};
static int stream_emit(void*v,const mpeg2_ivtc_frame_t*f){
 struct stream_state*s=v;
 if(!f||!f->planes[0]||!f->planes[1]||!f->planes[2]||f->width!=64||f->height!=64||f->first_field!=s->fields||f->field_count<1||f->field_count>3||f->start27!=s->fields*450450||f->end27!=(s->fields+f->field_count)*450450){s->failed=1;return -1;}
 if(!s->frames&&(f->planes[0][0]<30||f->planes[0][0]>34)){s->failed=1;return -1;}
 s->fields+=f->field_count;s->frames++;return 0;
}
static int check_stream(void){
 FILE*f=fopen("fixtures/telecine.m2v","rb");if(!f)return 2;
 if(fseek(f,0,SEEK_END)){fclose(f);return 3;}long n=ftell(f);rewind(f);if(n<=0){fclose(f);return 4;}
 uint8_t*p=malloc((size_t)n);if(!p){fclose(f);return 5;}if(fread(p,1,(size_t)n,f)!=(size_t)n){free(p);fclose(f);return 5;}fclose(f);
 mpeg2_ivtc_options_t o={16384,4,4096};struct stream_state s={0,0,0};int rc=mpeg2_ivtc(p,(size_t)n,&o,stream_emit,&s);free(p);
 if(rc||s.failed||!s.frames||s.frames>20||s.fields!=20)return 6;
 printf("IVTC_API_STREAM frames=%u fields=20 end27=9009000 shape_clock=PASS\n",s.frames);return 0;
}
int main(void){int r=check(&witness_specs[0],0);if(!r)r=check(&witness_specs[0],1);if(!r)r=check(&witness_specs[1],0);return r?r:check_stream();}
