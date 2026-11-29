#include "qaws.h"
#include "core/qaws_frame_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

static double va(qaws_vec3 a,qaws_vec3 b){double d=a.x*b.x+a.y*b.y+a.z*b.z;if(d>1)d=1;if(d<-1)d=-1;return acos(d);}
int main(void){
 qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
 qaws_scalar k[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
 qaws_bspline_desc d;memset(&d,0,sizeof d);
 d.dimension=QAWS_DIMENSION_3D;d.degree=3;d.control_points=cp;d.control_point_count=9;d.knots=k;d.knot_count=13;
 qaws_curve*path=NULL;qaws_curve_create_bspline(&path,&d);
 /* reference: one continuous 8192/span walk over the whole domain */
 unsigned steps=8192,n=6*steps+1;
 qaws_scalar*t=malloc(n*sizeof(qaws_scalar)),*f=malloc(9*n*sizeof(qaws_scalar));
 t[0]=0;
 for(unsigned s=0;s<6;s++)for(unsigned j=1;j<=steps;j++)t[s*steps+j]=k[3+s]+(k[4+s]-k[3+s])*(qaws_scalar)j/steps;
 qaws_curve_compute_rotation_minimizing_frames_3d(f,path,t,NULL,n);
 /* now mimic my table: restart at each boundary with coarse per-span segments */
 qaws_eval_result_3d e;qaws_vec3 P0,T0,N0;
 qaws_curve_evaluate_3d(&e,path,0,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
 P0=e.position;double l=sqrt(e.d1.x*e.d1.x+e.d1.y*e.d1.y+e.d1.z*e.d1.z);
 T0.x=e.d1.x/l;T0.y=e.d1.y/l;T0.z=e.d1.z/l;
 N0.x=f[3];N0.y=f[4];N0.z=f[5];
 unsigned per_span[6]={64,8,8,8,8,256};
 for(unsigned s=0;s<6;s++){
  qaws_scalar t0=k[3+s],t1=k[4+s];
  unsigned c=per_span[s];
  qaws_vec3 pP=P0,pT=T0,pN=N0;
  for(unsigned j=1;j<=c;j++){
   qaws_scalar tj=t0+(t1-t0)*(qaws_scalar)j/c;
   qaws_eval_result_3d ej;memset(&ej,0,sizeof ej);
   qaws_curve_evaluate_3d(&ej,path,tj,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
   qaws_vec3 T=ej.d1;double ll=sqrt(T.x*T.x+T.y*T.y+T.z*T.z);T.x/=ll;T.y/=ll;T.z/=ll;
   qaws_vec3 r=qaws_double_reflection(pP,pT,pN,ej.position,T);
   double dd=r.x*T.x+r.y*T.y+r.z*T.z;r.x-=dd*T.x;r.y-=dd*T.y;r.z-=dd*T.z;
   ll=sqrt(r.x*r.x+r.y*r.y+r.z*r.z);r.x/=ll;r.y/=ll;r.z/=ll;
   pP=ej.position;pT=T;pN=r;
  }
  /* reference node at boundary t1 */
  unsigned idx=(s+1)*steps;
  qaws_vec3 rN={f[9*idx+3],f[9*idx+4],f[9*idx+5]};
  printf("span %u boundary %.7g coarse=%u angle=%.3e\n",s,(double)t1,c,va(pN,rN));
  P0=pP;T0=pT;N0=pN;
 }
 qaws_curve_destroy(path);
 return 0;
}
