#include "qaws.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
int main(void){
 qaws_vec2 pp[5]={{.4,0},{.4,.4},{-.4,.4},{-.4,-.4},{.3,-.3}};
 qaws_scalar knots[9]={0,0,0,0,.5,1,1,1,1};
 qaws_bspline_desc pd;memset(&pd,0,sizeof pd);
 pd.dimension=QAWS_DIMENSION_2D;pd.degree=3;pd.control_points=pp;pd.control_point_count=5;pd.knots=knots;pd.knot_count=9;
 qaws_curve*prof=NULL;qaws_curve_create_bspline(&prof,&pd);
 qaws_range r=qaws_curve_get_parameter_range(prof);
 printf("profile range [%g,%g] spans=%u\n",(double)r.min_value,(double)r.max_value,qaws_curve_get_span_count(prof));
 qaws_vec3 cp[9];
 for(unsigned i=0;i<9;i++){double a=.8*i;
  cp[i].x=2*cos(a)+.3*sin(2.1*a);cp[i].y=2*sin(a);cp[i].z=.6*i+.4*cos(1.7*a);}
 qaws_bspline_desc d;memset(&d,0,sizeof d);
 d.dimension=QAWS_DIMENSION_3D;d.degree=3;d.control_points=cp;d.control_point_count=9;
 qaws_curve*path=NULL;qaws_curve_create_bspline(&path,&d);
 qaws_surface_swept_desc sd;memset(&sd,0,sizeof sd);sd.path=path;sd.profile=prof;
 qaws_surface*s=NULL;qaws_surface_create_swept(&s,&sd);
 qaws_surface_swept_set_rmf(s,NULL,1e-6);
 double h=1e-3,wdv=0,wdu=0;
 for(unsigned gi=0;gi<8;gi++)for(unsigned gj=0;gj<5;gj++){
  double u=(gi+.5)/8,v=(gj+.2)/6;
  qaws_surface_eval_result rr;memset(&rr,0,sizeof rr);
  qaws_surface_evaluate(&rr,s,u,v,QAWS_SURFACE_EVAL_POSITION|QAWS_SURFACE_EVAL_DU|QAWS_SURFACE_EVAL_DV
   |QAWS_SURFACE_EVAL_DUU|QAWS_SURFACE_EVAL_DUV|QAWS_SURFACE_EVAL_DVV|QAWS_SURFACE_EVAL_NORMAL);
  qaws_surface_eval_result a,b,a2,b2;memset(&a,0,sizeof a);memset(&b,0,sizeof b);memset(&a2,0,sizeof a2);memset(&b2,0,sizeof b2);
  qaws_surface_evaluate(&a,s,u,v+h,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate(&b,s,u,v-h,QAWS_SURFACE_EVAL_POSITION);
  qaws_surface_evaluate(&a2,s,u,v+h/2,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate(&b2,s,u,v-h/2,QAWS_SURFACE_EVAL_POSITION);
  qaws_vec3 fd;
  fd.x=(4*(a2.position.x-b2.position.x)/h-(a.position.x-b.position.x)/(2*h))/3;
  fd.y=(4*(a2.position.y-b2.position.y)/h-(a.position.y-b.position.y)/(2*h))/3;
  fd.z=(4*(a2.position.z-b2.position.z)/h-(a.position.z-b.position.z)/(2*h))/3;
  wdv=fmax(wdv,fabs(rr.dv.x-fd.x)+fabs(rr.dv.y-fd.y)+fabs(rr.dv.z-fd.z));
  qaws_surface_eval_result c,d,c2,d2;memset(&c,0,sizeof c);memset(&d,0,sizeof d);memset(&c2,0,sizeof c2);memset(&d2,0,sizeof d2);
  qaws_surface_evaluate(&c,s,u+h,v,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate(&d,s,u-h,v,QAWS_SURFACE_EVAL_POSITION);
  qaws_surface_evaluate(&c2,s,u+h/2,v,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate(&d2,s,u-h/2,v,QAWS_SURFACE_EVAL_POSITION);
  if(gi==0&&gj==0)
   printf("POS pu=(%.6f %.6f %.6f) pd=(%.6f %.6f %.6f) pu2=(%.6f %.6f %.6f) pd2=(%.6f %.6f %.6f)\n",
    c.position.x,c.position.y,c.position.z,d.position.x,d.position.y,d.position.z,
    c2.position.x,c2.position.y,c2.position.z,d2.position.x,d2.position.y,d2.position.z);
  qaws_vec3 fdu;
  fdu.x=(4*(c2.position.x-d2.position.x)/h-(c.position.x-d.position.x)/(2*h))/3;
  fdu.y=(4*(c2.position.y-d2.position.y)/h-(c.position.y-d.position.y)/(2*h))/3;
  fdu.z=(4*(c2.position.z-d2.position.z)/h-(c.position.z-d.position.z)/(2*h))/3;
  double ed=fabs(rr.du.x-fdu.x)+fabs(rr.du.y-fdu.y)+fabs(rr.du.z-fdu.z);
  if(ed>wdu)printf("du err %.3e at u=%.4f v=%.4f analytic=(%.4f %.4f %.4f) fd=(%.4f %.4f %.4f)\n",ed,u,v,
   (double)rr.du.x,(double)rr.du.y,(double)rr.du.z,(double)fdu.x,(double)fdu.y,(double)fdu.z);
  wdu=fmax(wdu,ed);
 }
 printf("wdu=%.3e wdv=%.3e\n",wdu,wdv);
 return 0;
}
