#include "qaws.h"
#include <stdio.h>
#include <string.h>
int main(void){
  qaws_vec3 cp[4]={{1,2,3},{1,2,3},{1,2,3},{1,2,3}};
  qaws_bezier_desc d={QAWS_DIMENSION_3D,3,cp,4};
  qaws_curve* c=0; qaws_curve_create_bezier(&c,&d);
  qaws_vec2 p[2]={{1,0},{1,.25}}; qaws_bezier_desc pd={QAWS_DIMENSION_2D,1,p,2};
  qaws_curve* pr=0; qaws_curve_create_bezier(&pr,&pd);
  qaws_surface* s=0; qaws_surface_swept_desc sd; memset(&sd,0,sizeof sd); sd.path=c; sd.profile=pr;
  qaws_status st=qaws_surface_create_swept(&s,&sd);
  printf("create degenerate swept st=%d\n",st);
  qaws_vec3 n={0.3,0.4,0.866};
  st=qaws_surface_swept_set_rmf(s,&n,1e-6);
  printf("set_rmf zero-speed st=%d (DEGENERATE_CURVE=%d INVALID_ARGUMENT=%d)\n",st,QAWS_STATUS_DEGENERATE_CURVE,QAWS_STATUS_INVALID_ARGUMENT);
  st=qaws_surface_swept_set_rmf(s,NULL,0.0);
  printf("disable after failed enable st=%d\n",st);
  /* a good surface still has its active field untouched after a zero-speed... not applicable (path fixed);
     but invalid normal on the GOOD allocator surface is covered by the task test */
  qaws_surface_destroy(s); qaws_curve_destroy(c); qaws_curve_destroy(pr);
  return 0;
}
