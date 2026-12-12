#include "tigr.h"
#include <stdio.h>
int main(void) {
    Tigr *surface = tigrBitmap(32, 24);
    TPixel ink = tigrRGBA(160, 200, 120, 128);
    tigrClear(surface, tigrRGBA(40, 40, 40, 255));
    tigrCircle(surface, 12, 9, 0, ink);
    tigrPlot(surface, 13, 9, ink);
    printf("dot red=%u single mark red=%u\n", tigrGet(surface, 12, 9).r, tigrGet(surface, 13, 9).r);
    tigrFree(surface);
}
