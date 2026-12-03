/*
Offline regression tests for the energy-linked vocoder mode.

Everything here is generated in-process, no audio devices or external
libraries.  Build with the same sources and flags as task_support/run.sh,
see task_support/run_tests.sh.
*/

#include <math.h>
#include <stdio.h>

#include "audiodsp/modules/filter/vocoder.h"

#define RATE 48000
#define FRAMES RATE
#define MEASURED (RATE / 2)
#define BANDS VOCODER_BAND_COUNT
#define TAU 6.283185307179586

static int g_failures;

static void check(int a_cond, const char * a_msg){
    if(a_cond){
        printf("  PASS %s\n", a_msg);
    }
    else{
        printf("  FAIL %s\n", a_msg);
        ++g_failures;
    }
}

static double hz_to_midi(double a_hz){
    return 12.0 * log2(a_hz / 440.0) + 57.0;
}

static double midi_to_hz(double a_midi){
    return 440.0 * pow(2.0, (a_midi - 57.0) / 12.0);
}

/*Center frequency of inner analysis/synthesis band a_index, matching the
 * grid built in g_vdr_init.*/
static double band_center_hz(int a_index){
    double f_first = hz_to_midi(240.0);
    double f_spacing =
        (hz_to_midi(7200.0) - f_first) / (double)VOCODER_BAND_COUNT;
    return midi_to_hz(f_first + (double)a_index * f_spacing);
}

/*Coherent sine amplitude estimate (single-bin DFT) over a buffer.*/
static double tone_amp(
    const SGFLT * a_buf,
    int a_count,
    double a_freq,
    double a_phase_offset
){
    double f_sin = 0.0, f_cos = 0.0;
    int f_i;
    for(f_i = 0; f_i < a_count; ++f_i){
        double w = TAU * a_freq * (double)f_i / (double)RATE +
            a_phase_offset;
        f_sin += (double)a_buf[f_i] * sin(w);
        f_cos += (double)a_buf[f_i] * cos(w);
    }
    return 2.0 / (double)a_count * sqrt(f_sin * f_sin + f_cos * f_cos);
}

static double buf_rms(const SGFLT * a_buf, int a_count){
    double e = 0.0;
    int f_i;
    for(f_i = 0; f_i < a_count; ++f_i){
        e += (double)a_buf[f_i] * (double)a_buf[f_i];
    }
    return sqrt(e / (double)a_count);
}

/*Run one second of generated audio through a fresh energy-mode vocoder.
 * The modulator is a single tone placed on a band center; the two carrier
 * channels use different frequencies so the stereo image cannot collapse
 * by accident.*/
static void run_case(
    t_vdr_vocoder * a_self,
    double a_mod_hz,
    int a_antiphase,
    double a_carrier_l_hz,
    double a_carrier_r_hz,
    SGFLT * a_out0,
    SGFLT * a_out1
){
    int f_n;
    g_vdr_init(a_self, RATE);
    v_vdr_set_energy_mode(a_self, 1);
    for(f_n = 0; f_n < FRAMES; ++f_n){
        double t = (double)f_n / (double)RATE;
        SGFLT mod = (SGFLT)(0.5 * sin(TAU * a_mod_hz * t));
        SGFLT car_l = (SGFLT)(0.5 * sin(TAU * a_carrier_l_hz * t));
        SGFLT car_r = (SGFLT)(0.4 * sin(TAU * a_carrier_r_hz * t));
        v_vdr_run(
            a_self,
            mod,
            a_antiphase ? -mod : mod,
            car_l,
            car_r
        );
        if(a_out0){
            a_out0[f_n] = a_self->output0;
        }
        if(a_out1){
            a_out1[f_n] = a_self->output1;
        }
    }
}

/*Zero shift: the same modulator on both sides, or one side inverted, must
 * give identical per-band detection and identical stereo PCM.  The left
 * and right carriers deliberately contain different frequencies.*/
