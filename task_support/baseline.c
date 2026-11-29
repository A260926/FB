#include <assert.h>
#include <math.h>
#include <stdio.h>
#define JC_VORONOI_IMPLEMENTATION
#include "jc_voronoi.h"
int main(void) {
    const jcv_point sites[] = {{1,2},{3,2}};
    const jcv_rect bounds = {{0,0},{4,4}};
    jcv_diagram d = {0};
    jcv_diagram_generate(2,sites,&bounds,NULL,&d);
    int interior=0;
    jcv_edge_iter iter;
    jcv_edge record;
    const jcv_edge *e = &record;
    jcv_diagram_get_edges(&d, &iter);
    while (jcv_edge_next(&iter, &record)) {
        if(e->sites[0] && e->sites[1]) {
            assert(fabs(e->pos[0].x-2) < 1e-6 && fabs(e->pos[1].x-2) < 1e-6);
            ++interior;
        }
    }
    assert(interior==1);
    printf("sites=%d interior_edges=%d plane_x=2\n",d.numsites,interior);
    jcv_diagram_free(&d);
}
