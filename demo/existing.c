#include "quickjs.h"
#include "quickjs-libc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(c) do { if(!(c)){fprintf(stderr,"BASELINE_FAIL %s:%d %s\n",__FILE__,__LINE__,#c);exit(3);} }while(0)
typedef struct { const char *label; char trace[256]; int n; } Preview;
static JSValue emit(JSContext *ctx,JSValueConst self,int argc,JSValueConst *argv){
    Preview *p=JS_GetContextOpaque(ctx);const char *s=JS_ToCString(ctx,argc?argv[0]:JS_UNDEFINED);
    if(!s)return JS_EXCEPTION;
    int written=snprintf(p->trace+p->n,sizeof(p->trace)-p->n,"%s%s",p->n?"|":"",s);
    JS_FreeCString(ctx,s);CHECK(written>0 && p->n+written<(int)sizeof(p->trace));p->n+=written;
    return JS_UNDEFINED;
}
static JSContext *make_context(JSRuntime *rt,Preview *p){
    JSContext *ctx=JS_NewContext(rt);CHECK(ctx);JS_SetContextOpaque(ctx,p);
    CHECK(js_init_module_os(ctx,"qjs:os"));
    JSValue global=JS_GetGlobalObject(ctx);
    CHECK(JS_SetPropertyStr(ctx,global,"emit",JS_NewCFunction(ctx,emit,"emit",1))>=0);
    JS_FreeValue(ctx,global);return ctx;
}
static JSValue native_job(JSContext *ctx,int argc,JSValueConst *argv){
    Preview *p=JS_GetContextOpaque(ctx);CHECK(p && p->label);return JS_NewString(ctx,p->label);
}
static void evaluate(JSContext *ctx,const char *source,int flags){
    JSValue value=JS_Eval(ctx,source,strlen(source),"demo/preview.js",flags);
    if(JS_IsException(value)){js_std_dump_error(ctx);exit(4);}JS_FreeValue(ctx,value);
}
int main(void){
    JSRuntime *rt=JS_NewRuntime();CHECK(rt);js_std_init_handlers(rt);
    Preview pa={.label="A"},pb={.label="B"};
    JSContext *a=make_context(rt,&pa),*b=make_context(rt,&pb),*origin=NULL;
    CHECK(JS_EnqueueJob(a,native_job,0,NULL)==0);
    CHECK(JS_GetPendingJobContext(rt)==a);
    CHECK(JS_ExecutePendingJob(rt,&origin)==1 && origin==a);
    size_t size;uint8_t *source=js_load_file(a,&size,"demo/preview.js");CHECK(source && size);
    evaluate(a,(const char*)source,JS_EVAL_TYPE_MODULE);evaluate(b,(const char*)source,JS_EVAL_TYPE_MODULE);js_free(a,source);
    int idle=0;
    for(int steps=0;steps<500;steps++){
        int delay=js_std_loop_once(b);CHECK(delay!=-2);
        if(delay==-1){idle=1;break;}
        if(delay>0){struct timespec wait={0,(delay>10?10:delay)*1000000};nanosleep(&wait,NULL);}
    }
    CHECK(idle);
    CHECK(!strncmp(pa.trace,"microtask|",10) && !strncmp(pb.trace,"microtask|",10));
    CHECK(strstr(pa.trace,"timeout") && strstr(pa.trace,"sleep") && strstr(pa.trace,"interval1|interval2"));
    CHECK(strstr(pb.trace,"timeout") && strstr(pb.trace,"sleep") && strstr(pb.trace,"interval1|interval2"));
    JSValue ga=JS_GetGlobalObject(a),gb=JS_GetGlobalObject(b),va=JS_GetPropertyStr(a,ga,"phase"),vb=JS_GetPropertyStr(b,gb,"phase");
    int32_t ia=-1,ib=-1;CHECK(JS_ToInt32(a,&ia,va)==0 && JS_ToInt32(b,&ib,vb)==0 && ia==4 && ib==4);
    JS_FreeValue(a,va);JS_FreeValue(b,vb);JS_FreeValue(a,ga);JS_FreeValue(b,gb);
    JSValue error=JS_Eval(b,"throw new Error('preview-B')",28,"error.js",JS_EVAL_TYPE_GLOBAL);CHECK(JS_IsException(error));
    JSValue ex=JS_GetException(b);const char *message=JS_ToCString(b,ex);CHECK(message && strstr(message,"preview-B"));JS_FreeCString(b,message);JS_FreeValue(b,ex);
    CHECK(!JS_IsJobPending(rt));
    printf("QJS_BASELINE_NATIVE_JOB_ORIGIN A\nQJS_BASELINE_TWO_PREVIEWS A=%s B=%s\nQJS_BASELINE_PHASE 4 4\n",pa.trace,pb.trace);
    js_std_free_handlers(rt);JS_FreeContext(a);JS_FreeContext(b);JS_RunGC(rt);JS_FreeRuntime(rt);
    puts("QJS_EXISTING_RELEASE_OK");return 0;
}
