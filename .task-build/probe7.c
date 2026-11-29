#include "qaws.h"
#include <core/qaws_frame_core.h>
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
 /* dense reference frames at span1 boundaries and a dense interior chain */
 unsigned refsteps=8192;
 qaws_scalar t0=.49998,t1=.49999;
 qaws_scalar*tr=malloc((refsteps+1)*sizeof(qaws_scalar)),*fr=malloc(9*(refsteps+1)*sizeof(qaws_scalar));
 for(unsigned j=0;j<=refsteps;j++)tr[j]=t0+(t1-t0)*(qaws_scalar)j/refsteps;
 /* initial frame at t0 from a long global walk */
 unsigned lead=1u<<20;
 qaws_scalar*tl=malloc((lead+1)*sizeof(qaws_scalar)),*fl=malloc(9*(lead+1)*sizeof(qaws_scalar));
 for(unsigned j=0;j<=lead;j++)tl[j]=(t0)*(qaws_scalar)j/lead;
 qaws_curve_compute_rotation_minimizing_frames_3d(fl,path,tl,NULL,lead+1);
 qaws_vec3 N0={fl[9*lead+3],fl[9*lead+4],fl[9*lead+5]};
 qaws_curve_compute_rotation_minimizing_frames_3d(fr,path,tr,&N0,refsteps+1);
 qaws_vec3 refN={fr[9*refsteps+3],fr[9*refsteps+4],fr[9*refsteps+5]};
 qaws_eval_result_3d e0;memset(&e0,0,sizeof e0);
 qaws_curve_evaluate_3d(&e0,path,t0,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
 qaws_vec3 P=e0.position,T=e0.d1;double l=sqrt(T.x*T.x+T.y*T.y+T.z*T.z);T.x/=l;T.y/=l;T.z/=l;
 unsigned counts[]={1,2,4,8,16,32,64,128,256,512,1024,2048,4096,8192};
 for(unsigned z=0;z<sizeof(counts)/sizeof(counts[0]);z++){
  unsigned c=counts[z];qaws_vec3 pP=P,pT=T,pN=N0;
  for(unsigned j=1;j<=c;j++){
   qaws_scalar tj=t0+(t1-t0)*(qaws_scalar)j/c;
   qaws_eval_result_3d ej;memset(&ej,0,sizeof ej);
   qaws_curve_evaluate_3d(&ej,path,tj,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
   qaws_vec3 Tj=ej.d1;double ll=sqrt(Tj.x*Tj.x+Tj.y*Tj.y+Tj.z*Tj.z);Tj.x/=ll;Tj.y/=ll;Tj.z/=ll;
   qaws_vec3 r=qaws_double_reflection(pP,pT,pN,ej.position,Tj);
   double dd=r.x*Tj.x+r.y*Tj.y+r.z*Tj.z;r.x-=dd*Tj.x;r.y-=dd*Tj.y;r.z-=dd*Tj.z;
   ll=sqrt(r.x*r.x+r.y*r.y+r.z*r.z);r.x/=ll;r.y/=ll;r.z/=ll;
   pP=ej.position;pT=Tj;pN=r;
  }
  printf("span1 segs=%5u angle-to-dense=%.3e\n",c,va(pN,refN));
 }
 qaws_curve_destroy(path);
 return 0;
}