static void test_phase_invariance(void){
    t_vdr_vocoder f_inphase, f_anti, f_legacy;
    static SGFLT ip0[FRAMES], ip1[FRAMES], an0[FRAMES], an1[FRAMES];
    double f_mod = band_center_hz(32);
    int f_i;
    int f_envelopes_match = 1;

    printf("test_phase_invariance (mod %.2f Hz, carriers 880/1010 Hz)\n",
        f_mod);

    run_case(&f_inphase, f_mod, 0, 880.0, 1010.0, ip0, ip1);
    run_case(&f_anti, f_mod, 1, 880.0, 1010.0, an0, an1);

    for(f_i = 0; f_i < BANDS; ++f_i){
        double a = f_inphase.bands[f_i].env_follower.envelope;
        double b = f_anti.bands[f_i].env_follower.envelope;
        double scale = fmax(1.0, fmax(fabs(a), fabs(b)));
        if(fabs(a - b) > 1e-5 * scale){
            f_envelopes_match = 0;
            printf("    band %d differs: %.8f vs %.8f\n", f_i, a, b);
        }
    }
    check(f_envelopes_match,
        "in-phase and anti-phase modulation detect identically per band");

    double rms_ip0 = buf_rms(ip0 + (FRAMES - MEASURED), MEASURED);
    double rms_ip1 = buf_rms(ip1 + (FRAMES - MEASURED), MEASURED);
    double rms_an0 = buf_rms(an0 + (FRAMES - MEASURED), MEASURED);
    double rms_an1 = buf_rms(an1 + (FRAMES - MEASURED), MEASURED);

    check(rms_an0 > 0.01,
        "anti-phase modulation keeps a strong wet signal (legacy gave 0)");
    check(fabs(rms_ip0 - rms_an0) < 1e-4 * rms_ip0,
        "left PCM identical between phase relationships");
    check(fabs(rms_ip1 - rms_an1) < 1e-4 * rms_ip1,
        "right PCM identical between phase relationships");
    check(rms_ip0 > 0.01 && rms_ip1 > 0.01,
        "both carrier channels stay audible");
    check(fabs(rms_ip0 - rms_ip1) > 1e-3,
        "different left/right carriers keep their stereo positions");

    /*The legacy path must still cancel the anti-phase pair.*/
    g_vdr_init(&f_legacy, RATE);
    double legacy_energy = 0.0;
    for(int f_n = 0; f_n < FRAMES; ++f_n){
        double t = (double)f_n / (double)RATE;
        SGFLT mod = (SGFLT)(0.5 * sin(TAU * f_mod * t));
        SGFLT car_l = (SGFLT)(0.5 * sin(TAU * 880.0 * t));
        SGFLT car_r = (SGFLT)(0.4 * sin(TAU * 1010.0 * t));
        v_vdr_run(&f_legacy, mod, -mod, car_l, car_r);
        if(f_n >= FRAMES - MEASURED){
            legacy_energy += (double)f_legacy.output0 *
                (double)f_legacy.output0;
        }
    }
    check(sqrt(legacy_energy / MEASURED) < 1e-6,
        "legacy mode unchanged: anti-phase pair still cancels");
}

/*Drive the power remapping directly with a hand-placed envelope and check
 * it against an independent allocation computed in this test.*/
static void reference_allocation(
    const t_vdr_vocoder * a_self,
    int a_source_band,
    double a_gain,
    double * a_out_power
){
    double spacing = a_self->band_pitch_spacing;
    double pos = (double)a_source_band +
        (double)a_self->formant_shift / spacing;
    int idx = (int)floor(pos);
    double w1 = pos - floor(pos);
    double w0 = 1.0 - w1;
    double power = a_gain * a_gain;
    int f_i;

    for(f_i = 0; f_i < BANDS; ++f_i){
        a_out_power[f_i] = 0.0;
    }
    if(idx >= 0 && idx < BANDS){
        a_out_power[idx] += w0 * power;
    }
    if(idx + 1 >= 0 && idx + 1 < BANDS){
        a_out_power[idx + 1] += w1 * power;
    }
}

