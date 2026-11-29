#include "qaws.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
int main(void){
 qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
 qaws_scalar k[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
 qaws_bspline_desc d;memset(&d,0,sizeof d);
 d.dimension=QAWS_DIMENSION_3D;d.degree=3;d.control_points=cp;d.control_point_count=9;d.knots=k;d.knot_count=13;
 qaws_curve*path=NULL;qaws_curve_create_bspline(&path,&d);
 qaws_vec2 pp[2]={{1,0},{1,.25}};
 qaws_bezier_desc pd;memset(&pd,0,sizeof pd);
 pd.dimension=QAWS_DIMENSION_2D;pd.degree=1;pd.control_points=pp;pd.control_point_count=2;
 qaws_curve*prof=NULL;qaws_curve_create_bezier(&prof,&pd);
 qaws_surface_swept_desc sd;memset(&sd,0,sizeof sd);sd.path=path;sd.profile=prof;
 qaws_surface*s=NULL;qaws_surface_create_swept(&s,&sd);
 qaws_surface_swept_set_rmf(s,NULL,1e-6);
 double u=.5,v=.3;
 qaws_surface_eval_result r;memset(&r,0,sizeof r);
 qaws_surface_evaluate(&r,s,u,v,QAWS_SURFACE_EVAL_DU);
 printf("analytic du=(%.4f %.4f %.4f)\n",(double)r.du.x,(double)r.du.y,(double)r.du.z);
 double hs[4]={1e-3,1e-4,1e-5,1e-6};
 for(int z=0;z<4;z++){
  double h=hs[z];
  qaws_surface_eval_result a,b;memset(&a,0,sizeof a);memset(&b,0,sizeof b);
  qaws_surface_evaluate(&a,s,u+h,v,QAWS_SURFACE_EVAL_POSITION);
  qaws_surface_evaluate(&b,s,u-h,v,QAWS_SURFACE_EVAL_POSITION);
  qaws_vec3 fd={(a.position.x-b.position.x)/(2*h),(a.position.y-b.position.y)/(2*h),(a.position.z-b.position.z)/(2*h)};
  printf("h=%.0e central-du=(%.4f %.4f %.4f)\n",h,(double)fd.x,(double)fd.y,(double)fd.z);
 }
 qaws_surface_destroy(s);qaws_curve_destroy(prof);qaws_curve_destroy(path);
 return 0;
}
