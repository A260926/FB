#include "qaws.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
static double l1(qaws_vec3 a,qaws_vec3 b){return fabs(a.x-b.x)+fabs(a.y-b.y)+fabs(a.z-b.z);}
int main(void){
 qaws_vec3 cp[9];
 for(unsigned i=0;i<9;i++){double a=.8*i;
  cp[i].x=2*cos(a)+.3*sin(2.1*a);cp[i].y=2*sin(a);cp[i].z=.6*i+.4*cos(1.7*a);}
 qaws_bspline_desc d;memset(&d,0,sizeof d);
 d.dimension=QAWS_DIMENSION_3D;d.degree=3;d.control_points=cp;d.control_point_count=9;
 qaws_curve*path=NULL;qaws_curve_create_bspline(&path,&d);
 qaws_vec2 pp[2]={{1,0},{1,.25}};
 qaws_bezier_desc pd;memset(&pd,0,sizeof pd);
 pd.dimension=QAWS_DIMENSION_2D;pd.degree=1;pd.control_points=pp;pd.control_point_count=2;
 qaws_curve*prof=NULL;qaws_curve_create_bezier(&prof,&pd);
 qaws_surface_swept_desc sd;memset(&sd,0,sizeof sd);sd.path=path;sd.profile=prof;
 qaws_surface*s=NULL;qaws_surface_create_swept(&s,&sd);
 qaws_surface_swept_set_rmf(s,NULL,1e-6);
 double h=1e-3,wdv=0,wduv=0,wdvv=0;
 for(unsigned gi=0;gi<8;gi++)for(unsigned gj=0;gj<5;gj++){
  double u=(gi+0.5)/8.0,v=(gj+0.2)/6.0;
  qaws_surface_eval_result r;memset(&r,0,sizeof r);
  qaws_surface_evaluate(&r,s,u,v,QAWS_SURFACE_EVAL_DV|QAWS_SURFACE_EVAL_DUV|QAWS_SURFACE_EVAL_DVV);
  qaws_surface_eval_result a,b,a2,b2;memset(&a,0,sizeof a);memset(&b,0,sizeof b);memset(&a2,0,sizeof a2);memset(&b2,0,sizeof b2);
  qaws_surface_evaluate(&a,s,u,v+h,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate(&b,s,u,v-h,QAWS_SURFACE_EVAL_POSITION);
  qaws_surface_evaluate(&a2,s,u,v+h/2,QAWS_SURFACE_EVAL_POSITION);qaws_surface_evaluate(&b2,s,u,v-h/2,QAWS_SURFACE_EVAL_POSITION);
  qaws_vec3 fd,fdvv;
  qaws_vec3 pc;qaws_surface_eval_result rc;memset(&rc,0,sizeof rc);qaws_surface_evaluate(&rc,s,u,v,QAWS_SURFACE_EVAL_POSITION);pc=rc.position;
  fd.x=(4*(a2.position.x-b2.position.x)/h-(a.position.x-b.position.x)/(2*h))/3;
  fd.y=(4*(a2.position.y-b2.position.y)/h-(a.position.y-b.position.y)/(2*h))/3;
  fd.z=(4*(a2.position.z-b2.position.z)/h-(a.position.z-b.position.z)/(2*h))/3;
  fdvv.x=(16.0*(a2.position.x+b2.position.x-2*pc.x)/(h*h/4)-(a.position.x+b.position.x-2*pc.x)/(h*h))/3;
  fdvv.y=(16.0*(a2.position.y+b2.position.y-2*pc.y)/(h*h/4)-(a.position.y+b.position.y-2*pc.y)/(h*h))/3;
  fdvv.z=(16.0*(a2.position.z+b2.position.z-2*pc.z)/(h*h/4)-(a.position.z+b.position.z-2*pc.z)/(h*h))/3;
  qaws_surface_eval_result ca,cb,ca2,cb2;memset(&ca,0,sizeof ca);memset(&cb,0,sizeof cb);memset(&ca2,0,sizeof ca2);memset(&cb2,0,sizeof cb2);
  qaws_surface_evaluate(&ca,s,u+h,v,QAWS_SURFACE_EVAL_DV);qaws_surface_evaluate(&cb,s,u-h,v,QAWS_SURFACE_EVAL_DV);
  qaws_surface_evaluate(&ca2,s,u+h/2,v,QAWS_SURFACE_EVAL_DV);qaws_surface_evaluate(&cb2,s,u-h/2,v,QAWS_SURFACE_EVAL_DV);
  qaws_vec3 fduv;
  fduv.x=(4*(ca2.dv.x-cb2.dv.x)/h-(ca.dv.x-cb.dv.x)/(2*h))/3;
  fduv.y=(4*(ca2.dv.y-cb2.dv.y)/h-(ca.dv.y-cb.dv.y)/(2*h))/3;
  fduv.z=(4*(ca2.dv.z-cb2.dv.z)/h-(ca.dv.z-cb.dv.z)/(2*h))/3;
  wdv=fmax(wdv,l1(r.dv,fd));wduv=fmax(wduv,l1(r.duv,fduv));wdvv=fmax(wdvv,l1(r.dvv,fdvv));
 }
 printf("wdv=%.3e wduv=%.3e wdvv=%.3e\n",wdv,wduv,wdvv);
 qaws_surface_destroy(s);qaws_curve_destroy(prof);qaws_curve_destroy(path);
 return 0;
}
