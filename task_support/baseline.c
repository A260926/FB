#include "mjs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int native_calls, resolves, allow_symbols=1;
typedef int (*saved_cb_t)(int,void *);
static saved_cb_t saved_cb;static void *saved_ud;
static int native_add(int a,int b){native_calls++;return a+b;}
static void save_cb(saved_cb_t cb,void *ud){saved_cb=cb;saved_ud=ud;}
static void *resolve(void *handle,const char *name){(void)handle;resolves++;if(!allow_symbols)return NULL;if(!strcmp(name,"native_add"))return (void *)native_add;if(!strcmp(name,"save_cb"))return (void *)save_cb;return NULL;}
static mjs_val_t run(struct mjs *m,const char *code){mjs_val_t r;mjs_err_t e=mjs_exec(m,code,&r);if(e!=MJS_OK)mjs_print_error(m,stderr,"baseline",1);assert(e==MJS_OK);return r;}
int main(void){
 struct mjs *m=mjs_create();mjs_val_t r,cached,args[2];int before;
 assert(m);mjs_set_ffi_resolver(m,resolve);
 r=run(m,"let cached=ffi('int native_add(int,int)'); cached(20,22)");assert(mjs_get_int(m,r)==42);assert(native_calls==1);
 cached=mjs_get(m,mjs_get_global(m),"cached",6);mjs_own(m,&cached);before=resolves;allow_symbols=0;
 r=run(m,"cached(1,2)");assert(mjs_get_int(m,r)==3);assert(resolves==before);assert(native_calls==2);
 args[0]=mjs_mk_number(m,5);args[1]=mjs_mk_number(m,7);assert(mjs_apply(m,&r,cached,mjs_mk_undefined(),2,args)==MJS_OK);assert(mjs_get_int(m,r)==12);assert(native_calls==3);
 allow_symbols=1;run(m,"let hits=0;let cb=function(x,u){hits=hits+1;return x+u;};let reg=ffi('void save_cb(int(*)(int,userdata),userdata)');reg(cb,5)");assert(saved_cb);assert(saved_cb(10,saved_ud)==15);r=run(m,"hits");assert(mjs_get_int(m,r)==1);
 allow_symbols=0;assert(saved_cb(20,saved_ud)==25);r=run(m,"hits");assert(mjs_get_int(m,r)==2);
 mjs_gc(m,1);assert(saved_cb(30,saved_ud)==35);r=run(m,"hits");assert(mjs_get_int(m,r)==3);
 printf("BASELINE_OK ffi_add=42 cached_after_resolver_change=3 c_apply=12 callback_after_gc=35\n");
 printf("GAP resolver_policy_change_does_not_revoke_cached_calls_or_delayed_callbacks\n");
 mjs_disown(m,&cached);mjs_destroy(m);saved_cb=NULL;saved_ud=NULL;
 {struct mjs *fresh=mjs_create();mjs_set_ffi_resolver(fresh,resolve);assert(mjs_exec(fresh,"ffi('int native_add(int,int)')",&r)!=MJS_OK);mjs_destroy(fresh);}
 puts("BASELINE_REJECT new_binding_with_disabled_resolver=1");return 0;
}
