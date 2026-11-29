#include "dca_waveout.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    assert(argc == 2);
    struct dcadec_waveout *writer = dcadec_waveout_open(argv[1], 0);
    int left[] = {100, 200, 300}, right[] = {-100, -200, -300};
    int *pcm[] = {left, right};
    assert(writer && dcadec_waveout_write(writer, pcm, 3, 3, 48000, 16) == 0);
    dcadec_waveout_close(writer);

    unsigned char data[80];
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(data, 1, sizeof data, file) == sizeof data);
    fclose(file);
    assert(memcmp(data, "RIFF", 4) == 0 && memcmp(data + 60, "data", 4) == 0);
    assert(data[64] == 12 && data[68] == 100 && data[70] == 156);
    puts("waveout frames=3 channels=2 pcm_bytes=12 signed_lr=yes");
}
