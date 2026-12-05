/* Check the actual transported frame (pipe v=0 offset = N) across cluster knots. */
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
static void frame_at(qaws_surface* s,qaws_curve* c,double u,char const* tag){
  qaws_surface_eval_result sr; qaws_eval_result_3d cr;
  memset(&sr,0,sizeof sr); memset(&cr,0,sizeof cr);
  qaws_surface_evaluate(&sr,s,(qaws_scalar)u,0.0,QAWS_SURFACE_EVAL_POSITION);
  qaws_curve_evaluate_3d(&cr,c,(qaws_scalar)u,QAWS_EVAL_FLAG_POSITION);
  double ox=sr.position.x-cr.position.x, oy=sr.position.y-cr.position.y, oz=sr.position.z-cr.position.z;
  double l=sqrt(ox*ox+oy*oy+oz*oz);
  printf("  %-7s u=%.17g N=(%+.6f,%+.6f,%+.6f) |off|=%.6f\n",tag,u,ox/l,oy/l,oz/l,l);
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
    double u=b[k];
    printf("boundary k=%u u=%.17g\n",k,u);
    frame_at(s,c,u-1e-9,"m1e-9");
    frame_at(s,c,u,"at   ");
    frame_at(s,c,u+1e-9,"p1e-9");
    frame_at(s,c,u-1e-8,"m1e-8");
    frame_at(s,c,u+1e-8,"p1e-8");
  }
  return 0;
}
