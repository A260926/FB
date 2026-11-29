#include <string.h>
#include <assert.h>
#include "core.inc"
int main(void) {
    device_t d;
    device_init(&d,40,32,NULL);
    device_clear(&d,0);
    matrix_set_identity(&d.transform.transform);
    d.render_state=RENDER_STATE_COLOR;
    const vertex_t a={{-0.7f,-0.5f,0.4f,1},{0,0},{1,0,0},0};
    const vertex_t b={{0.7f,-0.5f,0.4f,1},{0,0},{0,1,0},0};
    const vertex_t c={{0,0.6f,0.4f,1},{0,0},{0,0,1},0};
    const IUINT32 old=d.framebuffer[16][20];
    device_draw_primitive(&d,&a,&b,&c);
    assert(d.framebuffer[16][20]!=old && d.zbuffer[16][20]>0);
    device_destroy(&d);
    puts("BASELINE triangle-fill=1 depth-write=1");
}
