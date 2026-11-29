#include "sndfile.h"
#include <assert.h>
#include <stdio.h>

int main(int argc, char **argv) {
    assert(argc == 2);
    SF_INFO w = {0};
    w.samplerate = 48000;
    w.channels = 1;
    w.format = SF_FORMAT_SDS | SF_FORMAT_PCM_16;
    short in[81], out[11];
    for (int i = 0; i < 81; ++i) in[i] = (short)((i - 40) * 500);
    SNDFILE *file = sf_open(argv[1], SFM_WRITE, &w);
    assert(file && sf_writef_short(file, in, 81) == 81);
    assert(sf_close(file) == 0);
    SF_INFO r = {0};
    file = sf_open(argv[1], SFM_READ, &r);
    assert(file && r.frames == 81 && (r.format & SF_FORMAT_TYPEMASK) == SF_FORMAT_SDS);
    assert(sf_readf_short(file, out, 11) == 11);
    for (int i = 0; i < 11; ++i) assert(out[i] == in[i]);
    assert(sf_close(file) == 0);
}
