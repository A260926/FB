#include "nurbs.h"
static void sink(SurfSample*a,SurfSample*b,SurfSample*c){(void)a;(void)b;(void)c;}
void (*DrawTriangle)(SurfSample*,SurfSample*,SurfSample*)=sink;
void ScreenProject(Point4*a,Point3*b){b->x=a->x/a->w;b->y=a->y/a->w;b->z=a->z/a->w;}
