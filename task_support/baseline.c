#include <ffi.h>
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { float a,b; } A;
typedef struct { float x; A y; } B;
static unsigned calls,callbacks;
static B native(float x, B b) {
  assert(x==12.125f && b.x==24.75f && b.y.a==31.625f && b.y.b==32.25f);
  calls++;B r={x+b.x,{x+b.y.a,x+b.y.b}};return r;
}
static void closure(ffi_cif *cif, void *out, void **args, void *ctx) {
  (void)cif;assert(ctx==&callbacks);callbacks++;
  float x;B b;memcpy(&x,args[0],sizeof x);memcpy(&b,args[1],sizeof b);
  B r=native(x,b);memcpy(out,&r,sizeof r);
}
static void check(B r) { assert(r.x==36.875f&&r.y.a==43.75f&&r.y.b==44.375f); }
int main(void) {
  ffi_type *ae[]={&ffi_type_float,&ffi_type_float,NULL};
  ffi_type at={0,0,FFI_TYPE_STRUCT,ae};
  ffi_type *be[]={&ffi_type_float,&at,NULL};ffi_type bt={0,0,FFI_TYPE_STRUCT,be};
  size_t ao[2],bo[2];assert(ffi_get_struct_offsets(FFI_DEFAULT_ABI,&at,ao)==FFI_OK);
  assert(ffi_get_struct_offsets(FFI_DEFAULT_ABI,&bt,bo)==FFI_OK);
  assert(ao[0]==offsetof(A,a)&&ao[1]==offsetof(A,b));
  assert(bo[0]==offsetof(B,x)&&bo[1]==offsetof(B,y));
  assert(at.size==sizeof(A)&&bt.size==sizeof(B)&&bt.alignment==_Alignof(B));
  ffi_type *args[]={&ffi_type_float,&bt};ffi_cif cif;
  assert(ffi_prep_cif(&cif,FFI_DEFAULT_ABI,2,&bt,args)==FFI_OK);
  float x=12.125f;B b={24.75f,{31.625f,32.25f}},saved=b;
  void *vals[]={&x,&b};
  struct { uint64_t before; B value; uint64_t after; } result;
  memset(&result,0,sizeof result);result.before=0x123456789abcdef0ULL;result.after=0x3456789abcdef012ULL;
  ffi_call(&cif,FFI_FN(native),&result.value,vals);check(result.value);
  assert(result.before==0x123456789abcdef0ULL&&result.after==0x3456789abcdef012ULL);
  assert(b.x==saved.x&&b.y.a==saved.y.a&&b.y.b==saved.y.b);
  void *code=NULL;ffi_closure *cl=ffi_closure_alloc(sizeof *cl,&code);assert(cl&&code);
  assert(ffi_prep_closure_loc(cl,&cif,closure,&callbacks,code)==FFI_OK);
  B (*fn)(float,B)=(B(*)(float,B))code;B r=fn(x,b);check(r);assert(calls==2&&callbacks==1);
  ffi_closure_free(cl);
  printf("LIBFFI_BASELINE size=%zu align=%zu leaf_offsets=%zu,%zu,%zu call=36.875,43.75,44.375 closure=36.875,43.75,44.375 callbacks=%u guards=ok\n",sizeof(B),(size_t)_Alignof(B),bo[0],bo[1]+ao[0],bo[1]+ao[1],callbacks);
  return 0;
}
