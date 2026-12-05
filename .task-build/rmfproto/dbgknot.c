/* Localize the knot-crossing jump in the narrow RMF pipe. */
#include "qaws.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
static qaws_curve* narrow(void){
  qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
  double kv[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
  qaws_scalar k[13]; unsigned i; for(i=0;i<13;i++)k[i]=(qaws_scalar)kv[i];
  qaws_bspline_desc d; memset(&d,0,sizeof d); d.dimension=3; d.degree=3; d.control_points=cp; d.control_point_count=9; d.knots=k; d.knot_count=13;
  qaws_curve* c=0; qaws_curve_create_bspline(&c,&d); return c;
}
static void eval(qaws_surface* s,double u,double v,char const* tag){
  qaws_surface_eval_result r; memset(&r,0,sizeof r);
  qaws_status st=qaws_surface_evaluate(&r,s,(qaws_scalar)u,(qaws_scalar)v,QAWS_SURFACE_EVAL_DU|QAWS_SURFACE_EVAL_DV|QAWS_SURFACE_EVAL_NORMAL|QAWS_SURFACE_EVAL_POSITION);
  double dl=sqrt(r.du.x*r.du.x+r.du.y*r.du.y+r.du.z*r.du.z);
  double nl=sqrt(r.normal.x*r.normal.x+r.normal.y*r.normal.y+r.normal.z*r.normal.z);
  printf("  %s u=%.17g st=%d |du|=%.4g du=(%.4g,%.4g,%.4g) n=(%.6f,%.6f,%.6f)|n|=%.6f pos=(%.3f,%.3f,%.3f)\n",
    tag,u,st,dl,r.du.x,r.du.y,r.du.z,r.normal.x,r.normal.y,r.normal.z,nl,r.position.x,r.position.y,r.position.z);
}
int main(void){
  qaws_curve* c=narrow(); qaws_surface* s=0; qaws_surface_pipe_desc pd;
  qaws_vec3 tilt={.3,.4,.8660254}; double l=sqrt(.09+.16+.75); tilt.x/=l;tilt.y/=l;tilt.z/=l;
  memset(&pd,0,sizeof pd); pd.path=c; pd.radius_x=1; pd.radius_y=.6;
  qaws_surface_create_pipe(&s,&pd);
  qaws_surface_pipe_set_rmf(s,&tilt,1e-7);
  double b[7]={0,.49998,.49999,.5,.50001,.50002,1};
  unsigned k;
  for(k=1;k<6;k++){
    double u=b[k], h=1e-9;
    printf("boundary k=%u u=%.17g\n",k,u);
    eval(s,u-h,.3,"minus");
    eval(s,u,.3,"at   ");
    eval(s,u+h,.3,"plus ");
    /* also larger steps */
    eval(s,u-1e-7,.3,"m1e-7");
    eval(s,u+1e-7,.3,"p1e-7");
  }
  return 0;
}