static void test_power_allocation(void){
    t_vdr_vocoder f_v;
    double spacing;
    const double g = 0.8;
    int f_i;
    int f_match;

    printf("test_power_allocation\n");
    g_vdr_init(&f_v, RATE);
    v_vdr_set_energy_mode(&f_v, 1);
    spacing = f_v.band_pitch_spacing;

    /*Zero shift maps every band onto itself.*/
    v_vdr_set_formant_shift(&f_v, 0.0f);
    for(f_i = 0; f_i < BANDS; ++f_i){
        f_v.band_gain[f_i] = 0.0f;
    }
    f_v.band_gain[32] = (SGFLT)g;
    v_vdr_apply_formant_shift(&f_v);
    check(fabs((double)f_v.band_gain[32] - g) < 1e-6,
        "zero shift returns the envelope to its own band");
    check(f_v.band_gain[31] == 0.0f && f_v.band_gain[33] == 0.0f,
        "zero shift leaves neighboring bands empty");

    /*Half a band up: 50/50 power split to the two adjacent centers.*/
    f_v.band_gain[32] = (SGFLT)g;
    v_vdr_set_formant_shift(&f_v, (SGFLT)(spacing * 0.5));
    v_vdr_apply_formant_shift(&f_v);
    double half_gain = g * sqrt(0.5);
    check(fabs((double)f_v.band_gain[32] - half_gain) < 1e-6 &&
          fabs((double)f_v.band_gain[33] - half_gain) < 1e-6,
        "positive half-band shift splits power by log distance");

    f_v.band_gain[32] = (SGFLT)g;
    f_v.band_gain[33] = 0.0f;
    v_vdr_set_formant_shift(&f_v, (SGFLT)(-spacing * 0.5));
    v_vdr_apply_formant_shift(&f_v);
    check(fabs((double)f_v.band_gain[31] - half_gain) < 1e-6 &&
          fabs((double)f_v.band_gain[32] - half_gain) < 1e-6,
        "negative half-band shift splits power downward");

    /*Exactly one full band of shift lands on the next center exactly.*/
    for(f_i = 0; f_i < BANDS; ++f_i){
        f_v.band_gain[f_i] = 0.0f;
    }
    f_v.band_gain[32] = (SGFLT)g;
    v_vdr_set_formant_shift(&f_v, (SGFLT)spacing);
    v_vdr_apply_formant_shift(&f_v);
    check(fabs((double)f_v.band_gain[33] - g) < 1e-6 &&
          f_v.band_gain[32] == 0.0f,
        "one-band shift moves the whole envelope to the next band");

    /*Arbitrary fractional shift: every band must match an independent
     * recomputation, including accumulation order.*/
    double shifts[4] = { 0.37f, -0.63f, 3.25f, -5.75f };
    int f_s;
    f_match = 1;
    for(f_s = 0; f_s < 4; ++f_s){
        for(f_i = 0; f_i < BANDS; ++f_i){
            f_v.band_gain[f_i] = (SGFLT)(0.1 + 0.01 * f_i);
        }
        v_vdr_set_formant_shift(&f_v, (SGFLT)shifts[f_s]);
        /*Independent reference computed from the same source envelopes.*/
        double ref[BANDS];
        for(f_i = 0; f_i < BANDS; ++f_i){
            ref[f_i] = 0.0;
        }
        for(f_i = 0; f_i < BANDS; ++f_i){
            double part[BANDS];
            reference_allocation(
                &f_v, f_i, (double)f_v.band_gain[f_i], part
            );
            for(int j = 0; j < BANDS; ++j){
                ref[j] += part[j];
            }
        }
        v_vdr_apply_formant_shift(&f_v);
        for(f_i = 0; f_i < BANDS; ++f_i){
            double expect = sqrt(ref[f_i]);
            if(fabs((double)f_v.band_gain[f_i] - expect) > 1e-5){
                f_match = 0;
                printf("    shift %.2f band %d: got %.8f want %.8f\n",
                    shifts[f_s], f_i, (double)f_v.band_gain[f_i], expect);
            }
        }
    }
    check(f_match,
        "fractional shifts match the independent power allocation");

    /*Upper edge: half the power falls into the virtual empty band above
     * the last real band and must be discarded, not piled onto band 63.*/
    for(f_i = 0; f_i < BANDS; ++f_i){
        f_v.band_gain[f_i] = 0.0f;
    }
    f_v.band_gain[BANDS - 1] = (SGFLT)g;
    v_vdr_set_formant_shift(&f_v, (SGFLT)(spacing * 0.5));
    v_vdr_apply_formant_shift(&f_v);
    check(fabs((double)f_v.band_gain[BANDS - 1] - half_gain) < 1e-6,
        "upper edge keeps only the in-range half of the power");
    double other = 0.0;
    for(f_i = 0; f_i < BANDS - 1; ++f_i){
        other += (double)f_v.band_gain[f_i] * (double)f_v.band_gain[f_i];
    }
    check(other < 1e-12,
        "the virtual upper band's share is discarded, no edge spike");

    /*Lower edge mirror image.*/
    for(f_i = 0; f_i < BANDS; ++f_i){
        f_v.band_gain[f_i] = 0.0f;
    }
    f_v.band_gain[0] = (SGFLT)g;
    v_vdr_set_formant_shift(&f_v, (SGFLT)(-spacing * 0.5));
    v_vdr_apply_formant_shift(&f_v);
    check(fabs((double)f_v.band_gain[0] - half_gain) < 1e-6,
        "lower edge keeps only the in-range half of the power");

    /*A full +12 semitone shift pushes the top band entirely off the grid.*/
    for(f_i = 0; f_i < BANDS; ++f_i){
        f_v.band_gain[f_i] = 0.0f;
    }
    f_v.band_gain[BANDS - 1] = (SGFLT)g;
    v_vdr_set_formant_shift(&f_v, 12.0f);
    v_vdr_apply_formant_shift(&f_v);
    double retained = 0.0;
    for(f_i = 0; f_i < BANDS; ++f_i){
        retained += (double)f_v.band_gain[f_i] *
            (double)f_v.band_gain[f_i];
    }
    check(retained < 1e-12,
        "out-of-grid power at +12 semitones is fully discarded");

    /*Power is conserved except for the shares lost into virtual bands.*/
    for(f_i = 0; f_i < BANDS; ++f_i){
        f_v.band_gain[f_i] = (SGFLT)(0.05 + 0.005 * f_i);
    }
    double in_power = 0.0;
    for(f_i = 0; f_i < BANDS; ++f_i){
        in_power += (double)f_v.band_gain[f_i] *
            (double)f_v.band_gain[f_i];
    }
    v_vdr_set_formant_shift(&f_v, 2.0f);
    v_vdr_apply_formant_shift(&f_v);
    double out_power = 0.0;
    for(f_i = 0; f_i < BANDS; ++f_i){
        out_power += (double)f_v.band_gain[f_i] *
            (double)f_v.band_gain[f_i];
    }
    check(out_power <= in_power + 1e-9 &&
          in_power - out_power < 0.25 * in_power,
        "remapping never creates power, only discards edge shares");
}

