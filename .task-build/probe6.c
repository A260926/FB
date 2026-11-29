#include "qaws.h"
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
 unsigned stepsA=2048,stepsB=8192,nA=6*stepsA+1,nB=6*stepsB+1;
 qaws_scalar*tA=malloc(nA*sizeof(qaws_scalar)),*fA=malloc(9*nA*sizeof(qaws_scalar));
 qaws_scalar*tB=malloc(nB*sizeof(qaws_scalar)),*fB=malloc(9*nB*sizeof(qaws_scalar));
 tA[0]=0;tB[0]=0;
 for(unsigned s=0;s<6;s++)for(unsigned j=1;j<=stepsA;j++)tA[s*stepsA+j]=k[3+s]+(k[4+s]-k[3+s])*(qaws_scalar)j/stepsA;
 for(unsigned s=0;s<6;s++)for(unsigned j=1;j<=stepsB;j++)tB[s*stepsB+j]=k[3+s]+(k[4+s]-k[3+s])*(qaws_scalar)j/stepsB;
 qaws_curve_compute_rotation_minimizing_frames_3d(fA,path,tA,NULL,nA);
 qaws_curve_compute_rotation_minimizing_frames_3d(fB,path,tB,NULL,nB);
 for(unsigned s=0;s<=6;s++){
  unsigned iA=s*stepsA,iB=s*stepsB;
  qaws_vec3 NA={fA[9*iA+3],fA[9*iA+4],fA[9*iA+5]};
  qaws_vec3 NB={fB[9*iB+3],fB[9*iB+4],fB[9*iB+5]};
  printf("boundary %.7g 2048-vs-8192 angle=%.3e\n",(double)tA[iA],va(NA,NB));
 }
 free(tA);free(fA);free(tB);free(fB);
 qaws_curve_destroy(path);
 return 0;
}
