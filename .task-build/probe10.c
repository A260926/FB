#include "qaws.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
int main(void){
 qaws_vec3 cp[4]={{0,-.125,0},{1./3,.125,0},{2./3,-.125,0},{1,.125,0}};
 qaws_bezier_desc d;memset(&d,0,sizeof d);
 d.dimension=QAWS_DIMENSION_3D;d.degree=3;d.control_points=cp;d.control_point_count=4;
 qaws_curve*path=NULL;qaws_curve_create_bezier(&path,&d);
 double us[7]={.49,.499,.4999,.5,.5001,.501,.51};
 for(int i=0;i<7;i++){
  qaws_eval_result_3d c;memset(&c,0,sizeof c);
  qaws_curve_evaluate_3d(&c,path,us[i],QAWS_EVAL_FLAG_D1|QAWS_EVAL_FLAG_D2);
  double sp=sqrt(c.d1.x*c.d1.x+c.d1.y*c.d1.y+c.d1.z*c.d1.z);
  qaws_vec3 T={c.d1.x/sp,c.d1.y/sp,c.d1.z/sp};
  double a=c.d2.x*T.x+c.d2.y*T.y+c.d2.z*T.z;
  qaws_vec3 dt={(c.d2.x-a*T.x)/sp,(c.d2.y-a*T.y)/sp,(c.d2.z-a*T.z)/sp};
  printf("u=%.4f sp=%.6f d2=(%.4f %.4f %.4f) dt=(%.5f %.5f %.5f)\n",
    us[i],sp,(double)c.d2.x,(double)c.d2.y,(double)c.d2.z,(double)dt.x,(double)dt.y,(double)dt.z);
 }
 qaws_curve_destroy(path);
 return 0;
}
