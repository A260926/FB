/* Deeper convergence + curve eval diagnostics for the narrow cluster. */
#include "qaws.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
static qaws_curve* make_narrow(double scale){
  qaws_vec3 cp[9]={{-2,0,0},{-1,0,0},{-.3,.2,.1},{0,1,0},{1,1,1},{1,-1,1},{0,-1,0},{.3,-.2,-.1},{2,0,0}};
  double kv[13]={0,0,0,0,.49998,.49999,.5,.50001,.50002,1,1,1,1};
  qaws_scalar k[13]; for(int i=0;i<13;i++)k[i]=(qaws_scalar)(kv[i]*scale);
  qaws_bspline_desc bd; memset(&bd,0,sizeof bd);
  bd.dimension=QAWS_DIMENSION_3D;bd.degree=3;bd.control_points=cp;bd.control_point_count=9;
  bd.knots=k;bd.knot_count=13;
  qaws_curve* c=NULL; if(qaws_curve_create_bspline(&c,&bd))exit(1); return c;
}
static qaws_vec3 legacy_start(qaws_vec3 T){
  double tx=T.x,ty=T.y,tz=T.z; double l=sqrt(tx*tx+ty*ty+tz*tz); tx/=l;ty/=l;tz/=l;
  double ux=fabs(tx)<0.9?1:0, uy=fabs(tx)<0.9?0:1;
  double bx=ty*0-tz*uy, by=tz*ux-tx*0, bz=tx*uy-ty*ux; double bl=sqrt(bx*bx+by*by+bz*bz);
  double nx=by*(-1)-bz*ty, ny=bz*tx-bx*(-1), nz=bx*ty-by*tx; double nl=sqrt(nx*nx+ny*ny+nz*nz);
  qaws_vec3 r={(qaws_scalar)(nx/nl),(qaws_scalar)(ny/nl),(qaws_scalar)(nz/nl)}; return r;
}
static double angv(qaws_vec3 a,qaws_vec3 b){
  double d=(double)a.x*b.x+(double)a.y*b.y+(double)a.z*b.z;
  double la=sqrt((double)a.x*a.x+(double)a.y*a.y+(double)a.z*a.z);
  double lb=sqrt((double)b.x*b.x+(double)b.y*b.y+(double)b.z*b.z);
  double cc=d/la/lb; if(cc>1)cc=1;if(cc<-1)cc=-1; return acos(cc);
}
static qaws_scalar* mkparams(double const* b,unsigned nb,unsigned ref,unsigned* outcount){
  unsigned count=(nb-1)*ref+1; qaws_scalar* ts=malloc(count*sizeof*ts); ts[0]=(qaws_scalar)b[0];
  unsigned idx=1;
  for(unsigned s=0;s+1<nb;s++)for(unsigned j=1;j<=ref;j++)
    ts[idx++]=(qaws_scalar)(b[s]+(b[s+1]-b[s])*(double)j/ref);
  *outcount=count; return ts;
}
static qaws_scalar* mkframes(qaws_curve* c,qaws_scalar* ts,unsigned n,qaws_vec3 init){
  qaws_scalar* fr=malloc((size_t)n*9*sizeof*fr);
  if(qaws_curve_compute_rotation_minimizing_frames_3d(fr,c,ts,&init,n)){fprintf(stderr,"rmf fail\n");exit(1);}
  return fr;
}
int main(void){
  double b[7]={0,.49998,.49999,.5,.50001,.50002,1};
  qaws_curve* c=make_narrow(1.0);
  qaws_eval_result_3d e0; memset(&e0,0,sizeof e0);
  qaws_curve_evaluate_3d(&e0,c,0,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1);
  qaws_vec3 init=legacy_start(e0.d1);
  /* curve eval sanity at the worst point and neighbours */
  double tstar=0.49999547851562498;
  for(int k=-3;k<=3;k++){
    double t=tstar+k*1e-10;
    qaws_eval_result_3d e; memset(&e,0,sizeof e);
    qaws_status st=qaws_curve_evaluate_3d(&e,c,(qaws_scalar)t,QAWS_EVAL_FLAG_POSITION|QAWS_EVAL_FLAG_D1|QAWS_EVAL_FLAG_D2);
    double sp=sqrt((double)e.d1.x*e.d1.x+(double)e.d1.y*e.d1.y+(double)e.d1.z*e.d1.z);
    printf("t=%.17g st=%d |C'|=%.6g C'=(%.6g,%.6g,%.6g)\n",t,st,sp,(double)e.d1.x,(double)e.d1.y,(double)e.d1.z);
  }
  unsigned n16,n64;
  qaws_scalar* t16=mkparams(b,7,16384,&n16); qaws_scalar* f16=mkframes(c,t16,n16,init);
  qaws_scalar* t64=mkparams(b,7,65536,&n64); qaws_scalar* f64=mkframes(c,t64,n64,init);
  double w=0; unsigned where=0;
  for(unsigned s=0;s<6;s++)for(unsigned j=0;j<=16384;j++){
    unsigned i16=s*16384+j, i64=s*65536+4*j;
    qaws_vec3 N16={f16[9*i16+3],f16[9*i16+4],f16[9*i16+5]};
    qaws_vec3 N64={f64[9*i64+3],f64[9*i64+4],f64[9*i64+5]};
    double a=angv(N16,N64); if(a>w){w=a;where=i16;}
  }
  printf("ref16k vs ref64k maxAngle=%.3e at i16=%u t=%.17g\n",w,where,(double)t16[where]);
  /* error growth along span 2 for f16 vs f64 at every 256th point */
  for(unsigned j=0;j<=16384;j+=1024){
    unsigned i16=2*16384+j,i64=2*65536+4*j;
    qaws_vec3 N16={f16[9*i16+3],f16[9*i16+4],f16[9*i16+5]};
    qaws_vec3 N64={f64[9*i64+3],f64[9*i64+4],f64[9*i64+5]};
    printf("  span2 j=%5u t=%.10g diff=%.3e\n",j,(double)t16[i16],angv(N16,N64));
  }
  return 0;
}
