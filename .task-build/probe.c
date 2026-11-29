#include "qaws.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

static double vlen(qaws_vec3 a){return sqrt((double)a.x*a.x+(double)a.y*a.y+(double)a.z*a.z);}
static double vang(qaws_vec3 a,qaws_vec3 b){double d=a.x*b.x+a.y*b.y+a.z*b.z;if(d>1)d=1;if(d<-1)d=-1;return acos(d);}

int main(void){
 qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
 qaws_scalar k[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
 qaws_bspline_desc d;memset(&d,0,sizeof d);
 d.dimension=QAWS_DIMENSION_3D;d.degree=3;d.control_points=cp;d.control_point_count=9;d.knots=k;d.knot_count=13;
 qaws_curve*path=NULL;qaws_curve_create_bspline(&path,&d);
 qaws_surface_pipe_desc pd={path,1,1};qaws_surface*pipe=NULL;
 qaws_surface_create_pipe(&pipe,&pd);
 qaws_scalar us[7]={0,.25,.49998,.499995,.5,.500015,1};
 qaws_scalar ts[7];qaws_range rng=qaws_curve_get_parameter_range(path);
 for(int i=0;i<7;i++)ts[i]=rng.min_value+us[i]*(rng.max_value-rng.min_value);
 double tols[5]={1e-3,1e-4,1e-5,1e-6,1e-7};
 for(int z=0;z<5;z++){
  qaws_surface_pipe_set_rmf(pipe,NULL,tols[z]);
  for(int steps=64;steps<=4096;steps*=2){
   unsigned base=6*steps+1;unsigned n=base+7;qaws_scalar*t=malloc(n*sizeof(qaws_scalar)),*fr=malloc(9*n*sizeof(qaws_scalar));
   t[0]=0;
   for(unsigned s=0;s<6;s++)for(unsigned j=1;j<=steps;j++)t[s*steps+j]=k[3+s]+(k[4+s]-k[3+s])*(qaws_scalar)j/steps;
   for(int i=0;i<7;i++)t[base+i]=ts[i];
   /* sort + dedup */
   for(unsigned a=1;a<n;a++){qaws_scalar key=t[a];unsigned b=a;while(b>0&&t[b-1]>key){t[b]=t[b-1];b--;}t[b]=key;}
   unsigned m=0;for(unsigned a=1;a<n;a++)if(t[a]!=t[m])t[++m]=t[a];n=m+1;
   qaws_curve_compute_rotation_minimizing_frames_3d(fr,path,t,NULL,n);
   double worst=0;
   for(int i=0;i<7;i++){
    qaws_surface_eval_result r;memset(&r,0,sizeof r);
    qaws_surface_evaluate(&r,pipe,us[i],0,QAWS_SURFACE_EVAL_POSITION);
    qaws_eval_result_3d e;memset(&e,0,sizeof e);
    qaws_curve_evaluate_3d(&e,path,ts[i],QAWS_EVAL_FLAG_POSITION);
    qaws_vec3 got={r.position.x-e.position.x,r.position.y-e.position.y,r.position.z-e.position.z};
    double l=vlen(got);got.x/=l;got.y/=l;got.z/=l;
    /* find node index */
    unsigned idx=0;for(unsigned qq=0;qq<n;qq++)if(t[qq]<=ts[i]&&(qq+1>=n||t[qq+1]>ts[i])){idx=qq;break;}
    qaws_vec3 ref={fr[9*idx+3],fr[9*idx+4],fr[9*idx+5]};
    double a=vang(got,ref);if(a>worst)worst=a;
    if(steps==256&&(z==0||z==4))printf("   u=%.7g idx=%u angle=%.3e\n",(double)us[i],idx,a);
   }
   printf("tol %.0e refsteps %4u worst %.3e\n",tols[z],steps,worst);
   free(t);free(fr);
  }
 }
 qaws_surface_destroy(pipe);qaws_curve_destroy(path);
 return 0;
}
