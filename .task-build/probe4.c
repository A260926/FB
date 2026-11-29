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
 /* span 3: knots[6]=.5 to knots[7]=.50001. Start frame from a dense walk up to .5 */
 unsigned lead=1u<<20;
 qaws_scalar*tp=malloc((lead+1)*sizeof(qaws_scalar));
 qaws_scalar*fp=malloc(9*(lead+1)*sizeof(qaws_scalar));
 for(unsigned j=0;j<=lead;j++)tp[j]=.49998+( .5-.49998)*(qaws_scalar)j/lead;
 qaws_curve_compute_rotation_minimizing_frames_3d(fp,path,tp,NULL,lead+1);
 qaws_vec3 N0={fp[9*lead+3],fp[9*lead+4],fp[9*lead+5]};
 /* now walks across span 3 at increasing segment counts, all starting with the same frame at .5 */
 unsigned counts[]={4,8,16,32,64,128,256,512,1024,2048,4096,8192,16384};
 qaws_vec3 prevN;int first=1;
 for(unsigned z=0;z<sizeof(counts)/sizeof(counts[0]);z++){
  unsigned n=counts[z];
  qaws_scalar*t=malloc((n+1)*sizeof(qaws_scalar));
  qaws_scalar*f=malloc(9*(n+1)*sizeof(qaws_scalar));
  t[0]=.5;
  for(unsigned j=1;j<=n;j++)t[j]=.5+(.50001-.5)*(qaws_scalar)j/n;
  qaws_curve_compute_rotation_minimizing_frames_3d(f,path,t,&N0,n+1);
  qaws_vec3 N={f[9*n+3],f[9*n+4],f[9*n+5]};
  if(!first)printf("segs=%5u step-angle-to-prev=%.3e\n",n,va(prevN,N));
  prevN=N;first=0;
  free(t);free(f);
 }
 qaws_curve_destroy(path);
 return 0;
}
