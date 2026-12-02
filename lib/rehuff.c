/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE OggTheora SOFTWARE CODEC SOURCE CODE.   *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 * THE Theora SOURCE CODE IS COPYRIGHT (C) 2002-2025                *
 * by the Xiph.Org Foundation and contributors                      *
 * https://www.xiph.org/                                            *
 *                                                                  *
 ********************************************************************

  function: direct Huffman codebook rewriting for compressed Theora
            packets, without decoding pixels or re-encoding them

 ********************************************************************/

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ogg/ogg.h>

#include "theora/rehuff.h"
#include "decint.h"
#include "huffdec.h"
#include "huffenc.h"
#include "enquant.h"
#include "huffman.h"



/*The external (spec) DCT token -> decoder-internal token map.
  This is a copy of OC_DCT_TOKEN_MAP in lib/huffdec.c: the setup tree
  unpacker expands some external tokens into several internal leaves so
  that part of their extra bits can be folded into the Huffman decode.
  The rewriter only needs the inverse mapping (internal token -> external
  32-symbol index) to address the target codebook.*/
static const unsigned char REH_TOKEN_MAP[TH_NDCT_TOKENS]={
  15,16,17,88,80, 1, 0,48,14,56,
  57,58,59,60,62,64,66,68,72, 2,
   4, 6, 8,18,20,22,24,26,32,12,
  28,40
};

/*For each external token, the number of folded extra bits (log2 of the
  number of expanded internal leaves).  Copy of
  OC_DCT_TOKEN_MAP_LOG_NENTRIES in lib/huffdec.c.*/
static const unsigned char REH_TOKEN_NEB[TH_NDCT_TOKENS]={
  0,0,0,2,3,0,0,3,0,0,
  0,0,0,1,1,1,1,2,3,1,
  1,1,2,1,1,1,1,1,3,1,
  2,3
};

/*Number of still-unfolded extra bits read after an internal token with
  id < 15.  Copy of OC_INTERNAL_DCT_TOKEN_EXTRA_BITS in lib/decode.c.*/
static const unsigned char REH_INTERNAL_EB[15]={
  12,4,3,3,4,4,5,5,8,8,8,8,3,3,6
};

/*Pack the fields of an internal token code word.  Copy of the macros and
  OC_DCT_CODE_WORD table in lib/decode.c; the EOB/zero-run fields drive
  the exact same coefficient-position state machine as the decoder.*/
#define REH_CW_RLEN_SHIFT  (0)
#define REH_CW_EOB_SHIFT   (8)
#define REH_CW_FLIP_BIT    (20)
#define REH_CW_MAG_SHIFT   (21)
#define REH_CW_PACK(_eobs,_rlen,_mag,_flip) \
 ((_eobs)<<REH_CW_EOB_SHIFT| \
 (_rlen)<<REH_CW_RLEN_SHIFT| \
 (_flip)<<REH_CW_FLIP_BIT| \
 ((_mag)-(_flip))*(1<<REH_CW_MAG_SHIFT))
#define REH_CW_FINISH (0)
#define REH_EOB_FINISH ((ptrdiff_t)((size_t)-1>>1))

static const ogg_int32_t REH_CW[92]={
  REH_CW_FINISH,
  REH_CW_PACK(16, 0,  0,0),
  REH_CW_PACK( 0, 0, 13,0),
  REH_CW_PACK( 0, 0, 13,1),
  REH_CW_PACK( 0, 0, 21,0),
  REH_CW_PACK( 0, 0, 21,1),
  REH_CW_PACK( 0, 0, 37,0),
  REH_CW_PACK( 0, 0, 37,1),
  REH_CW_PACK( 0, 0, 69,0),
  REH_CW_PACK( 0, 0,325,0),
  REH_CW_PACK( 0, 0, 69,1),
  REH_CW_PACK( 0, 0,325,1),
  REH_CW_PACK( 0,10, +1,0),
  REH_CW_PACK( 0,10, -1,0),
  REH_CW_PACK( 0, 0,  0,1),
  REH_CW_PACK( 1, 0,  0,0),
  REH_CW_PACK( 2, 0,  0,0),
  REH_CW_PACK( 3, 0,  0,0),
  REH_CW_PACK( 0, 1, +1,0),
  REH_CW_PACK( 0, 1, -1,0),
  REH_CW_PACK( 0, 2, +1,0),
  REH_CW_PACK( 0, 2, -1,0),
  REH_CW_PACK( 0, 3, +1,0),
  REH_CW_PACK( 0, 3, -1,0),
  REH_CW_PACK( 0, 4, +1,0),
  REH_CW_PACK( 0, 4, -1,0),
  REH_CW_PACK( 0, 5, +1,0),
  REH_CW_PACK( 0, 5, -1,0),
  REH_CW_PACK( 0, 1, +2,0),
  REH_CW_PACK( 0, 1, +3,0),
  REH_CW_PACK( 0, 1, -2,0),
  REH_CW_PACK( 0, 1, -3,0),
  REH_CW_PACK( 0, 6, +1,0),
  REH_CW_PACK( 0, 7, +1,0),
  REH_CW_PACK( 0, 8, +1,0),
  REH_CW_PACK( 0, 9, +1,0),
  REH_CW_PACK( 0, 6, -1,0),
  REH_CW_PACK( 0, 7, -1,0),
  REH_CW_PACK( 0, 8, -1,0),
  REH_CW_PACK( 0, 9, -1,0),
  REH_CW_PACK( 0, 2, +2,0),
  REH_CW_PACK( 0, 3, +2,0),
  REH_CW_PACK( 0, 2, +3,0),
  REH_CW_PACK( 0, 3, +3,0),
  REH_CW_PACK( 0, 2, -2,0),
  REH_CW_PACK( 0, 3, -2,0),
  REH_CW_PACK( 0, 2, -3,0),
  REH_CW_PACK( 0, 3, -3,0),
  REH_CW_PACK( 0, 0,  0,1),
  REH_CW_PACK( 0, 1,  0,0),
  REH_CW_PACK( 0, 2,  0,0),
  REH_CW_PACK( 0, 3,  0,0),
  REH_CW_PACK( 0, 4,  0,0),
  REH_CW_PACK( 0, 5,  0,0),
  REH_CW_PACK( 0, 6,  0,0),
  REH_CW_PACK( 0, 7,  0,0),
  REH_CW_PACK( 0, 0, +1,0),
  REH_CW_PACK( 0, 0, -1,0),
  REH_CW_PACK( 0, 0, +2,0),
  REH_CW_PACK( 0, 0, -2,0),
  REH_CW_PACK( 0, 0, +3,0),
  REH_CW_PACK( 0, 0, -3,0),
  REH_CW_PACK( 0, 0, +4,0),
  REH_CW_PACK( 0, 0, -4,0),
  REH_CW_PACK( 0, 0, +5,0),
  REH_CW_PACK( 0, 0, -5,0),
  REH_CW_PACK( 0, 0, +6,0),
  REH_CW_PACK( 0, 0, -6,0),
  REH_CW_PACK( 0, 0, +7,0),
  REH_CW_PACK( 0, 0, +8,0),
  REH_CW_PACK( 0, 0, -7,0),
  REH_CW_PACK( 0, 0, -8,0),
  REH_CW_PACK( 0, 0, +9,0),
  REH_CW_PACK( 0, 0,+10,0),
  REH_CW_PACK( 0, 0,+11,0),
  REH_CW_PACK( 0, 0,+12,0),
  REH_CW_PACK( 0, 0, -9,0),
  REH_CW_PACK( 0, 0,-10,0),
  REH_CW_PACK( 0, 0,-11,0),
  REH_CW_PACK( 0, 0,-12,0),
  REH_CW_PACK( 8, 0,  0,0),
  REH_CW_PACK( 9, 0,  0,0),
  REH_CW_PACK(10, 0,  0,0),
  REH_CW_PACK(11, 0,  0,0),
  REH_CW_PACK(12, 0,  0,0),
  REH_CW_PACK(13, 0,  0,0),
  REH_CW_PACK(14, 0,  0,0),
  REH_CW_PACK(15, 0,  0,0),
  REH_CW_PACK( 4, 0,  0,0),
  REH_CW_PACK( 5, 0,  0,0),
  REH_CW_PACK( 6, 0,  0,0),
  REH_CW_PACK( 7, 0,  0,0)
};

