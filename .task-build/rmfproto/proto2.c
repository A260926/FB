/* Diagnose the RMF prototype plateau: compare references at several densities. */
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
  double ux=fabs(tx)<0.9?1:0, uy=fabs(tx)<0.9?0:1, uz=0;
  double bx=ty*uz-tz*uy, by=tz*ux-tx*uz, bz=tx*uy-ty*ux; double bl=sqrt(bx*bx+by*by+bz*bz);
  bx/=bl;by/=bl;bz/=bl;
  double nx=by*tz-bz*ty, ny=bz*tx-bx*tz, nz=bx*ty-by*tx; double nl=sqrt(nx*nx+ny*ny+nz*nz);
  qaws_vec3 r={(qaws_scalar)(nx/nl),(qaws_scalar)(ny/nl),(qaws_scalar)(nz/nl)}; return r;
}
static double ang(qaws_vec3 a,qaws_vec3 b){
  double d=(double)a.x*b.x+(double)a.y*b.y+(double)a.z*b.z;
  double la=sqrt((double)a.x*a.x+(double)a.y*a.y+(double)a.z*a.z);
  double lb=sqrt((double)b.x*b.x+(double)b.y*b.y+(double)b.z*b.z);
  double c=d/la/lb; if(c>1)c=1;if(c<-1)c=-1; return acos(c);
}
static qaws_scalar* mkparams(double const* b,unsigned nb,unsigned ref,unsigned* outcount){
  unsigned count=(nb-1)*ref+1; qaws_scalar* ts=malloc(count*sizeof*ts);
  ts[0]=(qaws_scalar)b[0]; unsigned idx=1;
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
  unsigned n1024,n4096,n16k;
  qaws_scalar* t1=mkparams(b,7,1024,&n1024);
  qaws_scalar* t4=mkparams(b,7,4096,&n4096);
  qaws_scalar* t16=mkparams(b,7,16384,&n16k);
  qaws_scalar* f1=mkframes(c,t1,n1024,init);
  qaws_scalar* f4=mkframes(c,t4,n4096,init);
  qaws_scalar* f16=mkframes(c,t16,n16k,init);
  /* compare f4 vs f16 at f4 params: f16 has 4x per span; index mapping for f4 param i:
     f4 grid per span j/4096; f16 j'/16384 -> j'=4j; global index: span s base = s*16384 + j' ; f4 global i = s*4096+j */
  double w4_16=0; unsigned where=0;
  for(unsigned s=0;s<6;s++)for(unsigned j=0;j<=4096;j++){
    unsigned i4=s*4096+j; unsigned i16=s*16384+4*j;
    qaws_vec3 N4={f4[9*i4+3],f4[9*i4+4],f4[9*i4+5]};
    qaws_vec3 N16={f16[9*i16+3],f16[9*i16+4],f16[9*i16+5]};
    double a=ang(N4,N16); if(a>w4_16){w4_16=a;where=i4;}
  }
  printf("ref4096 vs ref16384 maxAngle=%.3e at f4-index %u t=%.17g\n",w4_16,where,(double)t4[where]);
  /* compare f1 vs f4 at f1 params (f1 stride 4 in f4) */
  double w1_4=0;
  for(unsigned s=0;s<6;s++)for(unsigned j=0;j<=1024;j++){
    unsigned i1=s*1024+j; unsigned i4=s*4096+4*j;
    qaws_vec3 N1={f1[9*i1+3],f1[9*i1+4],f1[9*i1+5]};
    qaws_vec3 N4={f4[9*i4+3],f4[9*i4+4],f4[9*i4+5]};
    double a=ang(N1,N4); if(a>w1_4)w1_4=a;
  }
  printf("ref1024 vs ref4096 maxAngle=%.3e\n",w1_4);
  /* per-span max of ref4096-vs-ref16384 */
  for(unsigned s=0;s<6;s++){double w=0;for(unsigned j=0;j<=4096;j++){
    unsigned i4=s*4096+j,i16=s*16384+4*j;
    qaws_vec3 N4={f4[9*i4+3],f4[9*i4+4],f4[9*i4+5]};
    qaws_vec3 N16={f16[9*i16+3],f16[9*i16+4],f16[9*i16+5]};
    double a=ang(N4,N16); if(a>w)w=a;}
    printf("  span %u [%.5g,%.5g] refConv=%.3e\n",s,b[s],b[s+1],w);
  }
  return 0;
}
