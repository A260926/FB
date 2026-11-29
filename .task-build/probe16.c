#include "qaws_both.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
int main(void){
 qaws_vec2_f64 pp[5]={{.4,0},{.4,.4},{-.4,.4},{-.4,-.4},{.3,-.3}};
 qaws_f64 knots[9]={0,0,0,0,.5,1,1,1,1};
 qaws_bspline_desc_f64 pd;memset(&pd,0,sizeof pd);
 pd.dimension=QAWS_DIMENSION_3D-1;pd.degree=3;pd.control_points=pp;pd.control_point_count=5;pd.knots=knots;pd.knot_count=9;
 qaws_curve_f64*prof=NULL;qaws_curve_create_bspline_f64(&prof,&pd);
 qaws_vec3_f64 cp[9];
 for(unsigned i=0;i<9;i++){double a=.8*i;
  cp[i].x=2*cos(a)+.3*sin(2.1*a);cp[i].y=2*sin(a);cp[i].z=.6*i+.4*cos(1.7*a);}
 qaws_bspline_desc_f64 d;memset(&d,0,sizeof d);
 d.dimension=QAWS_DIMENSION_3D;d.degree=3;d.control_points=cp;d.control_point_count=9;
 qaws_curve_f64*path=NULL;qaws_curve_create_bspline_f64(&path,&d);
 qaws_surface_swept_desc_f64 sd;memset(&sd,0,sizeof sd);sd.path=path;sd.profile=prof;
 qaws_surface_f64*s=NULL;qaws_surface_create_swept_f64(&s,&sd);
 qaws_surface_swept_set_rmf_f64(s,NULL,1e-6);
 double h=1e-3,wdu=0,wdv=0;
 for(unsigned gi=0;gi<8;gi++)for(unsigned gj=0;gj<5;gj++){
  double u=(gi+.5)/8,v=(gj+.2)/6;
  qaws_surface_eval_result_f64 rr;memset(&rr,0,sizeof rr);
  qaws_surface_evaluate_f64(&rr,s,u,v,QAWS_SURFACE_EVAL_DU|QAWS_SURFACE_EVAL_DV);
  qaws_surface_eval_result_f64 a,b,a2,b2;memset(&a,0,sizeof a);memset(&b,0,sizeof b);memset(&a2,0,sizeof a2);memset(&b2,0,sizeof b2);
  qaws_surface_evaluate_f64(&a,s,u,v+h,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate_f64(&b,s,u,v-h,QAWS_SURFACE_EVAL_POSITION);
  qaws_surface_evaluate_f64(&a2,s,u,v+h/2,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate_f64(&b2,s,u,v-h/2,QAWS_SURFACE_EVAL_POSITION);
  qaws_vec3_f64 fd;
  fd.x=(4*(a2.position.x-b2.position.x)/h-(a.position.x-b.position.x)/(2*h))/3;
  fd.y=(4*(a2.position.y-b2.position.y)/h-(a.position.y-b.position.y)/(2*h))/3;
  fd.z=(4*(a2.position.z-b2.position.z)/h-(a.position.z-b.position.z)/(2*h))/3;
  wdv=fmax(wdv,fabs(rr.dv.x-fd.x)+fabs(rr.dv.y-fd.y)+fabs(rr.dv.z-fd.z));
  qaws_surface_eval_result_f64 c,dd,c2,d2;memset(&c,0,sizeof c);memset(&dd,0,sizeof dd);memset(&c2,0,sizeof c2);memset(&d2,0,sizeof d2);
  qaws_surface_evaluate_f64(&c,s,u+h,v,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate_f64(&dd,s,u-h,v,QAWS_SURFACE_EVAL_POSITION);
  qaws_surface_evaluate_f64(&c2,s,u+h/2,v,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate_f64(&d2,s,u-h/2,v,QAWS_SURFACE_EVAL_POSITION);
  qaws_vec3_f64 fdu;
  fdu.x=(4*(c2.position.x-d2.position.x)/h-(c.position.x-dd.position.x)/(2*h))/3;
  fdu.y=(4*(c2.position.y-d2.position.y)/h-(c.position.y-dd.position.y)/(2*h))/3;
  fdu.z=(4*(c2.position.z-d2.position.z)/h-(c.position.z-dd.position.z)/(2*h))/3;
  wdu=fmax(wdu,fabs(rr.du.x-fdu.x)+fabs(rr.du.y-fdu.y)+fabs(rr.du.z-fdu.z));
 }
 printf("both.h wdu=%.3e wdv=%.3e\n",wdu,wdv);
 return 0;
}