/*Run one second with the modulator tone on band 32, capturing the raw
 * per-band follower envelopes, the remapped gains and, optionally, the
 * stereo PCM when carriers are supplied.*/
static void run_shift(
    double a_shift,
    double a_car_l,
    double a_car_r,
    SGFLT * a_out0,
    SGFLT * a_out1,
    SGFLT * a_env,
    SGFLT * a_gain
){
    t_vdr_vocoder f_v;
    double f_mod = band_center_hz(32);
    int f_n;

    g_vdr_init(&f_v, RATE);
    v_vdr_set_energy_mode(&f_v, 1);
    v_vdr_set_formant_shift(&f_v, (SGFLT)a_shift);
    for(f_n = 0; f_n < FRAMES; ++f_n){
        double t = (double)f_n / (double)RATE;
        SGFLT mod = (SGFLT)(0.5 * sin(TAU * f_mod * t));
        SGFLT car_l = a_car_l > 0.0 ?
            (SGFLT)(0.5 * sin(TAU * a_car_l * t)) : 0.0f;
        SGFLT car_r = a_car_r > 0.0 ?
            (SGFLT)(0.4 * sin(TAU * a_car_r * t)) : 0.0f;
        v_vdr_run(&f_v, mod, mod, car_l, car_r);
        if(a_out0){
            a_out0[f_n] = f_v.output0;
        }
        if(a_out1){
            a_out1[f_n] = f_v.output1;
        }
    }
    for(f_n = 0; f_n < BANDS; ++f_n){
        if(a_env){
            a_env[f_n] = f_v.bands[f_n].env_follower.envelope;
        }
        if(a_gain){
            a_gain[f_n] = f_v.band_gain[f_n];
        }
    }
}

