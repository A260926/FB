#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define BCDEC_BC4BC5_PRECISE
#define BCDEC_IMPLEMENTATION
#include "../bcdec.h"
int main(void) {
    _Alignas(8) uint8_t block[16] = {0};
    block[0] = 127;
    block[1] = 130;
    block[8] = 0;
    block[9] = 80;
    float rgb[4][8];
    bcdec_bc5_float(block, rgb, 8, 1);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            assert(rgb[y][2*x] == 1 && rgb[y][2*x+1] == 0);
    printf("bc5 block=4x4 signed_endpoints=%.1f,%.1f\n", rgb[0][0], rgb[0][1]);
}
