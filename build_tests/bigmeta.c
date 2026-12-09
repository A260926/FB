/* bigmeta.c : build with -DFSE_MAX_MEMORY_USAGE=17 and a matching
 * FSE_MAX_TABLELOG-sized DTable, then decode a well-formed block whose table
 * has a single symbol filling the whole table (largest possible symbolNext).
 * Exercises U32 vs U16 overflow in FSE_buildDTable. */
#define FSE_STATIC_LINKING_ONLY
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fse.h"

static unsigned char src[4096], c[4096], out[4096];

int main(void)
{
    size_t n = sizeof(src), i, cs, r;
    /* one dominant symbol (~ 90%) + a few others so the table is not RLE */
    for (i = 0; i < n; i++) src[i] = (unsigned char)((i % 17) ? 'a' : ('b' + (i % 5)));
    cs = FSE_compress(c, sizeof(c), src, n);
    printf("FSE_MAX_TABLELOG=%d cSize=%zu\n", FSE_MAX_TABLELOG, cs);
    if (FSE_isError(cs) || cs <= 1 || cs >= n) { printf("no block\n"); return 0; }
    {   FSE_DTable dt[FSE_DTABLE_SIZE_U32(FSE_MAX_TABLELOG)];
        r = FSE_decompress(out, n, c, cs);
        printf("decode r=%zu err=%d match=%d\n", r, (int)FSE_isError(r),
               (r == n) ? !memcmp(out, src, n) : -1);
        (void)dt;
    }
    return 0;
}
