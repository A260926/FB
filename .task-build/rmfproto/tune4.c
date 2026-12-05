/* Final tuning: chord-angle field error vs dense library RMF reference,
   tolerance sweep, narrow guide + inflection Bezier, default module constants. */
#include "qaws.h"
#include "qaws_sweep_rmf.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static double chord_ang(qaws_vec3 a,qaws_vec3 b){
  double x=(double)a.x-(double)b.x,y=(double)a.y-(double)b.y,z=(double)a.z-(double)b.z;
  double ch=sqrt(x*x+y*y+z*z)/2.0; if(ch>1)ch=1; return 2*asin(ch);
}
static qaws_vec3 legacy_start(qaws_curve* c,double t){
  qaws_eval_result_3d e; memset(&e,0,sizeof e);
  qaws_curve_evaluate_3d(&e,c,(qaws_scalar)t,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
  rmf_d3 T=rmf_normalize(rmf_from_vec3(e.d1));
  rmf_d3 up = fabs(T.x)<0.9 ? (rmf_d3){1,0,0} : (rmf_d3){0,1,0};
  rmf_d3 B=rmf_normalize(rmf_cross(T,up));
  rmf_d3 N=rmf_normalize(rmf_cross(B,T));
  return rmf_to_vec3(N);
}
static qaws_curve* make_narrow(double scale){
  qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
  double kv[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
  qaws_scalar k[13]; for(int i=0;i<13;i++)k[i]=(qaws_scalar)(kv[i]*scale);
  qaws_bspline_desc bd; memset(&bd,0,sizeof bd);
  bd.dimension=QAWS_DIMENSION_3D;bd.degree=3;bd.control_points=cp;bd.control_point_count=9;
  bd.knots=k;bd.knot_count=13;
  qaws_curve* c=NULL; if(qaws_curve_create_bspline(&c,&bd))exit(1); return c;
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
static void run(char const* name,qaws_curve* c,double const* b,unsigned nb,qaws_vec3 init,unsigned refden){
  unsigned n; qaws_scalar* ts=ref_params(b,nb,refden,&n);
  qaws_scalar* fr=malloc((size_t)n*9*sizeof*fr);
  if(qaws_curve_compute_rotation_minimizing_frames_3d(fr,c,ts,&init,n)){fprintf(stderr,"ref fail\n");exit(1);}
  double tols[]={1e-3,1e-4,1e-5,1e-6,1e-7};
  for(unsigned ti=0;ti<5;ti++){
    qaws_sweep_rmf_field* f=NULL;
    qaws_status st=qaws_sweep_rmf_field_create(&f,c,&init,(qaws_scalar)tols[ti],NULL);
    if(st){printf("%s tol=%.0e FAIL %d\n",name,tols[ti],st);continue;}
    double w=0; unsigned wi=0;
    for(unsigned i=0;i<n;i++){
      qaws_sweep_rmf_frame q; memset(&q,0,sizeof q);
      qaws_sweep_rmf_field_query(f,ts[i],&q);
      qaws_vec3 Nr={fr[9*i+3],fr[9*i+4],fr[9*i+5]};
      double a=chord_ang(q.normal,Nr); if(a>w){w=a;wi=i;}
    }
    printf("%s tol=%.0e nodes=%5u chordErr=%.3e@%u t=%.8g\n",
           name,tols[ti],qaws_sweep_rmf_field_node_count(f),w,wi,(double)ts[wi]);
    qaws_sweep_rmf_field_destroy(f,NULL);
  }
  free(ts);free(fr);
}
int main(void){
  double b1[7]={0,.49998,.49999,.5,.50001,.50002,1};
  qaws_curve* cn=make_narrow(1.0);
  run("narrow1 ",cn,b1,7,legacy_start(cn,0),16384);
  qaws_curve_destroy(cn);
  double b10[7]={0,4.9998,4.9999,5,5.0001,5.0002,10};
  qaws_curve* cn10=make_narrow(10.0);
  run("narrow10",cn10,b10,7,legacy_start(cn10,0),16384);
  qaws_curve_destroy(cn10);
  qaws_curve* cb=make_inflect();
  double bb[2]={0,1};
  run("inflectL",cb,bb,2,legacy_start(cb,0),16384);
  qaws_vec3 tilt={0.3f,0.4f,0.8660254f}; double l=sqrt(.09+.16+.75);
  tilt.x=(qaws_scalar)(.3/l);tilt.y=(qaws_scalar)(.4/l);tilt.z=(qaws_scalar)(.8660254/l);
  run("inflectT",cb,bb,2,tilt,16384);
  qaws_curve_destroy(cb);
  return 0;
}