/*End-to-end checks on real DSP output: the shift only remaps the analyzed
 * envelopes (an exact power translation), while the carrier filters keep
 * their original frequencies.  Both shift directions are exercised across
 * adjacent centers and the grid edges.*/
static void test_formant_shift_pcm(void){
    static SGFLT env0[BANDS], gain0[BANDS];
    static SGFLT gain_up[BANDS], gain_down[BANDS], gain_half[BANDS];
    static SGFLT z0[FRAMES], z1[FRAMES], u0[FRAMES], u1[FRAMES];
    static SGFLT d0[FRAMES], d1[FRAMES];
    double f_car_l = band_center_hz(20);
    double f_car_r = band_center_hz(44);
    double spacing;
    int f_i;
    int f_translate_ok, f_envelope_ok, f_edge_ok, f_half_ok;

    printf("test_formant_shift_pcm "
        "(mod on band 32, carriers on band 20L / band 44R)\n");

    t_vdr_vocoder f_grid;
    g_vdr_init(&f_grid, RATE);
    spacing = f_grid.band_pitch_spacing;
    double shift_band = 12.0 * spacing;

    /*Zero-shift reference: analysis envelopes and the identity mapping.*/
    run_shift(0.0, 0.0, 0.0, NULL, NULL, env0, gain0);

    run_shift(shift_band, 0.0, 0.0, NULL, NULL, NULL, gain_up);
    run_shift(-shift_band, 0.0, 0.0, NULL, NULL, NULL, gain_down);
    run_shift(shift_band + spacing * 0.5, 0.0, 0.0, NULL, NULL, NULL,
        gain_half);

    /*An integer-band shift must translate the gains exactly:
     * gain_up[b] == gain0[b - 12], with nothing left below band 12.*/
    f_translate_ok = 1;
    for(f_i = 0; f_i < BANDS; ++f_i){
        SGFLT expect = f_i >= 12 ? gain0[f_i - 12] : 0.0f;
        double scale = fmax(1.0f, fmax(fabs(expect), fabs(gain_up[f_i])));
        if(fabs((double)gain_up[f_i] - (double)expect) > 1e-5 * scale){
            f_translate_ok = 0;
        }
        expect = f_i <= BANDS - 13 ? gain0[f_i + 12] : 0.0f;
        scale = fmax(1.0f, fmax(fabs(expect), fabs(gain_down[f_i])));
        if(fabs((double)gain_down[f_i] - (double)expect) > 1e-5 * scale){
            f_translate_ok = 0;
        }
    }
    check(f_translate_ok,
        "integer semitone shifts translate envelope power band-for-band");

    /*Bands past the far edge receive nothing: the virtual empty bands
     * absorb the out-of-range share instead of creating an edge spike.*/
    f_edge_ok = 1;
    for(f_i = 0; f_i < 12; ++f_i){
        f_edge_ok = f_edge_ok && gain_up[f_i] == 0.0f;
    }
    for(f_i = BANDS - 12; f_i < BANDS; ++f_i){
        f_edge_ok = f_edge_ok && gain_down[f_i] == 0.0f;
    }
    check(f_edge_ok, "shares beyond the grid edges are discarded");

    /*Half-band offset must match an independent allocation over the real
     * zero-shift envelopes, including power accumulation.*/
    f_half_ok = 1;
    {
        double ref_total[BANDS];
        for(f_i = 0; f_i < BANDS; ++f_i){
            ref_total[f_i] = 0.0;
        }
        for(f_i = 0; f_i < BANDS; ++f_i){
            double pos = (double)f_i + 12.5;
            int idx = (int)floor(pos);
            double w1 = pos - floor(pos);
            double power = (double)gain0[f_i] * (double)gain0[f_i];
            if(idx >= 0 && idx < BANDS){
                ref_total[idx] += (1.0 - w1) * power;
            }
            if(idx + 1 >= 0 && idx + 1 < BANDS){
                ref_total[idx + 1] += w1 * power;
            }
        }
        for(f_i = 0; f_i < BANDS; ++f_i){
            double expect = sqrt(ref_total[f_i]);
            double scale = fmax(1.0, fmax(expect, (double)gain_half[f_i]));
            if(fabs((double)gain_half[f_i] - expect) > 1e-5 * scale){
                f_half_ok = 0;
            }
        }
    }
    check(f_half_ok,
        "half-band shift matches independent power allocation on DSP output");

    /*The analysis itself is shift-independent: follower envelopes must be
     * identical for every shift setting.*/
    static SGFLT env_up[BANDS];
    run_shift(shift_band, 0.0, 0.0, NULL, NULL, env_up, NULL);
    f_envelope_ok = 1;
    for(f_i = 0; f_i < BANDS; ++f_i){
        f_envelope_ok = f_envelope_ok && env_up[f_i] == env0[f_i];
    }
    check(f_envelope_ok,
        "the shift knob only remaps envelopes, it does not retune analysis");

    /*The carrier filter centers never move.*/
    t_vdr_vocoder f_car;
    g_vdr_init(&f_car, RATE);
    v_vdr_set_formant_shift(&f_car, 12.0f);
    int f_carrier_fixed =
        f_car.bands[20].c_filter.cutoff_base ==
            f_grid.bands[20].c_filter.cutoff_base &&
        f_car.bands[32].c_filter.cutoff_base ==
            f_grid.bands[32].c_filter.cutoff_base &&
        f_car.bands[44].c_filter.cutoff_base ==
            f_grid.bands[44].c_filter.cutoff_base;
    check(f_carrier_fixed,
        "carrier filter centers keep their original frequencies");

    /*Directional PCM behavior with carriers 12 bands away from the
     * modulator: an up-shift drives the right carrier harder and eases the
     * left one, and vice versa.  Margins are loose because the 2-pole
     * bandpasses have broad skirts.*/
    run_shift(0.0, f_car_l, f_car_r, z0, z1, NULL, NULL);
    run_shift(shift_band, f_car_l, f_car_r, u0, u1, NULL, NULL);
    run_shift(-shift_band, f_car_l, f_car_r, d0, d1, NULL, NULL);

    double zero_l = tone_amp(
        z0 + FRAMES - MEASURED, MEASURED, f_car_l, 0.0);
    double zero_r = tone_amp(
        z1 + FRAMES - MEASURED, MEASURED, f_car_r, 0.0);
    double up_l = tone_amp(
        u0 + FRAMES - MEASURED, MEASURED, f_car_l, 0.0);
    double up_r = tone_amp(
        u1 + FRAMES - MEASURED, MEASURED, f_car_r, 0.0);
    double down_l = tone_amp(
        d0 + FRAMES - MEASURED, MEASURED, f_car_l, 0.0);
    double down_r = tone_amp(
        d1 + FRAMES - MEASURED, MEASURED, f_car_r, 0.0);

    check(up_r > 1.25 * zero_r && up_l < 0.8 * zero_l,
        "positive shift moves the wet signal onto the upper carrier");
    check(down_l > 1.25 * zero_l && down_r < 0.8 * zero_r,
        "negative shift moves the wet signal onto the lower carrier");
    check(buf_rms(u0 + FRAMES - MEASURED, MEASURED) > 0.01 &&
          buf_rms(d1 + FRAMES - MEASURED, MEASURED) > 0.01,
        "both shift directions still produce audible wet PCM");
}

