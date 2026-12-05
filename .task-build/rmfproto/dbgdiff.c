/* Focused derivative diagnostic for the RMF swept path. */
#include "qaws.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
static qaws_curve* twisted(void){
  qaws_vec3 p[9]; qaws_bspline_desc d; unsigned i;
  for(i=0;i<9;i++){double a=.8*i; p[i].x=2*cos(a)+.3*sin(2.1*a); p[i].y=2*sin(a); p[i].z=.6*i+.4*cos(1.7*a);}
  memset(&d,0,sizeof d); d.dimension=QAWS_DIMENSION_3D; d.degree=3; d.control_points=p; d.control_point_count=9;
  qaws_curve* c=0; if(qaws_curve_create_bspline(&c,&d)){puts("path fail");return 0;} return c;
}
static qaws_curve* blob(void){
  qaws_vec2 pp[5]={{.4,0},{.4,.4},{-.4,.4},{-.4,-.4},{.3,-.3}}; qaws_bspline_desc d; qaws_curve* c=0;
  memset(&d,0,sizeof d); d.dimension=QAWS_DIMENSION_2D; d.degree=3; d.control_points=pp; d.control_point_count=5;
  qaws_curve_create_bspline(&c,&d); return c;
}
static qaws_vec3 pos(qaws_surface* s,double u,double v){qaws_surface_eval_result r;memset(&r,0,sizeof r);qaws_surface_evaluate(&r,s,(qaws_scalar)u,(qaws_scalar)v,QAWS_SURFACE_EVAL_POSITION);return r.position;}
static double rel(qaws_vec3 a,qaws_vec3 b){double d=fabs(a.x-b.x)+fabs(a.y-b.y)+fabs(a.z-b.z);double m=fabs(b.x)+fabs(b.y)+fabs(b.z)+1;return d/m;}
int main(void){
  qaws_curve* p=twisted(),*pr=blob(); qaws_surface* s=0; qaws_surface_swept_desc sd;
  qaws_vec3 tilt={.3,.4,.8660254}; double l=sqrt(.09+.16+.75); tilt.x/=l;tilt.y/=l;tilt.z/=l;
  memset(&sd,0,sizeof sd); sd.path=p; sd.profile=pr; sd.scale=1;
  qaws_surface_create_swept(&s,&sd);
  qaws_surface_swept_set_rmf(s,&tilt,1e-6);
  qaws_range rr=qaws_curve_get_parameter_range(p); qaws_range rp=qaws_curve_get_parameter_range(pr);
  printf("path range [%g,%g] span=%u  prof range [%g,%g]\n",rr.min_value,rr.max_value,qaws_curve_get_span_count(p),rp.min_value,rp.max_value);
  double us[]={.2,.35,.5,.65,.8}, vs[]={.15,.4,.65,.85};
  unsigned iu,iv;
  for(iu=0;iu<5;iu++)for(iv=0;iv<4;iv++){
    double u=us[iu],v=vs[iv],h=1e-3;
    qaws_surface_eval_result r; memset(&r,0,sizeof r);
    qaws_surface_evaluate(&r,s,u,v,QAWS_SURFACE_EVAL_POSITION|QAWS_SURFACE_EVAL_DU|QAWS_SURFACE_EVAL_DV|QAWS_SURFACE_EVAL_DUU|QAWS_SURFACE_EVAL_DUV|QAWS_SURFACE_EVAL_NORMAL);
    qaws_vec3 ap=pos(s,u+h,v),am=pos(s,u-h,v),a2=pos(s,u+h/2,v),b2=pos(s,u-h/2,v);
    qaws_vec3 du_r;
    du_r.x=(4*(a2.x-b2.x)/h-(ap.x-am.x)/(2*h))/3;
    du_r.y=(4*(a2.y-b2.y)/h-(ap.y-am.y)/(2*h))/3;
    du_r.z=(4*(a2.z-b2.z)/h-(ap.z-am.z)/(2*h))/3;
    /* plain central at h=1e-4 too */
    double h2=1e-4; qaws_vec3 c1=pos(s,u+h2,v),c0=pos(s,u-h2,v);
    qaws_vec3 du_c={ (c1.x-c0.x)/(2*h2),(c1.y-c0.y)/(2*h2),(c1.z-c0.z)/(2*h2)};
    printf("u=%.2f v=%.2f rel(analytic vs Rich1e-3)=%.3e rel(analytic vs central1e-4)=%.3e |du|=%.3f\n",u,v,rel(r.du,du_r),rel(r.du,du_c),sqrt(r.du.x*r.du.x+r.du.y*r.du.y+r.du.z*r.du.z));
  }
  return 0;
}
