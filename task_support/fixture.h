#ifndef TASK_H261_FIXTURE
#define TASK_H261_FIXTURE
#include "h261_decl.h"
#include <stdint.h>
void h261_init_frame(h261_frame_t*,Int32,Int32);
void h261_deinit_frame(h261_frame_t*);
static h261_context_t *make_context(int format){
 int w=format==H261_SOURCE_FORMAT_CIF?352:176,h=format==H261_SOURCE_FORMAT_CIF?288:144;
 h261_context_t*c=calloc(1,sizeof(*c));if(!c)return NULL;c->i_source_format=format;
 h261_init_frame(&c->s_current_frame,w,h);h261_init_frame(&c->s_reconstructed_frame,w,h);h261_init_frame(&c->s_reference_frame,w,h);
 h261_bitstream_init(&c->s_bitstream,0x100000);
 c->ps_mb_cache=calloc((size_t)rgi16_mb_dim[format][0]*rgi16_mb_dim[format][1],sizeof(h261_mb_cache_t));
 h261_initialize_pixelop_functions();h261_initialize_transform_functions();h261_init_ratectrl(c,10,0,0,H261_RATECTRL_MODE_QUANT);return c;
}
static void prepare_picture(h261_context_t*c,int frame){
 int w=c->s_current_frame.i_width,h=c->s_current_frame.i_height;
 for(int y=0;y<h;y++)for(int x=0;x<w;x++)c->s_current_frame.pui8_Y[y*w+x]=(uint8_t)(24+((x/11+y/9+frame)%12)*16);
 memset(c->s_current_frame.pui8_Cb,96,(size_t)w*h/4);memset(c->s_current_frame.pui8_Cr,160,(size_t)w*h/4);
 h261_picture_parameters_t p={0};p.i_frame_num=frame;p.i_source_format=c->i_source_format;p.i_frame_type=frame?H261_FRAME_TYPE_INTER:H261_FRAME_TYPE_INTRA;
 h261_ratectrl_init_picture(c,&p);h261_init_picture(c,&p);
}
static void free_context(h261_context_t*c){
 h261_bitstream_deinit(&c->s_bitstream);h261_deinit_frame(&c->s_current_frame);h261_deinit_frame(&c->s_reconstructed_frame);h261_deinit_frame(&c->s_reference_frame);free(c->ps_mb_cache);free(c);
}
#endif
