#include <stdio.h>
#include <string.h>
#include "../src/mc.h"
int main(void) {
    unsigned char planes[4][16];
    const unsigned char *source[4] = {planes[0], planes[1], planes[2], planes[3]};
    const unsigned char values[4] = {10, 50, 90, 130};
    unsigned char out[28];
    memset(out, 0xff, sizeof(out));
    for (int p = 0; p < 4; ++p) memset(planes[p], values[p], sizeof(planes[p]));
    od_mc_blend_full8_c(out, 7, source, 2, 2);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            int expected = (10*(4-x)*(4-y) + 50*x*(4-y) + 90*x*y + 130*(4-x)*y + 8)/16;
            if (out[y*7+x] != expected) return 1;
        }
        for (int x = 4; x < 7; ++x) if (out[y*7+x] != 0xff) return 2;
    }
    puts("daala baseline mc-blend=4x4 stride=7");
}
