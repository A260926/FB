#include "qaws.h"
#include <core/qaws_frame_core.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

static double va(qaws_vec3 a,qaws_vec3 b){double d=a.x*b.x+a.y*b.y+a.z*b.z;if(d>1)d=1;if(d<-1)d=-1;return acos(d);}
static qaws_vec3 unit(qaws_vec3 v){double l=sqrt(v.x*v.x+v.y*v.y+v.z*v.z);v.x/=l;v.y/=l;v.z/=l;return v;}

/* total tangent turn of a span from a 64-probe sample */
static double span_turn(qaws_curve*path,double t0,double t1){
 double th=0;qaws_vec3 prev={0,0,0};
 for(unsigned j=0;j<=64;j++){
  qaws_eval_result_3d e;memset(&e,0,sizeof e);
  qaws_curve_evaluate_3d(&e,path,t0+(t1-t0)*(double)j/64.0,QAWS_EVAL_FLAG_D1);
  qaws_vec3 T=unit(e.d1);
  if(j){double d=prev.x*T.x+prev.y*T.y+prev.z*T.z;if(d>1)d=1;if(d<-1)d=-1;th+=acos(d);}
  prev=T;
 }
 return th;
}

int main(void){
 qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
 qaws_scalar k[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
 qaws_bspline_desc d;memset(&d,0,sizeof d);
 d.dimension=QAWS_DIMENSION_3D;d.degree=3;d.control_points=cp;d.control_point_count=9;d.knots=k;d.knot_count=13;
 qaws_curve*path=NULL;qaws_curve_create_bspline(&path,&d);
 double tols[5]={1e-3,1e-4,1e-5,1e-6,1e-7};
 for(int z=0;z<5;z++){
  double work=tols[z]/4.0;
  /* dense global reference */
  unsigned steps=8192,n=6*steps+1;
  qaws_scalar*t=malloc(n*sizeof(qaws_scalar)),*f=malloc(9*n*sizeof(qaws_scalar));
  t[0]=0;for(unsigned s=0;s<6;s++)for(unsigned j=1;j<=steps;j++)t[s*steps+j]=k[3+s]+(k[4+s]-k[3+s])*(qaws_scalar)j/steps;
  qaws_curve_compute_rotation_minimizing_frames_3d(f,path,t,NULL,n);
  /* simulate the table: per-span n from the turn formula, transport continuously */
  qaws_eval_result_3d e;memset(&e,0,sizeof e);
  qaws_curve_evaluate_3d(&e,path,0,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
  qaws_vec3 P=e.position,T=unit(e.d1),N={f[3],f[4],f[5]};
  double worst=0;
  for(unsigned s=0;s<6;s++){
   double t0=k[3+s],t1=k[4+s];
   double th=span_turn(path,t0,t1);
   unsigned cnt=1;
   if(th>0){double nc=pow(th*th*th*th/work,1.0/3.0);cnt=(unsigned)ceil(nc);if(cnt<1)cnt=1;if(cnt>4096)cnt=4096;}
   for(unsigned j=1;j<=cnt;j++){
    qaws_scalar tj=t0+(t1-t0)*(qaws_scalar)j/cnt;
    qaws_eval_result_3d ej;memset(&ej,0,sizeof ej);
    qaws_curve_evaluate_3d(&ej,path,tj,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
    qaws_vec3 Tj=unit(ej.d1);
    qaws_vec3 r=qaws_double_reflection(P,T,N,ej.position,Tj);
    double dd=r.x*Tj.x+r.y*Tj.y+r.z*Tj.z;r.x-=dd*Tj.x;r.y-=dd*Tj.y;r.z-=dd*Tj.z;
    r=unit(r);P=ej.position;T=Tj;N=r;
   }
   unsigned idx=(s+1)*steps;
   qaws_vec3 rN={f[9*idx+3],f[9*idx+4],f[9*idx+5]};
   double a=va(N,rN);if(a>worst)worst=a;
  }
  printf("tol %.0e worst-boundary-error %.3e\n",tols[z],worst);
  free(t);free(f);
 }
 qaws_curve_destroy(path);
 return 0;
}
