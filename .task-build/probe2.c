#include "qaws.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

static double vl(qaws_vec3 a){return sqrt((double)a.x*a.x+(double)a.y*a.y+(double)a.z*a.z);}

int main(void){
 qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
 qaws_scalar k[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
 qaws_bspline_desc d;memset(&d,0,sizeof d);
 d.dimension=QAWS_DIMENSION_3D;d.degree=3;d.control_points=cp;d.control_point_count=9;d.knots=k;d.knot_count=13;
 qaws_curve*path=NULL;qaws_curve_create_bspline(&path,&d);
 qaws_surface_pipe_desc pd={path,1,1};qaws_surface*pipe=NULL;
 qaws_surface_create_pipe(&pipe,&pd);
 qaws_surface_pipe_set_rmf(pipe,NULL,1e-7);
 for(int density=0;density<4;density++){
 unsigned steps=(density==0?1024:density==1?2048:density==2?4096:8192);
 /* dense reference containing exact query nodes */
 double qs[7]={0,.25,.49998,.499995,.5,.500015,1};
 unsigned base=6*steps+1,n=base+7;
 qaws_scalar*t=malloc(n*sizeof(qaws_scalar)),*fr=malloc(9*n*sizeof(qaws_scalar));
 t[0]=0;
 for(unsigned s=0;s<6;s++)for(unsigned j=1;j<=steps;j++)t[s*steps+j]=k[3+s]+(k[4+s]-k[3+s])*(qaws_scalar)j/steps;
 for(int i=0;i<7;i++)t[base+i]=qs[i];
 for(unsigned a=1;a<n;a++){qaws_scalar key=t[a];unsigned b=a;while(b>0&&t[b-1]>key){t[b]=t[b-1];b--;}t[b]=key;}
 unsigned m=0;for(unsigned a=1;a<n;a++)if(t[a]!=t[m])t[++m]=t[a];n=m+1;
 qaws_curve_compute_rotation_minimizing_frames_3d(fr,path,t,NULL,n);
 for(int i=0;i<7;i++){
  qaws_scalar u=qs[i];
  unsigned idx=0;for(unsigned qq=0;qq<n;qq++)if(t[qq]<=u&&(qq+1>=n||t[qq+1]>u)){idx=qq;break;}
  qaws_surface_eval_result r;memset(&r,0,sizeof r);
  qaws_surface_evaluate(&r,pipe,u,0,QAWS_SURFACE_EVAL_POSITION);
  qaws_eval_result_3d e;memset(&e,0,sizeof e);
  qaws_curve_evaluate_3d(&e,path,u,QAWS_EVAL_FLAG_POSITION);
  qaws_vec3 got={r.position.x-e.position.x,r.position.y-e.position.y,r.position.z-e.position.z};
  double l=vl(got);got.x/=l;got.y/=l;got.z/=l;
  qaws_vec3 ref={fr[9*idx+3],fr[9*idx+4],fr[9*idx+5]};
  double dot=got.x*ref.x+got.y*ref.y+got.z*ref.z;if(dot>1)dot=1;if(dot<-1)dot=-1;
  printf("steps=%u u=%.7g ",steps,(double)u);
  printf("u=%.7g got=(%.10f %.10f %.10f) ref=(%.10f %.10f %.10f) angle=%.3e\n",(double)u,
    (double)got.x,(double)got.y,(double)got.z,(double)ref.x,(double)ref.y,(double)ref.z,acos(dot));
 }
 free(t);free(fr);
 }
 qaws_surface_destroy(pipe);qaws_curve_destroy(path);
 return 0;
}