/*The fixed syntax Huffman trees used for super-block/block runs, macro
  block modes and motion-vector components.  Copied verbatim from
  lib/decode.c (they are already in the collapsed-tree representation
  understood by rb_huff()).*/
static const ogg_int16_t REH_SB_RUN_TREE[22]={
  4,
   -(1<<8|1),-(1<<8|1),-(1<<8|1),-(1<<8|1),
   -(1<<8|1),-(1<<8|1),-(1<<8|1),-(1<<8|1),
   -(3<<8|2),-(3<<8|2),-(3<<8|3),-(3<<8|3),
   -(4<<8|4),-(4<<8|5),-(4<<8|2<<4|6-6),17,
    2,
     -(2<<8|2<<4|10-6),-(2<<8|2<<4|14-6),-(2<<8|4<<4|18-6),
     -(2<<8|12<<4|34-6)
};

static const ogg_int16_t REH_BLOCK_RUN_TREE[61]={
    5,
     -(2<<8|1),-(2<<8|1),-(2<<8|1),-(2<<8|1),
     -(2<<8|1),-(2<<8|1),-(2<<8|1),-(2<<8|1),
     -(2<<8|2),-(2<<8|2),-(2<<8|2),-(2<<8|2),
     -(2<<8|2),-(2<<8|2),-(2<<8|2),-(2<<8|2),
     -(3<<8|3),-(3<<8|3),-(3<<8|3),-(3<<8|3),
     -(3<<8|4),-(3<<8|4),-(3<<8|4),-(3<<8|4),
     -(4<<8|5),-(4<<8|5),-(4<<8|6),-(4<<8|6),
     33,       36,       39,       44,
      1,-(1<<8|7),-(1<<8|8),
      1,-(1<<8|9),-(1<<8|10),
      2,-(2<<8|11),-(2<<8|12),-(2<<8|13),-(2<<8|14),
      4,
       -(4<<8|15),-(4<<8|16),-(4<<8|17),-(4<<8|18),
       -(4<<8|19),-(4<<8|20),-(4<<8|21),-(4<<8|22),
       -(4<<8|23),-(4<<8|24),-(4<<8|25),-(4<<8|26),
       -(4<<8|27),-(4<<8|28),-(4<<8|29),-(4<<8|30)
  };

static const ogg_int16_t REH_VLC_MODE_TREE[26]={
  4,
   -(1<<8|0),-(1<<8|0),-(1<<8|0),-(1<<8|0),
   -(1<<8|0),-(1<<8|0),-(1<<8|0),-(1<<8|0),
   -(2<<8|1),-(2<<8|1),-(2<<8|1),-(2<<8|1),
   -(3<<8|2),-(3<<8|2),-(4<<8|3),17,
    3,
     -(1<<8|4),-(1<<8|4),-(1<<8|4),-(1<<8|4),
     -(2<<8|5),-(2<<8|5),-(3<<8|6),-(3<<8|7)
};

static const ogg_int16_t REH_CLC_MODE_TREE[9]={
  3,
   -(3<<8|0),-(3<<8|1),-(3<<8|2),-(3<<8|3),
   -(3<<8|4),-(3<<8|5),-(3<<8|6),-(3<<8|7)
};

static const ogg_int16_t REH_VLC_MV_TREE[101]={
  5,
   -(3<<8|32+0),-(3<<8|32+0),-(3<<8|32+0),-(3<<8|32+0),
   -(3<<8|32+1),-(3<<8|32+1),-(3<<8|32+1),-(3<<8|32+1),
   -(3<<8|32-1),-(3<<8|32-1),-(3<<8|32-1),-(3<<8|32-1),
   -(4<<8|32+2),-(4<<8|32+2),-(4<<8|32-2),-(4<<8|32-2),
   -(4<<8|32+3),-(4<<8|32+3),-(4<<8|32-3),-(4<<8|32-3),
   33,          36,          39,          42,
   45,          50,          55,          60,
   65,          74,          83,          92,
    1,-(1<<8|32+4),-(1<<8|32-4),
    1,-(1<<8|32+5),-(1<<8|32-5),
    1,-(1<<8|32+6),-(1<<8|32-6),
    1,-(1<<8|32+7),-(1<<8|32-7),
    2,-(2<<8|32+8),-(2<<8|32-8),-(2<<8|32+9),-(2<<8|32-9),
    2,-(2<<8|32+10),-(2<<8|32-10),-(2<<8|32+11),-(2<<8|32-11),
    2,-(2<<8|32+12),-(2<<8|32-12),-(2<<8|32+13),-(2<<8|32-13),
    2,-(2<<8|32+14),-(2<<8|32-14),-(2<<8|32+15),-(2<<8|32-15),
    3,
     -(3<<8|32+16),-(3<<8|32-16),-(3<<8|32+17),-(3<<8|32-17),
     -(3<<8|32+18),-(3<<8|32-18),-(3<<8|32+19),-(3<<8|32-19),
    3,
     -(3<<8|32+20),-(3<<8|32-20),-(3<<8|32+21),-(3<<8|32-21),
     -(3<<8|32+22),-(3<<8|32-22),-(3<<8|32+23),-(3<<8|32-23),
    3,
     -(3<<8|32+24),-(3<<8|32-24),-(3<<8|32+25),-(3<<8|32-25),
     -(3<<8|32+26),-(3<<8|32-26),-(3<<8|32+27),-(3<<8|32-27),
    3,
     -(3<<8|32+28),-(3<<8|32-28),-(3<<8|32+29),-(3<<8|32-29),
     -(3<<8|32+30),-(3<<8|32-30),-(3<<8|32+31),-(3<<8|32-31)
};

static const ogg_int16_t REH_CLC_MV_TREE[65]={
  6,
   -(6<<8|32 +0),-(6<<8|32 -0),-(6<<8|32 +1),-(6<<8|32 -1),
   -(6<<8|32 +2),-(6<<8|32 -2),-(6<<8|32 +3),-(6<<8|32 -3),
   -(6<<8|32 +4),-(6<<8|32 -4),-(6<<8|32 +5),-(6<<8|32 -5),
   -(6<<8|32 +6),-(6<<8|32 -6),-(6<<8|32 +7),-(6<<8|32 -7),
   -(6<<8|32 +8),-(6<<8|32 -8),-(6<<8|32 +9),-(6<<8|32 -9),
   -(6<<8|32+10),-(6<<8|32-10),-(6<<8|32+11),-(6<<8|32-11),
   -(6<<8|32+12),-(6<<8|32-12),-(6<<8|32+13),-(6<<8|32-13),
   -(6<<8|32+14),-(6<<8|32-14),-(6<<8|32+15),-(6<<8|32-15),
   -(6<<8|32+16),-(6<<8|32-16),-(6<<8|32+17),-(6<<8|32-17),
   -(6<<8|32+18),-(6<<8|32-18),-(6<<8|32+19),-(6<<8|32-19),
   -(6<<8|32+20),-(6<<8|32-20),-(6<<8|32+21),-(6<<8|32-21),
   -(6<<8|32+22),-(6<<8|32-22),-(6<<8|32+23),-(6<<8|32-23),
   -(6<<8|32+24),-(6<<8|32-24),-(6<<8|32+25),-(6<<8|32-25),
   -(6<<8|32+26),-(6<<8|32-26),-(6<<8|32+27),-(6<<8|32-27),
   -(6<<8|32+28),-(6<<8|32-28),-(6<<8|32+29),-(6<<8|32-29),
   -(6<<8|32+30),-(6<<8|32-30),-(6<<8|32+31),-(6<<8|32-31)
};

