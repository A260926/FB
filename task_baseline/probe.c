#include "opl3.h"
#include <assert.h>
#include <stdlib.h>

int main(void) {
    opl3_chip chip;
    OPL3_Reset(&chip, 44100);
    OPL3_WriteReg(&chip, 0x20, 0x21);
    OPL3_WriteReg(&chip, 0x23, 0x21);
    OPL3_WriteReg(&chip, 0x40, 0x0c);
    OPL3_WriteReg(&chip, 0x43, 0x00);
    OPL3_WriteReg(&chip, 0x60, 0xf0);
    OPL3_WriteReg(&chip, 0x63, 0xf0);
    OPL3_WriteReg(&chip, 0x80, 0x0f);
    OPL3_WriteReg(&chip, 0x83, 0x0f);
    OPL3_WriteReg(&chip, 0xa0, 0x98);
    OPL3_WriteRegBuffered(&chip, 0xb0, 0x31);
    int max_sample = 0;
    for (int i = 0; i < 1024; ++i) {
        int16_t sample[4];
        OPL3_Generate4ChResampled(&chip, sample);
        if (abs(sample[0]) > max_sample) max_sample = abs(sample[0]);
    }
    assert(max_sample > 100);
}
