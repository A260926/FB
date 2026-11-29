#include <math.h>
#include <stdio.h>

#include "audiodsp/modules/filter/vocoder.h"

enum { rate = 48000, measured = rate / 2 };

int main(void) {
    t_vdr_vocoder normal = {0}, anti = {0};
    double normal_energy = 0, anti_energy = 0;
    const double tau = 6.283185307179586;

    g_vdr_init(&normal, rate);
    g_vdr_init(&anti, rate);
    for (int n = 0; n < rate; ++n) {
        double t = (double)n / rate;
        SGFLT mod = (SGFLT)(0.6 * sin(tau * 880 * t));
        SGFLT left = (SGFLT)(0.5 * sin(tau * 880 * t));
        SGFLT right = (SGFLT)(0.4 * sin(tau * 1010 * t));
        v_vdr_run(&normal, mod, mod, left, right);
        v_vdr_run(&anti, mod, -mod, left, right);
        if (!isfinite(normal.output0) || !isfinite(normal.output1) ||
            !isfinite(anti.output0) || !isfinite(anti.output1)) return 1;
        if (n >= rate - measured) {
            normal_energy += normal.output0 * (double)normal.output0;
            anti_energy += anti.output0 * (double)anti.output0;
        }
    }

    if (!(normal_energy > 0.01)) return 1;
    printf("vocoder baseline frames=%d normal_rms=%.6f antiphase_rms=%.6f\n",
           measured, sqrt(normal_energy / measured), sqrt(anti_energy / measured));
    return 0;
}