/*Mode alphabets for schemes 1..6; copy of OC_MODE_ALPHABETS in
  lib/decode.c.  Row 6 is the identity ordering used by scheme 0.*/
static const unsigned char REH_MODE_ALPHABETS[7][8]={
  {3,4,2,0,1,5,6,7},
  {3,4,2,0,5,1,6,7},
  {3,2,0,4,1,5,6,7},
  {3,2,0,4,5,1,6,7},
  {0,4,2,3,1,5,6,7},
  {0,5,2,3,4,1,6,7},
  {0,1,2,3,4,5,6,7}
};

/*Hilbert ordering of the four macro blocks inside a super block;
  copy of OC_MB_MAP in lib/internal.c.*/
static const unsigned char REH_MB_MAP[2][2]={{0,3},{1,2}};

/*The 4x4 Hilbert curve mapping of (block row,block column) within a
  super block to (macro block,block within macro block); copy of
  SB_MAP in lib/state.c.*/
static const int REH_SB_MAP[4][4][2]={
  {{0,0},{0,1},{3,2},{3,3}},
  {{0,3},{0,2},{3,1},{3,0}},
  {{1,0},{1,3},{2,0},{2,3}},
  {{1,1},{1,2},{2,1},{2,2}}
};



/*Macro-block coding mode values (bitstream constants from lib/state.h).*/
#define REH_MODE_INVALID        (-1)
#define REH_MODE_INTER_NOMV     (0)
#define REH_MODE_INTRA          (1)
#define REH_MODE_INTER_MV       (2)
#define REH_MODE_INTER_MV_LAST  (3)
#define REH_MODE_INTER_MV_LAST2 (4)
#define REH_MODE_GOLDEN_NOMV    (5)
#define REH_MODE_GOLDEN_MV      (6)
#define REH_MODE_INTER_MV_FOUR  (7)



/*A strict MSB-first bit reader over the input packet.  Unlike the
  production reader it never fabricates bits past the end of the
  packet, so truncation is reported as an error.*/
typedef struct{
  const unsigned char *data;
  size_t                bytes;
  size_t                pos;   /*bits consumed*/
  int                   err;
}reh_rb;

static void rb_init(reh_rb *_b,const unsigned char *_data,size_t _bytes){
  _b->data=_data;_b->bytes=_bytes;_b->pos=0;_b->err=0;
}

static int rb_read(reh_rb *_b,int _n){
  unsigned v=0;
  int i;
  if(_n<0||_n>32){_b->err=1;return 0;}
  if(_b->pos+(size_t)_n>_b->bytes*8){_b->err=1;return 0;}
  for(i=0;i<_n;i++){
    size_t bp=_b->pos++;
    int bit=(_b->data[bp>>3]>>(7-(int)(bp&7)))&1;
    v=(v<<1)|(unsigned)bit;
  }
  return (int)v;
}

static int rb_read1(reh_rb *_b){return rb_read(_b,1);}

/*Reads a collapsed-tree lookup index.  Unlike rb_read() this is a
  speculative lookahead read: a collapsed node may inspect more bits
  than the selected leaf actually consumes (the surplus bits are future
  stream bits that the leaf-depth rewind below gives back).  At the end
  of the packet missing lookahead bits read as zero, matching the
  production decoder's window refill; the strict rb_read() calls for
  real fields and extra bits still reject truncation.*/
static int rb_read_lookahead(reh_rb *_b,int _n){
  unsigned v=0;
  int i;
  for(i=0;i<_n;i++){
    size_t bp=_b->pos++;
    int bit=(bp<_b->bytes*8)?(int)((_b->data[bp>>3]>>(7-(int)(bp&7)))&1):0;
    v=(v<<1)|(unsigned)bit;
  }
  return (int)v;
}

/*Decodes one token from a collapsed Huffman tree (the same packed
  representation built by oc_huff_tree_collapse()).  Returns the leaf
  token (0..255), or -1 on error.  *_consumed receives the exact number
  of stream bits consumed, accounting for duplicated lookahead leaves.*/
static int rb_huff(reh_rb *_b,const ogg_int16_t *_tree,size_t *_consumed){
  size_t start=_b->pos;
  int    node=0;
  for(;;){
    int n=_tree[node];
    size_t node_pos=_b->pos;
    int idx;
    ogg_int16_t child;
    if(n<=0||n>16){_b->err=1;return -1;}
    idx=rb_read_lookahead(_b,n);
    child=_tree[node+1+idx];
    if(child<=0){
      int leaf=(int)(-child);
      int depth=leaf>>8;
      int token=leaf&255;
      if(depth<0||depth>n){_b->err=1;return -1;}
      _b->pos=node_pos+(size_t)depth;
      if(_consumed)*_consumed=_b->pos-start;
      return token;
    }
    node=(int)child;
  }
}

/*A dynamic MSB-first bit writer, bit-compatible with oggpackB_write():
  the low _n bits of _value are emitted with the most significant of
  those bits first.  The final partial byte is zero padded.*/
typedef struct{
  unsigned char *buf;
  size_t         len;
  size_t         cap;
  unsigned       cur;
  int            curbits;
}reh_bw;

static int bw_reserve(reh_bw *_w,size_t _extra){
  if(_w->len+(_w->curbits?1:0)+_extra<=_w->cap)return 0;
  {
    size_t ncap=_w->cap?_w->cap*2:256;
    unsigned char *nb;
    while(ncap<_w->len+_extra+1)ncap*=2;
    nb=(unsigned char*)realloc(_w->buf,ncap);
    if(nb==NULL)return -1;
    _w->buf=nb;_w->cap=ncap;
  }
  return 0;
}

static int bw_write(reh_bw *_w,unsigned _value,int _n){
  int i;
  if(_n<0||_n>32)return -1;
  for(i=_n-1;i>=0;i--){
    int bit=(_value>>i)&1;
    if(_w->curbits==0){
      if(bw_reserve(_w,1))return -1;
      _w->cur=0;
    }
    _w->cur=(unsigned char)((_w->cur<<1)|(unsigned)bit);
    if(++_w->curbits==8){
      _w->buf[_w->len++]=_w->cur;
      _w->curbits=0;_w->cur=0;
    }
  }
  return 0;
}

/*Copies _n bits starting at absolute bit position _pos of _src into the
  writer, preserving their order.*/
static int bw_copy_bits(reh_bw *_w,const unsigned char *_src,
 size_t _pos,size_t _n){
  size_t i;
  for(i=0;i<_n;i++){
    size_t bp=_pos+i;
    int bit=(_src[bp>>3]>>(7-(int)(bp&7)))&1;
    if(bw_write(_w,(unsigned)bit,1))return -1;
  }
  return 0;
}

static size_t bw_finish(reh_bw *_w){
  if(_w->curbits>0){
    _w->cur=(unsigned char)(_w->cur<<(8-_w->curbits));
    if(bw_reserve(_w,1)==0)_w->buf[_w->len++]=_w->cur;
    _w->curbits=0;_w->cur=0;
  }
  return _w->len;
}

