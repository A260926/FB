/*
Minimal usage example for the energy-linked vocoder mode.

The vocoder instance is a plain C object, so the same calls work in the
offline build and inside the plugin host.  This example is fully offline:
all samples are generated here, no audio devices or external libraries.

    cc (see task_support/run_tests.sh for the exact source list)
*/

#include <math.h>
#include <stdio.h>

#include "audiodsp/modules/filter/vocoder.h"

#define RATE 48000
#define FRAMES RATE
#define TAU 6.283185307179586

int main(void){
    t_vdr_vocoder f_vocoder;
    double f_energy = 0.0;

    g_vdr_init(&f_vocoder, RATE);

    /*Turn on stereo energy-linked analysis.  Without this call (or with
     * v_vdr_set_energy_mode(&f_vocoder, 0)) v_vdr_run behaves exactly as
     * the original mono-summed vocoder.*/
    v_vdr_set_energy_mode(&f_vocoder, 1);

    /*Shift the analyzed formants up by three semitones.  The carrier
     * filters are not retuned, so the synthesizer keeps its own pitch;
     * only the band-to-band envelope mapping moves.*/
    v_vdr_set_formant_shift(&f_vocoder, 3.0f);

    for(int f_n = 0; f_n < FRAMES; ++f_n){
        double t = (double)f_n / (double)RATE;
        /*Wide modulator: the same band content with the right side
         * inverted, as happens on real stereo samples.*/
        SGFLT f_mod = (SGFLT)(0.5 * sin(TAU * 880.0 * t));
        /*Two different carrier tones, one per channel.*/
        SGFLT f_carrier_l = (SGFLT)(0.5 * sin(TAU * 880.0 * t));
        SGFLT f_carrier_r = (SGFLT)(0.4 * sin(TAU * 1010.0 * t));

        v_vdr_run(
            &f_vocoder,
            f_mod,
            -f_mod,            /* anti-phase right modulator */
            f_carrier_l,
            f_carrier_r
        );

        if(f_n >= FRAMES / 2){
            f_energy += (double)f_vocoder.output0 *
                (double)f_vocoder.output0;
        }
    }

    printf(
        "energy vocoder example: shift=%.1f st anti-phase wet rms=%.6f\n",
        (double)f_vocoder.formant_shift,
        sqrt(f_energy / (FRAMES / 2))
    );
    return 0;
}
