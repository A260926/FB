#include "../sonic.h"
#include <stdio.h>
int main(void) {
    short input[4096], output[4096];
    for (int i = 0; i < 4096; ++i) input[i] = (short)(((i % 80) - 40) * 500);
    sonicStream stream = sonicCreateStream(8000, 1);
    if (!stream) return 1;
    sonicSetSpeed(stream, 2.0f);
    if (!sonicWriteShortToStream(stream, input, 2013) ||
        !sonicWriteShortToStream(stream, input + 2013, 2083)) return 2;
    int first = sonicReadShortFromStream(stream, output, 29);
    if (first != 29 || !sonicFlushStream(stream)) return 3;
    int n = first + sonicReadShortFromStream(stream, output + first, 4096 - first);
    int nonzero = 0;
    for (int i = 0; i < n; ++i) if (output[i]) ++nonzero;
    sonicDestroyStream(stream);
    if (n < 1850 || n > 2250 || nonzero == 0) return 4;
    puts("sonic baseline input=4096 flushed=1");
}