static void bw_clear(reh_bw *_w){
  free(_w->buf);
  memset(_w,0,sizeof(*_w));
}



/*Frame geometry derived from th_info, using the same fragment and super
  block formulas as oc_state_frarray_init()/oc_sb_create_plane_mapping()
  /oc_mb_create_mapping() in lib/state.c.*/
typedef struct{
  int            nhf[3];
  int            nvf[3];
  int            nf[3];
  unsigned       nsbs[3];
  unsigned       sboff[3];
  unsigned       nsbs_tot;
  size_t         nfrags;
  unsigned       nmbs;
  unsigned char *quad_valid;  /*nsbs_tot*/
  int           *sbmap;       /*nsbs_tot*4*4, -1 = invalid*/
  unsigned char *mb_valid;    /*nmbs*/
  int           *mbmap;       /*nmbs*3*4, -1 = invalid*/
}reh_geom;

static void geom_clear(reh_geom *_g){
  free(_g->quad_valid);
  free(_g->sbmap);
  free(_g->mb_valid);
  free(_g->mbmap);
  memset(_g,0,sizeof(*_g));
}

static int geom_init(reh_geom *_g,const th_info *_info){
  int yhf,yvf,hdec,vdec,chf,cvf;
  ptrdiff_t yfrags,cfrags;
  unsigned yhsbs,yvsbs,chsbs,cvsbs,ysbs,csbs,sbi;
  int pf=_info->pixel_fmt;
  memset(_g,0,sizeof(*_g));
  if(pf<0||pf>TH_PF_444||pf==TH_PF_RSVD)return -1;
  if(_info->frame_width<=0||_info->frame_height<=0)return -1;
  yhf=_info->frame_width>>3;
  yvf=_info->frame_height>>3;
  hdec=!(pf&1);
  vdec=!(pf&2);
  chf=(yhf+hdec)>>hdec;
  cvf=(yvf+vdec)>>vdec;
  if(yhf<=0||yvf<=0||chf<=0||cvf<=0)return -1;
  yfrags=(ptrdiff_t)yhf*yvf;
  cfrags=(ptrdiff_t)chf*cvf;
  if(yfrags>(ptrdiff_t)((size_t)1<<30)||cfrags>(ptrdiff_t)((size_t)1<<30))return -1;
  _g->nhf[0]=yhf;_g->nvf[0]=yvf;_g->nf[0]=(int)yfrags;
  _g->nhf[1]=_g->nhf[2]=chf;
  _g->nvf[1]=_g->nvf[2]=cvf;
  _g->nf[1]=_g->nf[2]=(int)cfrags;
  yhsbs=(unsigned)((yhf+3)>>2);yvsbs=(unsigned)((yvf+3)>>2);
  chsbs=(unsigned)((chf+3)>>2);cvsbs=(unsigned)((cvf+3)>>2);
  ysbs=yhsbs*yvsbs;csbs=chsbs*cvsbs;
  _g->nsbs[0]=ysbs;_g->nsbs[1]=_g->nsbs[2]=csbs;
  _g->sboff[0]=0;_g->sboff[1]=ysbs;_g->sboff[2]=ysbs+csbs;
  _g->nsbs_tot=ysbs+2*csbs;
  _g->nfrags=(size_t)(yfrags+2*cfrags);
  _g->nmbs=(unsigned)ysbs<<2;
  _g->quad_valid=(unsigned char*)calloc(_g->nsbs_tot,1);
  _g->sbmap=(int*)malloc(_g->nsbs_tot*16*sizeof(int));
  _g->mb_valid=(unsigned char*)calloc(_g->nmbs,1);
  _g->mbmap=(int*)malloc(_g->nmbs*12*sizeof(int));
  if(!_g->quad_valid||!_g->sbmap||!_g->mb_valid||!_g->mbmap){
    geom_clear(_g);return -1;
  }
  memset(_g->sbmap,0xff,_g->nsbs_tot*16*sizeof(int));
  memset(_g->mbmap,0xff,_g->nmbs*12*sizeof(int));
  /*Super-block -> fragment maps, one plane at a time.*/
  {
    int pli;
    for(pli=0;pli<3;pli++){
      int hf=_g->nhf[pli],vf=_g->nvf[pli];
      int froff=pli==0?0:(pli==1?_g->nf[0]:_g->nf[0]+_g->nf[1]);
      ptrdiff_t yfrag=froff;
      int y;
      sbi=_g->sboff[pli];
      for(y=0;;y+=4){
        int imax=vf-y;
        int x;
        if(imax>4)imax=4;
        else if(imax<=0)break;
        for(x=0;;x+=4,sbi++){
          int jmax=hf-x;
          ptrdiff_t xfrag;
          int i,j,q;
          int *map=_g->sbmap+(size_t)sbi*16;
          unsigned char *qv=_g->quad_valid+sbi;
          if(jmax>4)jmax=4;
          else if(jmax<=0)break;
          memset(map,0xff,16*sizeof(int));
          xfrag=yfrag+x;
          for(i=0;i<imax;i++){
            for(j=0;j<jmax;j++){
              map[REH_SB_MAP[i][j][0]*4+REH_SB_MAP[i][j][1]]=(int)(xfrag+j);
            }
            xfrag+=hf;
          }
          *qv=0;
          for(q=0;q<4;q++){
            int tl=map[q*4+(q&(q<<1))];
            if(tl>=0)*qv|=(unsigned char)(1<<q);
          }
        }
        yfrag+=(ptrdiff_t)hf*4;
      }
    }
  }
  /*Macro-block -> fragment maps (luma raster order, Hilbert mbi).*/
  {
    int y;
    unsigned sby=0;
    for(y=0;y<_g->nvf[0];y+=4,sby++){
      int x;
      unsigned sbx=0;
      unsigned nhsbs=(unsigned)((_g->nhf[0]+3)>>2);
      for(x=0;x<_g->nhf[0];x+=4,sbx++){
        unsigned sbi=sby*nhsbs+sbx;
        int ymb,xmb;
        for(ymb=0;ymb<2;ymb++)for(xmb=0;xmb<2;xmb++){
          unsigned mbi=(sbi<<2)|REH_MB_MAP[ymb][xmb];
          int mbx=x|(xmb<<1),mby=y|(ymb<<1);
          int *mm=_g->mbmap+(size_t)mbi*12;
          int k;
          memset(mm,0xff,12*sizeof(int));
          if(mbx>=_g->nhf[0]||mby>=_g->nvf[0])continue;
          _g->mb_valid[mbi]=1;
          for(k=0;k<4;k++){
            int i=k>>1,j=k&1;
            mm[0*4+k]=(mby+i)*_g->nhf[0]+(mbx+j);
          }
          if(pf==TH_PF_420){
            int cx=mbx>>1,cy=mby>>1;
            mm[1*4+0]=cy*_g->nhf[1]+cx+_g->nf[0];
            mm[2*4+0]=cy*_g->nhf[2]+cx+_g->nf[0]+_g->nf[1];
          }else if(pf==TH_PF_422){
            int cx=mbx>>1;
            for(k=0;k<2;k++){
              mm[1*4+(k<<1)]=(mby+k)*_g->nhf[1]+cx+_g->nf[0];
              mm[2*4+(k<<1)]=(mby+k)*_g->nhf[2]+cx+_g->nf[0]+_g->nf[1];
            }
          }else{/*TH_PF_444*/
            for(k=0;k<4;k++){
              mm[1*4+k]=mm[0*4+k]+_g->nf[0];
              mm[2*4+k]=mm[0*4+k]+_g->nf[0]+_g->nf[1];
            }
          }
        }
      }
    }
  }
  return 0;
}



