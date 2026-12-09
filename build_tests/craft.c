/* craft.c : feed HUF_readDTableX1 a header that declares tableLog=12,
 * using only the public compact-header format, to check DTable capacity. */
#define FSE_STATIC_LINKING_ONLY
#define HUF_STATIC_LINKING_ONLY
#include <stdio.h>
#include <string.h>
#include "fse.h"
#include "huf.h"

static unsigned char hdr[300];

int main(void)
{
    /* special header: first byte = 128 + (oSize-1); then packed 4-bit weights.
     * weights: two of 11, two of 1, and 2^1..2^9 (w=2..10): total = 2048+2+1022 = 3072
     * => tableLog = highbit(3072)+1 = 12, rest = 1024 => lastWeight 11 => accepted. */
    unsigned w[64]; int n = 0, i; unsigned char* p;
    w[n++] = 11; w[n++] = 11;
    w[n++] = 1;  w[n++] = 1;
    for (i = 2; i <= 10; i++) w[n++] = (unsigned)i;
    hdr[0] = (unsigned char)(128 + (n - 1));
    p = hdr + 1;
    for (i = 0; i < n; i += 2) *p++ = (unsigned char)((w[i] << 4) | w[i+1]);
    {   HUF_CREATE_STATIC_DTABLEX1(dt, HUF_TABLELOG_MAX);
        size_t r = HUF_readDTableX1(dt, hdr, (size_t)(p - hdr));
        printf("X1 readDTable: n=%d headerBytes=%td r=%zu err=%d tableLog=%u\n",
               n, p - hdr, r, (int)HUF_isError(r),
               HUF_isError(r) ? 0 : (unsigned)((dt[0] >> 16) & 0xff));
    }
    {   HUF_CREATE_STATIC_DTABLEX2(dt, HUF_TABLELOG_MAX);
        size_t r = HUF_readDTableX2(dt, hdr, (size_t)(p - hdr));
        printf("X2 readDTable: n=%d headerBytes=%td r=%zu err=%d tableLog=%u\n",
               n, p - hdr, r, (int)HUF_isError(r),
               HUF_isError(r) ? 0 : (unsigned)((dt[0] >> 16) & 0xff));
    }
    return 0;
}
