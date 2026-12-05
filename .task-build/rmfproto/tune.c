/* Tuning driver: builds the real qaws_sweep_rmf field and measures direction
   error vs the independent per-span dense public RMF reference. */
#include "qaws.h"
#include "qaws_sweep_rmf.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef struct { double x,y,z; } d3;
static d3 dsub(d3 a,d3 b){return (d3){a.x-b.x,a.y-b.y,a.z-b.z};}
static double dd(d3 a,d3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static d3 dc(d3 a,d3 b){return (d3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static double dl(d3 a){return sqrt(dd(a,a));}
static d3 dn(d3 a){double l=dl(a);return (d3){a.x/l,a.y/l,a.z/l};}
static double ang(qaws_vec3 a,qaws_vec3 b){
  double x=(double)a.x,y=(double)a.y,z=(double)a.z;
  double u=(double)b.x,v=(double)b.y,w=(double)b.z;
  double c=(x*u+y*v+z*w)/(sqrt(x*x+y*y+z*z)*sqrt(u*u+v*v+w*w));
  if(c>1)c=1;if(c<-1)c=-1;return acos(c);
}
static qaws_vec3 legacy_start(qaws_curve* c,double t){
  qaws_eval_result_3d e; memset(&e,0,sizeof e);
  qaws_curve_evaluate_3d(&e,c,(qaws_scalar)t,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
  d3 T=dn((d3){e.d1.x,e.d1.y,e.d1.z});
  d3 up = fabs(T.x)<0.9 ? (d3){1,0,0} : (d3){0,1,0};
  d3 B=dn(dc(T,up));
  d3 N=dn(dc(B,T));
  return (qaws_vec3){(qaws_scalar)N.x,(qaws_scalar)N.y,(qaws_scalar)N.z};
}
static qaws_curve* make_narrow(double scale){
  qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
  double kv[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
  qaws_scalar k[13]; for(int i=0;i<13;i++)k[i]=(qaws_scalar)(kv[i]*scale);
  qaws_bspline_desc bd; memset(&bd,0,sizeof bd);
  bd.dimension=QAWS_DIMENSION_3D;bd.degree=3;bd.control_points=cp;bd.control_point_count=9;
  bd.knots=k;bd.knot_count=13;
  qaws_curve* c=NULL; if(qaws_curve_create_bspline(&c,&bd)){fprintf(stderr,"create fail\n");exit(1);} return c;
}
static qaws_curve* make_inflect(void){
  qaws_vec3 c[4]={{0,-.125,0},{1./3,.125,0},{2./3,-.125,0},{1,.125,0}};
  qaws_bezier_desc d={QAWS_DIMENSION_3D,3,c,4};
  qaws_curve* p=NULL; if(qaws_curve_create_bezier(&p,&d))exit(1); return p;
}
static qaws_scalar* ref_params(double const* b,unsigned nb,unsigned ref,unsigned* nout){
  unsigned n=(nb-1)*ref+1; qaws_scalar* ts=malloc(n*sizeof*ts); ts[0]=(qaws_scalar)b[0];
  unsigned idx=1;
  for(unsigned s=0;s+1<nb;s++)for(unsigned j=1;j<=ref;j++)
    ts[idx++]=(qaws_scalar)(b[s]+(b[s+1]-b[s])*(double)j/ref);
  *nout=n; return ts;
}
static void case_run(char const* name,qaws_curve* c,double const* b,unsigned nb,qaws_vec3 init){
  enum{REF=8192, REF2=32768};
  unsigned nref; qaws_scalar* ts=ref_params(b,nb,REF,&nref);
  qaws_scalar* fr=malloc((size_t)nref*9*sizeof*fr);
  if(qaws_curve_compute_rotation_minimizing_frames_3d(fr,c,ts,&init,nref)){fprintf(stderr,"ref fail\n");exit(1);}
  unsigned n2; qaws_scalar* ts2=ref_params(b,nb,REF2,&n2);
  qaws_scalar* fr2=malloc((size_t)n2*9*sizeof*fr2);
  if(qaws_curve_compute_rotation_minimizing_frames_3d(fr2,c,ts2,&init,n2)){fprintf(stderr,"ref2 fail\n");exit(1);}
  /* reference self-convergence: ref8k vs ref32k at matched coords (stride 4) */
  double wself=0;
  for(unsigned s=0;s+1<nb;s++)for(unsigned j=0;j<=REF;j++){
    unsigned i8=s*REF+j, i32=s*REF2+4*j;
    qaws_vec3 A={fr[9*i8+3],fr[9*i8+4],fr[9*i8+5]};
    qaws_vec3 Bv={fr2[9*i32+3],fr2[9*i32+4],fr2[9*i32+5]};
    double a=ang(A,Bv); if(a>wself)wself=a;
  }
  printf("%s refSelfConv(8kvs32k)=%.3e\n",name,wself);
  double tols[]={1e-3,1e-4,1e-5,1e-6,1e-7};
  for(unsigned ti=0;ti<5;ti++){
    qaws_sweep_rmf_field* f=NULL;
    qaws_status st=qaws_sweep_rmf_field_create(&f,c,&init,(qaws_scalar)tols[ti],NULL);
    if(st){printf("%s tol=%.0e CREATE_FAIL st=%d\n",name,tols[ti],st);continue;}
    double worst=0,worst2=0; unsigned where=0,where2=0;
    for(unsigned i=0;i<nref;i++){
      qaws_sweep_rmf_frame frq; memset(&frq,0,sizeof frq);
      st=qaws_sweep_rmf_field_query(f,ts[i],&frq);
      if(st){printf("query fail %d\n",st);exit(1);}
      qaws_vec3 Nr={fr[9*i+3],fr[9*i+4],fr[9*i+5]};
      double a=ang(frq.normal,Nr);
      if(a>worst){worst=a;where=i;}
    }
    for(unsigned i=0;i<n2;i++){
      qaws_sweep_rmf_frame frq; memset(&frq,0,sizeof frq);
      st=qaws_sweep_rmf_field_query(f,ts2[i],&frq);
      if(st){printf("query2 fail %d\n",st);exit(1);}
      qaws_vec3 Nr={fr2[9*i+3],fr2[9*i+4],fr2[9*i+5]};
      double a=ang(frq.normal,Nr);
      if(a>worst2){worst2=a;where2=i;}
    }
    printf("%s tol=%.0e nodes=%6u errVs8k=%.3e@%u errVs32k=%.3e@%u t2=%.10g\n",
           name,tols[ti],qaws_sweep_rmf_field_node_count(f),worst,where,worst2,where2,(double)ts2[where2]);
    qaws_sweep_rmf_field_destroy(f,NULL);
  }
  free(ts);free(fr);free(ts2);free(fr2);
}
int main(void){
  double b1[7]={0,.49998,.49999,.5,.50001,.50002,1};
  qaws_curve* cn=make_narrow(1.0);
  qaws_vec3 i1=legacy_start(cn,0);
  case_run("narrow1 ",cn,b1,7,i1);
  qaws_curve_destroy(cn);
  double b10[7]={0,4.9998,4.9999,5,5.0001,5.0002,10};
  qaws_curve* cn10=make_narrow(10.0);
  qaws_vec3 i10=legacy_start(cn10,0);
  case_run("narrow10",cn10,b10,7,i10);
  qaws_curve_destroy(cn10);
  qaws_curve* cb=make_inflect();
  double bb[2]={0,1};
  qaws_vec3 ib=legacy_start(cb,0);
  /* also a tilted initial normal for the planar inflection curve */
  qaws_vec3 it={0.3,0.4,0.8660254};
  {double l=sqrt(.09+.16+.75);it.x/=l;it.y/=l;it.z/=l;}
  case_run("inflectL",cb,bb,2,ib);
  case_run("inflectT",cb,bb,2,it);
  qaws_curve_destroy(cb);
  return 0;
}