struct th_rehuff_ctx{
  th_info                        info;
  th_quant_info                  qinfo;
  th_huff_code                   target[TH_NHUFFMAN_TABLES][TH_NDCT_TOKENS];
  ogg_int16_t                   *src_trees[TH_NHUFFMAN_TABLES];
  signed char                    inv_ext[92];
  reh_geom                       geom;
  unsigned char                 *out_data;
  size_t                         out_bytes;
  ogg_packet                     out_pkt;
};



/*Run-length decoders for the two binary RLE schemes used by the
  super-block/block coded flags and by the QI lists.*/
static int reh_sb_run(reh_rb *_b){
  size_t c;
  int ret=rb_huff(_b,REH_SB_RUN_TREE,&c);
  (void)c;
  if(ret<0)return -1;
  if(ret>=0x10){
    int offs=ret&0x1F;
    int nb=(ret-offs)>>4;
    int extra=rb_read(_b,nb);
    if(_b->err)return -1;
    ret=6+offs+extra;
  }
  return ret;
}

static int reh_block_run(reh_rb *_b){
  return rb_huff(_b,REH_BLOCK_RUN_TREE,NULL);
}

/*Position of the extra-bit insertion for an internal token; mirrors
  OC_DCT_TOKEN_EB_POS() in lib/decode.c.*/
static int reh_eb_pos(int _it){
  if(_it<2)return 8;
  if(_it<12)return 21;
  return 0;
}



/*Decodes one source DCT token at the reader position, rewrites it with
  the target table entry for the same external token, copies the full
  original extra-bit field verbatim, and returns the internal token id.
  *_cw is filled with the decoder-equivalent assembled code word used to
  drive the coefficient-position state machine.*/
static int reh_dct_token(th_rehuff_ctx *_c,reh_rb *_rb,reh_bw *_bw,
 int _table,ogg_int32_t *_cw){
  size_t start=_rb->pos,hc;
  int it=rb_huff(_rb,_c->src_trees[_table],&hc);
  int ext,neb,L,R,ebr,ebpos;
  size_t extra_start,extra_len;
  const th_huff_code *tc;
  if(it<0)return -1;
  if(it>=92||_c->inv_ext[it]<0){_rb->err=1;return -1;}
  ext=_c->inv_ext[it];
  neb=REH_TOKEN_NEB[ext];
  L=(int)hc-neb;
  if(L<1||L>32){_rb->err=1;return -1;}
  R=it<15?REH_INTERNAL_EB[it]:0;
  ebr=0;
  if(R>0){
    ebr=rb_read(_rb,R);
    if(_rb->err)return -1;
  }
  extra_start=start+(size_t)L;
  extra_len=_rb->pos-extra_start;
  if(_rb->pos<extra_start||extra_len!=(size_t)OC_DCT_TOKEN_EXTRA_BITS[ext]){
    _rb->err=1;return -1;
  }
  tc=&_c->target[_table][ext];
  if(tc->nbits<1||tc->nbits>32){_rb->err=1;return -1;}
  if(bw_write(_bw,(unsigned)tc->pattern,tc->nbits))return -2;
  if(bw_copy_bits(_bw,_rb->data,extra_start,extra_len))return -2;
  ebpos=reh_eb_pos(it);
  *_cw=REH_CW[it]+(ogg_int32_t)((unsigned)ebr<<ebpos);
  return it;
}

/*DC coefficient token list (coefficient position 0), all three planes
  interleaved in plane order.  Mirrors oc_dec_dc_coeff_unpack() minus
  coefficient reconstruction; only the EOB/zero-run accounting is needed
  to stay in sync with the token boundaries.*/
static int reh_dc_unpack(th_rehuff_ctx *_c,reh_rb *_rb,reh_bw *_bw,
 int _hy,int _hc,const int _nc[3],ptrdiff_t _ntok[3][64],ptrdiff_t *_eobs_out){
  ptrdiff_t fragii=0;
  ptrdiff_t eobs=*_eobs_out;
  int pli;
  for(pli=0;pli<3;pli++){
    ptrdiff_t run_counts[64];
    ptrdiff_t eob_count,eobi;
    /*Use the per-packet coded fragment counts (a plane with no coded
      fragments has no DC token list at all), not the geometry totals.*/
    ptrdiff_t ncoded=fragii+(ptrdiff_t)_nc[pli];
    int rli;
    memset(run_counts,0,sizeof(run_counts));
    /*Continue any previous EOB run across planes.*/
    eobi=eobs;
    if(ncoded-fragii<eobi)eobi=ncoded-fragii;
    eob_count=eobi;
    eobs-=eobi;
    fragii+=eobi;
    while(fragii<ncoded){
      ogg_int32_t cw;
      int it=reh_dct_token(_c,_rb,_bw,pli==0?_hy:_hc,&cw);
      if(it<0)return it==-2?-2:-1;
      eobs=(ptrdiff_t)((cw>>REH_CW_EOB_SHIFT)&0xFFF);
      if(cw==REH_CW_FINISH)eobs=REH_EOB_FINISH;
      if(eobs){
        eobi=eobs<ncoded-fragii?eobs:ncoded-fragii;
        eob_count+=eobi;
        eobs-=eobi;
        fragii+=eobi;
      }else{
        int skip=(unsigned char)(cw&0xFF);
        if(skip>63){_rb->err=1;return -1;}
        run_counts[skip]++;
        fragii++;
      }
    }
    run_counts[63]+=eob_count;
    for(rli=63;rli-->0;)run_counts[rli]+=run_counts[rli+1];
    for(rli=64;rli-->0;)_ntok[pli][rli]-=run_counts[rli];
  }
  *_eobs_out=eobs;
  return 0;
}

/*AC coefficient token list for one zig-zag coefficient position; the
  outstanding EOB run carries across planes and coefficient positions.
  Mirrors oc_dec_ac_coeff_unpack().*/
static int reh_ac_unpack(th_rehuff_ctx *_c,reh_rb *_rb,reh_bw *_bw,
 int _zzi,int _hy,int _hc,ptrdiff_t _ntok[3][64],ptrdiff_t *_eobs_out){
  int pli;
  for(pli=0;pli<3;pli++){
    ptrdiff_t run_counts[64];
    ptrdiff_t eob_count=0;
    ptrdiff_t ntoks_left=_ntok[pli][_zzi];
    ptrdiff_t ntoks=0;
    ptrdiff_t eobs=*_eobs_out;
    int rli;
    memset(run_counts,0,sizeof(run_counts));
    while(ntoks+eobs<ntoks_left){
      ogg_int32_t cw;
      int it;
      /*Fold the EOB run carried into this token before decoding, as the
        production loop does.*/
      ntoks+=eobs;
      eob_count+=eobs;
      it=reh_dct_token(_c,_rb,_bw,pli==0?_hy:_hc,&cw);
      if(it<0)return it==-2?-2:-1;
      eobs=(ptrdiff_t)((cw>>REH_CW_EOB_SHIFT)&0xFFF);
      if(cw==REH_CW_FINISH)eobs=REH_EOB_FINISH;
      if(eobs==0){
        int skip=(unsigned char)(cw&0xFF);
        if(skip>63){_rb->err=1;return -1;}
        run_counts[skip]++;
        ntoks++;
      }
    }
    eob_count+=ntoks_left-ntoks;
    eobs-=ntoks_left-ntoks;
    run_counts[63]+=eob_count;
    for(rli=63;rli-->0;)run_counts[rli]+=run_counts[rli+1];
    for(rli=64-_zzi;rli-->0;)_ntok[pli][_zzi+rli]-=run_counts[rli];
    *_eobs_out=eobs;
  }
  return 0;
}