/*With no carrier, the low/high direct-through is the only output.  The
 * two sides carry different signals so a mono fold or swapped wiring
 * cannot hide.  Checks both channel separation and the legacy 0.25 ratio.*/
static void test_bypass_passthrough(void){
    t_vdr_vocoder f_a, f_b;
    static SGFLT a0[FRAMES], a1[FRAMES], b0[FRAMES], b1[FRAMES];
    int f_n;

    printf("test_bypass_passthrough (no carrier, distinct L/R signals)\n");

    g_vdr_init(&f_a, RATE);
    v_vdr_set_energy_mode(&f_a, 1);
    g_vdr_init(&f_b, RATE);
    v_vdr_set_energy_mode(&f_b, 1);

    for(f_n = 0; f_n < FRAMES; ++f_n){
        double t = (double)f_n / (double)RATE;
        /*Low material, well under the 200 Hz low-pass cutoff.*/
        SGFLT low_l = (SGFLT)(0.5 * sin(TAU * 80.0 * t));
        SGFLT low_r = (SGFLT)(0.35 * sin(TAU * 110.0 * t));
        /*High material, well above the 7500 Hz high-pass cutoff.*/
        SGFLT high_l = (SGFLT)(0.5 * sin(TAU * 9000.0 * t));
        SGFLT high_r = (SGFLT)(0.3 * sin(TAU * 9700.0 * t));

        v_vdr_run(&f_a, low_l, low_r, 0.0f, 0.0f);
        a0[f_n] = f_a.output0;
        a1[f_n] = f_a.output1;

        v_vdr_run(&f_b, high_l, high_r, 0.0f, 0.0f);
        b0[f_n] = f_b.output0;
        b1[f_n] = f_b.output1;
    }

    double low_l_rms = buf_rms(a0 + FRAMES - MEASURED, MEASURED);
    double low_r_rms = buf_rms(a1 + FRAMES - MEASURED, MEASURED);
    double high_l_rms = buf_rms(b0 + FRAMES - MEASURED, MEASURED);
    double high_r_rms = buf_rms(b1 + FRAMES - MEASURED, MEASURED);

    check(low_l_rms > 0.05 && low_r_rms > 0.03,
        "low bypass passes both modulator channels");
    check(high_l_rms > 0.05 && high_r_rms > 0.03,
        "high bypass passes both modulator channels");

    /*The 200 Hz low-pass is near unity at 80 Hz, so the 0.25 direct
     * through reads close to a quarter of the input RMS.  The 7500 Hz
     * high-pass is still 1.5 octaves from the 9 kHz tone, so its passband
     * is not unity; that response is shared with the legacy path and is
     * checked separately below rather than assumed here.*/
    check(fabs(low_l_rms / (0.5 * 0.7071) - 0.25) < 0.1 * 0.25,
        "low bypass keeps the legacy 0.25 direct ratio");

    /*With identical mono modulator inputs the energy path must reproduce
     * the legacy bypass exactly, including the endpoint filter response
     * and the 0.25 ratio.  Fresh instances run both modes in parallel.*/
    t_vdr_vocoder f_low_energy, f_low_legacy, f_high_energy, f_high_legacy;
    double eq_low_legacy = 0.0, eq_low_energy = 0.0;
    double eq_high_legacy = 0.0, eq_high_energy = 0.0;
    g_vdr_init(&f_low_energy, RATE);
    v_vdr_set_energy_mode(&f_low_energy, 1);
    g_vdr_init(&f_low_legacy, RATE);
    g_vdr_init(&f_high_energy, RATE);
    v_vdr_set_energy_mode(&f_high_energy, 1);
    g_vdr_init(&f_high_legacy, RATE);
    for(f_n = 0; f_n < FRAMES; ++f_n){
        double t = (double)f_n / (double)RATE;
        SGFLT low_l = (SGFLT)(0.5 * sin(TAU * 80.0 * t));
        SGFLT high_l = (SGFLT)(0.5 * sin(TAU * 9000.0 * t));

        v_vdr_run(&f_low_energy, low_l, low_l, 0.0f, 0.0f);
        v_vdr_run(&f_low_legacy, low_l, low_l, 0.0f, 0.0f);
        v_vdr_run(&f_high_energy, high_l, high_l, 0.0f, 0.0f);
        v_vdr_run(&f_high_legacy, high_l, high_l, 0.0f, 0.0f);

        if(f_n >= FRAMES - MEASURED){
            eq_low_energy += (double)f_low_energy.output0 *
                (double)f_low_energy.output0;
            eq_low_legacy += (double)f_low_legacy.output0 *
                (double)f_low_legacy.output0;
            eq_high_energy += (double)f_high_energy.output0 *
                (double)f_high_energy.output0;
            eq_high_legacy += (double)f_high_legacy.output0 *
                (double)f_high_legacy.output0;
        }
    }
    check(fabs(sqrt(eq_low_energy / MEASURED) -
               sqrt(eq_low_legacy / MEASURED)) <
              1e-6 * sqrt(eq_low_legacy / MEASURED),
        "low bypass matches the legacy path for identical L/R input");
    check(fabs(sqrt(eq_high_energy / MEASURED) -
               sqrt(eq_high_legacy / MEASURED)) <
              1e-6 * sqrt(eq_high_legacy / MEASURED),
        "high bypass matches the legacy path for identical L/R input");

    /*Swap the inputs: each output channel must follow its own side.
     * Reuse f_a/f_b with swapped low/high signals.*/
    static SGFLT s0[FRAMES], s1[FRAMES], t0[FRAMES], t1[FRAMES];
    g_vdr_init(&f_a, RATE);
    v_vdr_set_energy_mode(&f_a, 1);
    g_vdr_init(&f_b, RATE);
    v_vdr_set_energy_mode(&f_b, 1);
    for(f_n = 0; f_n < FRAMES; ++f_n){
        double t = (double)f_n / (double)RATE;
        SGFLT low_l = (SGFLT)(0.5 * sin(TAU * 80.0 * t));
        SGFLT low_r = (SGFLT)(0.35 * sin(TAU * 110.0 * t));
        SGFLT high_l = (SGFLT)(0.5 * sin(TAU * 9000.0 * t));
        SGFLT high_r = (SGFLT)(0.3 * sin(TAU * 9700.0 * t));

        v_vdr_run(&f_a, low_r, low_l, 0.0f, 0.0f);
        s0[f_n] = f_a.output0;
        s1[f_n] = f_a.output1;
        v_vdr_run(&f_b, high_r, high_l, 0.0f, 0.0f);
        t0[f_n] = f_b.output0;
        t1[f_n] = f_b.output1;
    }
    double swap_low_l = buf_rms(s0 + FRAMES - MEASURED, MEASURED);
    double swap_low_r = buf_rms(s1 + FRAMES - MEASURED, MEASURED);
    double swap_high_l = buf_rms(t0 + FRAMES - MEASURED, MEASURED);
    double swap_high_r = buf_rms(t1 + FRAMES - MEASURED, MEASURED);

    check(fabs(swap_low_l - low_r_rms) < 0.02 * low_r_rms &&
          fabs(swap_low_r - low_l_rms) < 0.02 * low_l_rms,
        "low bypass stays on its own left/right channel when swapped");
    check(fabs(swap_high_l - high_r_rms) < 0.02 * high_r_rms &&
          fabs(swap_high_r - high_l_rms) < 0.02 * high_l_rms,
        "high bypass stays on its own left/right channel when swapped");
}

