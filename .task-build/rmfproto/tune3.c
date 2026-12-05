/* Decisive: independent dense chains via the module's double primitives vs the
   library RMF reference, on the narrow guide, with convergence trend. */
#include "qaws.h"
#include "qaws_sweep_rmf.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
static double ang(qaws_vec3 a,qaws_vec3 b){
  double x=(double)a.x-(double)b.x, y=(double)a.y-(double)b.y, z=(double)a.z-(double)b.z;
  double ch=sqrt(x*x+y*y+z*z)/2.0; if(ch>1)ch=1;
  return 2.0*asin(ch);
}

static qaws_curve* make_narrow(void){
  qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
  double kv[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
  qaws_scalar k[13]; for(int i=0;i<13;i++)k[i]=(qaws_scalar)kv[i];
  qaws_bspline_desc bd; memset(&bd,0,sizeof bd);
  bd.dimension=QAWS_DIMENSION_3D;bd.degree=3;bd.control_points=cp;bd.control_point_count=9;
  bd.knots=k;bd.knot_count=13;
  qaws_curve* c=NULL; if(qaws_curve_create_bspline(&c,&bd))exit(1); return c;
}
static qaws_vec3 legacy_start(qaws_curve* c){
  qaws_eval_result_3d e; memset(&e,0,sizeof e);
  qaws_curve_evaluate_3d(&e,c,0,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
  rmf_d3 T=rmf_normalize(rmf_from_vec3(e.d1));
  rmf_d3 up = fabs(T.x)<0.9 ? (rmf_d3){1,0,0} : (rmf_d3){0,1,0};
  rmf_d3 B=rmf_normalize(rmf_cross(T,up));
  rmf_d3 N=rmf_normalize(rmf_cross(B,T));
  return rmf_to_vec3(N);
}
static qaws_scalar* params(double const* b,unsigned nb,unsigned ref,unsigned* nout){
  unsigned n=(nb-1)*ref+1; qaws_scalar* ts=malloc(n*sizeof*ts); ts[0]=(qaws_scalar)b[0];
  unsigned idx=1;
  for(unsigned s=0;s+1<nb;s++)for(unsigned j=1;j<=ref;j++)
    ts[idx++]=(qaws_scalar)(b[s]+(b[s+1]-b[s])*(double)j/ref);
  *nout=n; return ts;
}
/* independent chain using the engine primitives; writes N angle array-ish via qaws frames */
static qaws_scalar* my_chain(qaws_curve* c,qaws_scalar const* ts,unsigned n,qaws_vec3 init){
  qaws_scalar* Ns=malloc((size_t)n*3*sizeof*Ns);
  rmf_d3 x0={0,0,0},t0={0,0,0},r0={0,0,0}; int have=0;
  for(unsigned i=0;i<n;i++){
    rmf_d3 p,d1; qaws_status st=rmf_eval(c,(double)ts[i],0,&p,&d1,NULL);
    if(st){fprintf(stderr,"eval %d at %u\n",st,i);exit(1);}
    rmf_d3 T; double sp; st=rmf_tangent(d1,&T,&sp); if(st){fprintf(stderr,"speed\n");exit(1);}
    rmf_d3 N;
    if(!have){ rmf_d3 r=rmf_from_vec3(init); N=rmf_perpendicular(r,T); N=rmf_normalize(N); have=1; }
    else N=rmf_perpendicular(rmf_double_reflection(x0,t0,r0,p,T),T);
    Ns[3*i+0]=(qaws_scalar)N.x; Ns[3*i+1]=(qaws_scalar)N.y; Ns[3*i+2]=(qaws_scalar)N.z;
    x0=p;t0=T;r0=N;
  }
  return Ns;
}
static double nangle(qaws_scalar const* a,unsigned ia,qaws_scalar const* b,unsigned ib){
  qaws_vec3 A={a[3*ia],a[3*ia+1],a[3*ia+2]};
  qaws_vec3 Bv={b[3*ib],b[3*ib+1],b[3*ib+2]};
  return ang(A,Bv);
}
/* compare a 3-stride N chain against the library 9-stride frame array's normal row */
static double nangle_lib(qaws_scalar const* a,unsigned ia,qaws_scalar const* lib,unsigned i){
  qaws_vec3 A={a[3*ia],a[3*ia+1],a[3*ia+2]};
  qaws_vec3 Bv={lib[9*i+3],lib[9*i+4],lib[9*i+5]};
  return ang(A,Bv);
}
int main(void){
  double b[7]={0,.49998,.49999,.5,.50001,.50002,1};
  qaws_curve* c=make_narrow();
  qaws_vec3 init=legacy_start(c);
  unsigned n8,n32,n128;
  qaws_scalar* t8=params(b,7,8192,&n8);
  qaws_scalar* t32=params(b,7,32768,&n32);
  qaws_scalar* t128=params(b,7,131072,&n128);
  qaws_scalar* lib8=malloc((size_t)n8*9*sizeof*lib8);
  qaws_status lst=qaws_curve_compute_rotation_minimizing_frames_3d(lib8,c,t8,&init,n8);
  printf("libRMF8k status=%d n8=%u\n",(int)lst,n8);
  qaws_scalar* my8=my_chain(c,t8,n8,init);
  qaws_scalar* my32=my_chain(c,t32,n32,init);
  qaws_scalar* my128=my_chain(c,t128,n128,init);
  double w;
  /* my chain vs library at the same 8k params */
  w=0; unsigned divwhere=0;
  for(unsigned i=0;i<n8;i++){double a=nangle_lib(my8,i,lib8,i); if(a>w){w=a;divwhere=i;}}
  printf("myChain8k vs libRMF8k max=%.6e at i=%u t=%.12g\n",w,divwhere,(double)t8[divwhere]);
  /* my8 vs my32 at matched coords (stride 4) */
  w=0; for(unsigned s=0;s<6;s++)for(unsigned j=0;j<=8192;j++){
    unsigned i8=s*8192+j,i32=s*32768+4*j; double a=nangle(my8,i8,my32,i32); if(a>w)w=a;}
  printf("myChain8k vs myChain32k max=%.6e\n",w);
  /* my32 vs my128 stride 4 */
  w=0; unsigned where=0;
  for(unsigned s=0;s<6;s++)for(unsigned j=0;j<=32768;j++){
    unsigned i32=s*32768+j,i128=s*131072+4*j; double a=nangle(my32,i32,my128,i128); if(a>w){w=a;where=i32;}}
  printf("myChain32k vs myChain128k max=%.6e at i32=%u t=%.12g\n",w,where,(double)t32[where]);
  /* adaptive field (candidate defaults via macros from compile flags) vs my128 at 128k params */
  qaws_sweep_rmf_field* f=NULL;
  qaws_status st=qaws_sweep_rmf_field_create(&f,c,&init,(qaws_scalar)1e-7,NULL);
  printf("field create st=%d nodes=%u\n",st,qaws_sweep_rmf_field_node_count(f));
  w=0;
  for(unsigned i=0;i<n128;i++){
    qaws_sweep_rmf_frame fr; memset(&fr,0,sizeof fr);
    qaws_sweep_rmf_field_query(f,t128[i],&fr);
    qaws_vec3 N={my128[3*i],my128[3*i+1],my128[3*i+2]};
    double a=ang(fr.normal,N); if(a>w)w=a;
  }
  printf("adaptiveField(tol1e-7) vs myChain128k max=%.6e\n",w);
  return 0;
}