/*Per-packet scratch state.*/
typedef struct{
  unsigned char *frag_coded;  /*geom.nfrags*/
  int           *coded_list;  /*geom.nfrags*/
  signed char   *qii;         /*ncoded total*/
  unsigned char *yquad;       /*geom.nmbs*/
  signed char   *mb_mode;     /*geom.nmbs*/
  int            nc[3];
  int            ncoded_total;
}reh_frame;

static void frame_clear(reh_frame *_f){
  free(_f->frag_coded);free(_f->coded_list);free(_f->qii);
  free(_f->yquad);free(_f->mb_mode);
}

/*Parses the inter-frame coded-block flags exactly like
  oc_dec_coded_flags_unpack(), recording per-fragment coded state and
  per-plane coded counts for the token state machine.*/
static int reh_parse_coded_flags(th_rehuff_ctx *_c,reh_rb *_rb,
 reh_frame *_f,unsigned char *_sb_partial,unsigned char *_sb_fully){
  const reh_geom *g=&_c->geom;
  unsigned nsbs=g->nsbs_tot,sbi=0;
  unsigned npartial=0;
  int flag;
  /*Partial super-block flags.*/
  flag=rb_read1(_rb);
  if(_rb->err)return TH_EBADPACKET;
  while(sbi<nsbs){
    int run=reh_sb_run(_rb);
    int full,rc;
    if(run<0)return TH_EBADPACKET;
    full=run>=4129;rc=run;
    do{
      _sb_partial[sbi]=(unsigned char)flag;
      npartial+=(unsigned)flag;
      sbi++;
    }while(--rc>0&&sbi<nsbs);
    if(full&&sbi<nsbs){flag=rb_read1(_rb);if(_rb->err)return TH_EBADPACKET;}
    else flag=!flag;
  }
  /*Fully-coded flags for the remaining super blocks.*/
  if(npartial<nsbs){
    for(sbi=0;_sb_partial[sbi];sbi++);
    flag=rb_read1(_rb);
    if(_rb->err)return TH_EBADPACKET;
    do{
      int run=reh_sb_run(_rb);
      int full,rc;
      if(run<0)return TH_EBADPACKET;
      full=run>=4129;rc=run;
      for(;sbi<nsbs;sbi++){
        if(_sb_partial[sbi])continue;
        if(rc--<=0)break;
        _sb_fully[sbi]=(unsigned char)flag;
      }
      if(full&&sbi<nsbs){flag=rb_read1(_rb);if(_rb->err)return TH_EBADPACKET;}
      else flag=!flag;
    }while(sbi<nsbs);
  }
  if(npartial>0){
    int v=rb_read1(_rb);
    if(_rb->err)return TH_EBADPACKET;
    flag=!v;
  }else flag=0;
  /*Walk blocks in the same plane/super-block/quad/block order as the
    decoder, applying the per-partial-block run RLE.  The flag RLE
    parse above consumed the shared sbi cursor; restart the walk at 0
    exactly like oc_dec_coded_flags_unpack().*/
  {
    int run_count=0;
    int pli;
    unsigned cum=0;
    unsigned wi=0;
    _f->ncoded_total=0;
    for(pli=0;pli<3;pli++){
      unsigned plane_end=cum+g->nsbs[pli];
      int ncp=0;
      for(;wi<plane_end;wi++){
        unsigned sbi=wi;
        int q;
        for(q=0;q<4;q++){
          if(!(g->quad_valid[sbi]&(1<<q)))continue;
          int quad_coded=0,bi;
          for(bi=0;bi<4;bi++){
            int fragi=g->sbmap[(size_t)sbi*16+q*4+bi];
            int coded;
            if(fragi<0)continue;
            if(_sb_fully[sbi])coded=1;
            else if(!_sb_partial[sbi])coded=0;
            else{
              if(run_count<=0){
                run_count=reh_block_run(_rb);
                if(run_count<0)return TH_EBADPACKET;
                flag=!flag;
              }
              run_count--;
              coded=flag;
            }
            _f->frag_coded[fragi]=(unsigned char)coded;
            if(coded){
              _f->coded_list[_f->ncoded_total++]=fragi;
              ncp++;quad_coded=1;
            }
          }
          if(pli==0)_f->yquad[sbi*4+q]=(unsigned char)quad_coded;
        }
      }
      _f->nc[pli]=ncp;
      cum=plane_end;
    }
  }
  return 0;
}

/*Parses macro-block modes (consuming exactly the mode bits) and fills
  mb_mode[] for the motion-vector parse.*/
static int reh_parse_mb_modes(th_rehuff_ctx *_c,reh_rb *_rb,reh_frame *_f){
  const reh_geom *g=&_c->geom;
  int scheme=rb_read(_rb,3);
  unsigned char alphabet[8];
  unsigned mbi;
  int mi;
  if(_rb->err)return TH_EBADPACKET;
  memset(alphabet,0,sizeof(alphabet));
  if(scheme==0){
    for(mi=0;mi<8;mi++){
      int val=rb_read(_rb,3);
      if(_rb->err)return TH_EBADPACKET;
      alphabet[val]=REH_MODE_ALPHABETS[6][mi];
    }
  }else if(scheme<7){
    memcpy(alphabet,REH_MODE_ALPHABETS[scheme-1],sizeof(alphabet));
  }
  for(mbi=0;mbi<g->nmbs;mbi++){
    if(!g->mb_valid[mbi]){_f->mb_mode[mbi]=REH_MODE_INVALID;continue;}
    if(_f->yquad[mbi]>0){
      if(scheme==7){
        /*Scheme 7 codes each mode directly in 3 bits; the collapsed CLC
          tree is a flat 3-bit lookup and yields the same value.*/
        int m=rb_huff(_rb,REH_CLC_MODE_TREE,NULL);
        if(m<0||m>7)return TH_EBADPACKET;
        _f->mb_mode[mbi]=(signed char)m;
      }else{
        int ci=rb_huff(_rb,REH_VLC_MODE_TREE,NULL);
        if(ci<0||ci>7)return TH_EBADPACKET;
        _f->mb_mode[mbi]=(signed char)alphabet[ci];
      }
    }else _f->mb_mode[mbi]=REH_MODE_INTER_NOMV;
  }
  return 0;
}

/*Parses motion vectors (consuming exactly the MV component bits).*/
static int reh_parse_mvs(th_rehuff_ctx *_c,reh_rb *_rb,reh_frame *_f){
  const reh_geom *g=&_c->geom;
  int mv_scheme=rb_read1(_rb);
  const ogg_int16_t *tree=mv_scheme?REH_CLC_MV_TREE:REH_VLC_MV_TREE;
  unsigned mbi;
  if(_rb->err)return TH_EBADPACKET;
  for(mbi=0;mbi<g->nmbs;mbi++){
    int mode=_f->mb_mode[mbi];
    int npairs=0,bi;
    if(mode==REH_MODE_INVALID)continue;
    if(mode==REH_MODE_INTER_MV_FOUR){
      for(bi=0;bi<4;bi++){
        int fragi=g->mbmap[(size_t)mbi*12+0*4+bi];
        if(fragi>=0&&_f->frag_coded[fragi])npairs++;
      }
    }else if(mode==REH_MODE_INTER_MV||mode==REH_MODE_GOLDEN_MV){
      npairs=1;
    }else npairs=0;
    for(bi=0;bi<npairs;bi++){
      if(rb_huff(_rb,tree,NULL)<0)return TH_EBADPACKET;
      if(rb_huff(_rb,tree,NULL)<0)return TH_EBADPACKET;
    }
  }
  return 0;
}