/*Setter validation: finite range, clamping, and the mode switch itself.*/
static void test_setters(void){
    t_vdr_vocoder f_v;

    printf("test_setters\n");
    g_vdr_init(&f_v, RATE);

    check(f_v.energy_mode == 0, "fresh instances default to legacy mode");
    v_vdr_set_energy_mode(&f_v, 1);
    check(f_v.energy_mode == 1, "energy mode can be enabled");
    v_vdr_set_energy_mode(&f_v, 0);
    check(f_v.energy_mode == 0, "energy mode can be disabled again");

    v_vdr_set_formant_shift(&f_v, NAN);
    check(f_v.formant_shift == 0.0f, "non-finite shift becomes zero");
    v_vdr_set_formant_shift(&f_v, INFINITY);
    check(f_v.formant_shift == 0.0f, "infinite shift becomes zero");
    v_vdr_set_formant_shift(&f_v, 50.0f);
    check(f_v.formant_shift == VOCODER_SHIFT_MAX,
        "over-range positive shift is clamped");
    v_vdr_set_formant_shift(&f_v, -50.0f);
    check(f_v.formant_shift == VOCODER_SHIFT_MIN,
        "over-range negative shift is clamped");
    v_vdr_set_formant_shift(&f_v, 7.5f);
    check(f_v.formant_shift == 7.5f, "in-range shift is stored");
}

int main(void){
    test_phase_invariance();
    test_power_allocation();
    test_formant_shift_pcm();
    test_bypass_passthrough();
    test_setters();

    printf("\n%s: %d failure(s)\n",
        g_failures ? "FAILED" : "ALL TESTS PASSED", g_failures);
    return g_failures ? 1 : 0;
}
