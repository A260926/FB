#ifndef STREAM_WIRE_H
#define STREAM_WIRE_H
#include <yara.h>
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
struct wire {
 const unsigned char* bytes; size_t size, pos, chunk;
 uint64_t origin;
 unsigned char scratch[256];
 YR_MEMORY_BLOCK block;
 YR_MEMORY_BLOCK_ITERATOR it;
};
struct observed { int callbacks, lit, rx; int64_t lit_at, rx_at, rx_len; };
static const uint8_t* wire_fetch(YR_MEMORY_BLOCK *b){return ((struct wire*)b->context)->scratch;}
static YR_MEMORY_BLOCK* wire_next(YR_MEMORY_BLOCK_ITERATOR *it){
 struct wire *w=it->context;
 memset(w->scratch,0xd5,sizeof(w->scratch)); /* invalidate the prior block */
 it->last_error=ERROR_SUCCESS;
 if(w->pos==w->size)return NULL;
 size_t n=w->size-w->pos;if(n>w->chunk)n=w->chunk;
 memcpy(w->scratch,w->bytes+w->pos,n);
 w->block.base=w->origin+w->pos;w->block.size=n;w->pos+=n;return &w->block;
}
static YR_MEMORY_BLOCK* wire_first(YR_MEMORY_BLOCK_ITERATOR* it){struct wire*w=it->context;w->pos=0;return wire_next(it);}
static uint64_t wire_size(YR_MEMORY_BLOCK_ITERATOR* it){return ((struct wire*)it->context)->size;}
static void wire_init(struct wire*w,const unsigned char*bytes,size_t size,size_t chunk,uint64_t origin){
 assert(chunk>0&&chunk<=sizeof(w->scratch));memset(w,0,sizeof(*w));
 w->bytes=bytes;w->size=size;w->chunk=chunk;w->origin=origin;
 w->block.context=w;w->block.fetch_data=wire_fetch;
 w->it.context=w;w->it.first=wire_first;w->it.next=wire_next;w->it.file_size=wire_size;
}
static int wire_callback(YR_SCAN_CONTEXT*ctx,int msg,void*data,void*user){
 struct observed*o=user;
 if(msg==CALLBACK_MSG_RULE_MATCHING){
  ++o->callbacks;YR_STRING*s;YR_MATCH*m;YR_RULE*rule=data;
  yr_rule_strings_foreach(rule,s){
   yr_string_matches_foreach(ctx,s,m){
    if(strcmp(s->identifier,"$lit")==0){++o->lit;o->lit_at=m->base+m->offset;}
    if(strcmp(s->identifier,"$rx")==0){++o->rx;o->rx_at=m->base+m->offset;o->rx_len=m->match_length;}
   }
  }
 }
 return CALLBACK_CONTINUE;
}
static YR_RULES* wire_rules(void){
 YR_COMPILER*c=NULL;YR_RULES*r=NULL;assert(yr_compiler_create(&c)==ERROR_SUCCESS);
 assert(yr_compiler_add_string(c,"rule observed { strings: $lit=\"SYNTHETIC\" $rx=/A[bc]*Z/ condition: #lit >= 0 and #rx >= 0 }",NULL)==0);
 assert(yr_compiler_get_rules(c,&r)==ERROR_SUCCESS);yr_compiler_destroy(c);return r;
}
static struct observed wire_scan(YR_SCANNER*s,const unsigned char*p,size_t n,size_t chunk,uint64_t origin){
 struct wire w;struct observed o={0};wire_init(&w,p,n,chunk,origin);
 yr_scanner_set_callback(s,wire_callback,&o);assert(yr_scanner_scan_mem_blocks(s,&w.it)==ERROR_SUCCESS);return o;
}
#endif
