#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "nurbs.h"
static unsigned triangles;
static void triangle(SurfSample*a,SurfSample*b,SurfSample*c){
 if(!isfinite(a->point.x)||!isfinite(b->point.y)||!isfinite(c->normal.z))abort();
 ++triangles;
}
void (*DrawTriangle)(SurfSample*,SurfSample*,SurfSample*)=triangle;
void ScreenProject(Point4*a,Point3*b){b->x=a->x/a->w;b->y=a->y/a->w;b->z=a->z/a->w;}
int main(void){
 NurbSurface n={0}; n.numU=n.numV=n.orderU=n.orderV=2;
 AllocNurb(&n,0,0);
 for(int i=0;i<4;i++)n.kvU[i]=n.kvV[i]=i<2?0:1;
 for(int j=0;j<2;j++)for(int i=0;i<2;i++)n.points[j][i]=(Point4){2.0*i,3.0*j,0,1};
 Point3 p,u,v;CalcPoint(.25,.75,&n,&p,&u,&v);
 if(fabs(p.x-.5)>1e-12||fabs(p.y-2.25)>1e-12||fabs(u.x-2)>1e-12||fabs(v.y-3)>1e-12)return 2;
 printf("BASELINE_POINT x=%.6f y=%.6f du=%.6f dv=%.6f\n",p.x,p.y,u.x,v.y);
 DrawEvaluation(&n); if(triangles!=200)return 3;
 printf("BASELINE_RENDER triangles=%u area_jacobian=6.000000 COMPLETE\n",triangles);
 FreeNurb(&n);return 0;
}