/*Parses the per-fragment QI index RLE passes (bit consumption only).*/
static int reh_parse_block_qis(th_rehuff_ctx *_c,reh_rb *_rb,reh_frame *_f,int nqis){
  int nc=_f->ncoded_total;
  int flag,fragii,nqi1=0;
  (void)_c;
  if(nc<=0||nqis<=1)return 0;
  _f->qii=(signed char*)calloc((size_t)nc?nc:1,1);
  if(!_f->qii)return TH_EFAULT;
  flag=rb_read1(_rb);
  if(_rb->err)return TH_EBADPACKET;
  fragii=0;
  while(fragii<nc){
    int run=reh_sb_run(_rb),full,rc;
    if(run<0)return TH_EBADPACKET;
    full=run>=4129;rc=run;
    do{
      _f->qii[fragii]=(signed char)flag;
      nqi1+=flag;fragii++;
    }while(--rc>0&&fragii<nc);
    if(full&&fragii<nc){flag=rb_read1(_rb);if(_rb->err)return TH_EBADPACKET;}
    else flag=!flag;
  }
  if(nqis==3&&nqi1>0){
    /*The second pass restarts the fragment scan at 0 and skips fragments
      whose first-pass qii is still zero (the production decoder does
      `for(fragii=0; qii[fragii]==0; fragii++)`).  Reusing the first
      pass's terminal fragii would skip the whole second pass.*/
    fragii=0;
    while(fragii<nc&&_f->qii[fragii]==0)fragii++;
    flag=rb_read1(_rb);
    if(_rb->err)return TH_EBADPACKET;
    do{
      int run=reh_sb_run(_rb),full,rc;
      if(run<0)return TH_EBADPACKET;
      full=run>=4129;rc=run;
      for(;fragii<nc;fragii++){
        if(_f->qii[fragii]==0)continue;
        if(rc--<=0)break;
        _f->qii[fragii]=(signed char)(_f->qii[fragii]+flag);
      }
      if(full&&fragii<nc){flag=rb_read1(_rb);if(_rb->err)return TH_EBADPACKET;}
      else flag=!flag;
    }while(fragii<nc);
  }
  return 0;
}



/*Parses and rewrites one data packet into _bw.  Returns 0 on success,
  TH_EBADPACKET for malformed/truncated input, or TH_EFAULT for OOM.*/
static int reh_transform(th_rehuff_ctx *_c,const ogg_packet *_in,reh_bw *_bw){
  reh_rb rb;
  reh_frame fr;
  unsigned char *sb_partial=NULL,*sb_fully=NULL;
  ptrdiff_t ntok[3][64];
  int qis[3],nqis=1,ftype;
  size_t seg;
  int rc=0;
  memset(&fr,0,sizeof(fr));
  rb_init(&rb,_in->packet,(size_t)_in->bytes);
  /*---- Frame header (oc_dec_frame_header_unpack) ----*/
  seg=rb.pos;
  if(rb_read1(&rb)!=0)return TH_EBADPACKET;/*header packet or bad bit*/
  ftype=rb_read1(&rb);
  qis[0]=rb_read(&rb,6);
  if(rb_read1(&rb)){
    qis[1]=rb_read(&rb,6);nqis=2;
    if(rb_read1(&rb)){qis[2]=rb_read(&rb,6);nqis=3;}
  }
  if(rb.err)return TH_EBADPACKET;
  if(ftype==0){
    int reserved=rb_read(&rb,3);
    if(rb.err)return TH_EBADPACKET;
    if(reserved!=0)return TH_EBADPACKET;/*illegal header flags*/
  }
  if(bw_copy_bits(_bw,rb.data,seg,rb.pos-seg))return TH_EFAULT;

  if(ftype==1){
    /*---- Inter: coded flags, modes, MVs, QIs ----*/
    size_t nsbs=_c->geom.nsbs_tot;
    fr.frag_coded=(unsigned char*)calloc(_c->geom.nfrags? _c->geom.nfrags:1,1);
    fr.coded_list=(int*)malloc(_c->geom.nfrags*sizeof(int));
    fr.yquad=(unsigned char*)calloc(_c->geom.nmbs? _c->geom.nmbs:1,1);
    fr.mb_mode=(signed char*)malloc(_c->geom.nmbs*sizeof(signed char));
    sb_partial=(unsigned char*)calloc(nsbs?nsbs:1,1);
    sb_fully=(unsigned char*)calloc(nsbs?nsbs:1,1);
    if(!fr.frag_coded||!fr.coded_list||!fr.yquad||!fr.mb_mode||
       !sb_partial||!sb_fully){rc=TH_EFAULT;goto out;}
    seg=rb.pos;
    rc=reh_parse_coded_flags(_c,&rb,&fr,sb_partial,sb_fully);
    if(rc)goto out;
    if(bw_copy_bits(_bw,rb.data,seg,rb.pos-seg)){rc=TH_EFAULT;goto out;}
    /*Mode and MV fields are present in every inter packet (including
      non-empty packets with no coded fragment, e.g. VP3-style drop
      frames); the parsers simply decode zero mode/MV tokens when no
      luma quad is coded.*/
    seg=rb.pos;
    rc=reh_parse_mb_modes(_c,&rb,&fr);
    if(rc)goto out;
    if(bw_copy_bits(_bw,rb.data,seg,rb.pos-seg)){rc=TH_EFAULT;goto out;}
    seg=rb.pos;
    rc=reh_parse_mvs(_c,&rb,&fr);
    if(rc)goto out;
    if(bw_copy_bits(_bw,rb.data,seg,rb.pos-seg)){rc=TH_EFAULT;goto out;}
  }else{
    /*Intra: every valid fragment is coded.*/
    fr.nc[0]=_c->geom.nf[0];
    fr.nc[1]=_c->geom.nf[1];
    fr.nc[2]=_c->geom.nf[2];
    fr.ncoded_total=fr.nc[0]+fr.nc[1]+fr.nc[2];
  }

  /*Block-QI RLE runs are present for every frame with more than one QI
    (including keyframes); the decoder parses them after the frame header
    for intra and after the motion vectors for inter.  Preserve the exact
    bits.  The parser self-skips when nqis==1 or no fragment is coded.*/
  seg=rb.pos;
  rc=reh_parse_block_qis(_c,&rb,&fr,nqis);
  if(rc)goto out;
  if(bw_copy_bits(_bw,rb.data,seg,rb.pos-seg)){rc=TH_EFAULT;goto out;}

  /*---- Residual DCT token section ----*/
  {
    int dcy,dcc,acy,acc;
    ptrdiff_t eobs=0;
    int hgi,zzi;
    for(int pli=0;pli<3;pli++)for(zzi=0;zzi<64;zzi++)
      ntok[pli][zzi]=(ptrdiff_t)fr.nc[pli];
    /*DC table selection nibbles.*/
    seg=rb.pos;
    dcy=rb_read(&rb,4);dcc=rb_read(&rb,4);
    if(rb.err){rc=TH_EBADPACKET;goto out;}
    if(bw_copy_bits(_bw,rb.data,seg,rb.pos-seg)){rc=TH_EFAULT;goto out;}
    rc=reh_dc_unpack(_c,&rb,_bw,dcy,dcc,fr.nc,ntok,&eobs);
    if(rc==-2){rc=TH_EFAULT;goto out;}
    if(rc<0||rb.err){rc=TH_EBADPACKET;goto out;}
    /*AC table selection nibbles.*/
    seg=rb.pos;
    acy=rb_read(&rb,4);acc=rb_read(&rb,4);
    if(rb.err){rc=TH_EBADPACKET;goto out;}
    if(bw_copy_bits(_bw,rb.data,seg,rb.pos-seg)){rc=TH_EFAULT;goto out;}
    zzi=1;
    for(hgi=1;hgi<5;hgi++){
      int hy=acy+16*hgi,hc=acc+16*hgi;
      static const unsigned char LIST_MAX[5]={1,6,15,28,64};
      for(;zzi<LIST_MAX[hgi];zzi++){
        rc=reh_ac_unpack(_c,&rb,_bw,zzi,hy,hc,ntok,&eobs);
        if(rc==-2){rc=TH_EFAULT;goto out;}
        if(rc<0||rb.err){rc=TH_EBADPACKET;goto out;}
      }
    }
  }
  if(rb.err){rc=TH_EBADPACKET;goto out;}
  /*The canonical packet ends on a byte boundary with zero padding.
    Accept at most the 0..7 unused padding bits and require them zero.*/
  {
    size_t total=rb.bytes*8,used=rb.pos,rem;
    if(used>total){rc=TH_EBADPACKET;goto out;}
    rem=total-used;
    if(rem>7){rc=TH_EBADPACKET;goto out;}
    if(rem>0){
      size_t bp=used;
      unsigned char pad=_in->packet[bp>>3];
      int i;
      for(i=0;i<(int)rem;i++){
        int bit=(pad>>(7-((bp+i)&7)))&1;
        if(bit){rc=TH_EBADPACKET;goto out;}
      }
    }
  }
  rc=0;
out:
  free(sb_partial);free(sb_fully);
  frame_clear(&fr);
  return rc;
}



