#include "adlmidi.h"
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    struct ADL_MIDIPlayer *dev = adl_init(44100);
    if (!dev || adl_getBanksCount() < 1 || adl_setBank(dev, 0) != 0) return 1;
    short out[4096];
    if (!adl_rt_noteOn(dev, 0, 60, 106)) return 2;
    int n = adl_generate(dev, 4096, out);
    if (n != 4096) return 3;
    long energy = 0;
    for (int i = 0; i < n; ++i) energy += abs(out[i]);
    adl_rt_noteOff(dev, 0, 60);
    adl_close(dev);
    if (energy < 10000) return 4;
    puts("adlmidi baseline rendered=4096 opl3=dosbox");
}