th_rehuff_ctx *th_rehuff_alloc(const th_info *_info,
 const th_setup_info *_setup,
 const th_huff_code _codes[TH_NHUFFMAN_TABLES][TH_NDCT_TOKENS]){
  th_rehuff_ctx *c;
  oggpack_buffer wb;
  int i,vr;
  if(_info==NULL||_setup==NULL||_codes==NULL)return NULL;
  if(_info->pixel_fmt==TH_PF_RSVD||_info->frame_width<=0||
     _info->frame_height<=0||_info->pixel_fmt>TH_PF_444)return NULL;
  for(i=0;i<TH_NHUFFMAN_TABLES;i++)
    if(_setup->huff_tables[i]==NULL)return NULL;
  c=(th_rehuff_ctx*)calloc(1,sizeof(*c));
  if(c==NULL)return NULL;
  c->info=*_info;
  /*Validate the target codebooks with the same complete-prefix-tree
    rules the encoder uses before a setup header is written.*/
  oggpackB_writeinit(&wb);
  vr=oc_huff_codes_pack(&wb,_codes);
  oggpackB_writeclear(&wb);
  if(vr<0){free(c);return NULL;}
  memcpy(c->target,_codes,sizeof(c->target));
  /*Copy the quantizer parameters (the caller may free _setup).*/
  if(oc_quant_params_clone(&c->qinfo,&_setup->qinfo)<0){free(c);return NULL;}
  /*Copy the source Huffman decode trees.*/
  if(oc_huff_trees_copy(c->src_trees,
     (const ogg_int16_t *const *)_setup->huff_tables)!=0){
    oc_quant_params_clear(&c->qinfo);
    free(c);return NULL;
  }
  /*Build the fragment/super-block geometry needed by the token state
    machine.*/
  if(geom_init(&c->geom,_info)!=0){
    oc_huff_trees_clear(c->src_trees);
    oc_quant_params_clear(&c->qinfo);
    free(c);return NULL;
  }
  /*Inverse map from decoder-internal token ids to external 32 symbols.*/
  memset(c->inv_ext,-1,sizeof(c->inv_ext));
  for(i=0;i<TH_NDCT_TOKENS;i++){
    int base=REH_TOKEN_MAP[i];
    int n=1<<REH_TOKEN_NEB[i];
    int k;
    for(k=0;k<n;k++){
      int it=base+k;
      if(it<0||it>=92){geom_clear(&c->geom);oc_huff_trees_clear(c->src_trees);
        oc_quant_params_clear(&c->qinfo);free(c);return NULL;}
      c->inv_ext[it]=(signed char)i;
    }
  }
  return c;
}

int th_rehuff_headerout(th_rehuff_ctx *_ctx,ogg_packet *_op){
  oggpack_buffer wb;
  unsigned char *pkt,*copy;
  long nb;
  int ret;
  if(_ctx==NULL||_op==NULL)return TH_EFAULT;
  oggpackB_writeinit(&wb);
  oggpackB_write(&wb,0x82,8);
  oggpackB_write(&wb,'t',8);oggpackB_write(&wb,'h',8);
  oggpackB_write(&wb,'e',8);oggpackB_write(&wb,'o',8);
  oggpackB_write(&wb,'r',8);oggpackB_write(&wb,'a',8);
  oc_quant_params_pack(&wb,&_ctx->qinfo);
  ret=oc_huff_codes_pack(&wb,_ctx->target);
  if(ret<0){oggpackB_writeclear(&wb);return TH_EFAULT;}
  pkt=oggpackB_get_buffer(&wb);
  nb=oggpackB_bytes(&wb);
  if(pkt==NULL||nb<=0){oggpackB_writeclear(&wb);return TH_EFAULT;}
  copy=(unsigned char*)malloc((size_t)nb);
  if(copy==NULL){oggpackB_writeclear(&wb);return TH_EFAULT;}
  memcpy(copy,pkt,(size_t)nb);
  oggpackB_writeclear(&wb);
  free(_ctx->out_data);
  _ctx->out_data=copy;_ctx->out_bytes=(size_t)nb;
  memset(&_ctx->out_pkt,0,sizeof(_ctx->out_pkt));
  _ctx->out_pkt.packet=copy;
  _ctx->out_pkt.bytes=nb;
  _ctx->out_pkt.b_o_s=0;
  _ctx->out_pkt.e_o_s=0;
  _ctx->out_pkt.granulepos=0;
  _ctx->out_pkt.packetno=2;
  *_op=_ctx->out_pkt;
  return 0;
}

int th_rehuff_packetin(th_rehuff_ctx *_ctx,const ogg_packet *_in,
 ogg_packet *_out){
  reh_bw bw;
  int rc;
  if(_ctx==NULL||_in==NULL||_out==NULL)return TH_EFAULT;
  if(_in->bytes<0||(_in->bytes>0&&_in->packet==NULL))return TH_EBADPACKET;
  /*Empty repeat/drop packet: no entropy data to rewrite.*/
  if(_in->bytes==0){
    free(_ctx->out_data);
    _ctx->out_data=NULL;_ctx->out_bytes=0;
    _ctx->out_pkt=*_in;
    _ctx->out_pkt.packet=NULL;
    _ctx->out_pkt.bytes=0;
    *_out=_ctx->out_pkt;
    return 0;
  }
  memset(&bw,0,sizeof(bw));
  rc=reh_transform(_ctx,_in,&bw);
  if(rc!=0){
    bw_clear(&bw);
    return rc;
  }
  {
    size_t n=bw_finish(&bw);
    unsigned char *data=bw.buf;
    if(data==NULL||n==0){bw_clear(&bw);return TH_EFAULT;}
    /*Commit only after the whole packet succeeded: the previous
      successful output stays valid until this point.*/
    free(_ctx->out_data);
    _ctx->out_data=data;
    _ctx->out_bytes=n;
    _ctx->out_pkt=*_in;
    _ctx->out_pkt.packet=data;
    _ctx->out_pkt.bytes=(long)n;
    *_out=_ctx->out_pkt;
  }
  return 0;
}

void th_rehuff_free(th_rehuff_ctx *_ctx){
  if(_ctx==NULL)return;
  geom_clear(&_ctx->geom);
  oc_huff_trees_clear(_ctx->src_trees);
  oc_quant_params_clear(&_ctx->qinfo);
  free(_ctx->out_data);
  free(_ctx);
}
