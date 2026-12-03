#include <math.h>

#include "audiodsp/modules/filter/svf_stereo.h"
#include "audiodsp/modules/filter/vocoder.h"
#include "audiodsp/modules/modulation/env_follower2.h"


void g_vdr_band_init(
    t_vdr_band * self,
    SGFLT a_sr,
    SGFLT a_pitch,
    SGFLT a_res
){
    SGFLT f_release = (1.0f / f_pit_midi_note_to_hz(a_pitch));
    g_svf_init(&self->m_filter, a_sr);
    v_svf_set_res(&self->m_filter, a_res);
    v_svf_set_cutoff_base(&self->m_filter, a_pitch);
    v_svf_set_cutoff(&self->m_filter);
    g_svf_init(&self->m_filter2, a_sr);
    v_svf_set_res(&self->m_filter2, a_res);
    v_svf_set_cutoff_base(&self->m_filter2, a_pitch);
    v_svf_set_cutoff(&self->m_filter2);
    g_enf_init(&self->env_follower, a_sr);
    v_enf_set(&self->env_follower, 0.001f, f_release);
    g_svf2_init(&self->c_filter, a_sr);
    v_svf2_set_res(&self->c_filter, a_res);
    v_svf2_set_cutoff_base(&self->c_filter, a_pitch);
    v_svf2_set_cutoff(&self->c_filter);
}

void g_vdr_init(t_vdr_vocoder * self, SGFLT a_sr){
    int f_i;
    SGFLT f_freq = f_pit_hz_to_midi_note(240.0f);
    SGFLT f_inc = (f_pit_hz_to_midi_note(7200.0f) - f_freq) /
        (SGFLT)VOCODER_BAND_COUNT;

    self->output0 = 0.0f;
    self->output1 = 0.0f;
    self->energy_mode = 0;
    self->formant_shift = 0.0f;
    self->band_pitch_first = f_freq;
    self->band_pitch_spacing = f_inc;

    for(f_i = 0; f_i < VOCODER_BAND_COUNT; ++f_i){
        g_vdr_band_init(
            &self->bands[f_i],
            a_sr,
            f_freq,
            -2.1f
        );
        self->band_gain[f_i] = 0.0f;
        self->band_power[f_i] = 0.0f;
        f_freq += f_inc;
    }

    g_vdr_band_init(
        &self->low_band,
        a_sr,
        f_pit_hz_to_midi_note(200.0f),
        -6.0f
    );
    g_vdr_band_init(
        &self->high_band,
        a_sr,
        f_pit_hz_to_midi_note(7500.0f),
        -6.0f
    );

}

void v_vdr_set_energy_mode(t_vdr_vocoder * self, int a_enabled){
    self->energy_mode = a_enabled ? 1 : 0;
}

void v_vdr_set_formant_shift(t_vdr_vocoder * self, SGFLT a_semitones){
    if(!isfinite(a_semitones)){
        a_semitones = 0.0f;
    }
    if(a_semitones < VOCODER_SHIFT_MIN){
        a_semitones = VOCODER_SHIFT_MIN;
    }
    else if(a_semitones > VOCODER_SHIFT_MAX){
        a_semitones = VOCODER_SHIFT_MAX;
    }
    self->formant_shift = a_semitones;
}

/*Combine the two modulator filter outputs as a root mean square, so the
 * two channels contribute energy instead of cancelling when anti-phased.*/
static SGFLT f_vdr_rms_pair(SGFLT a_mod0, SGFLT a_mod1){
    return sqrtf(0.5f * ((a_mod0 * a_mod0) + (a_mod1 * a_mod1)));
}

void v_vdr_apply_formant_shift(t_vdr_vocoder * self){
    int f_i;
    SGFLT f_pos;
    SGFLT f_floor;
    int f_idx;
    SGFLT f_w0, f_w1;
    SGFLT f_power;

    for(f_i = 0; f_i < VOCODER_BAND_COUNT; ++f_i){
        self->band_power[f_i] = 0.0f;
    }

    /*Position of each source center on the synthesis grid, in bands.
     * The grid is equally spaced in log frequency (MIDI notes), so the
     * semitone shift is a constant translation.*/
    for(f_i = 0; f_i < VOCODER_BAND_COUNT; ++f_i){
        f_pos = (SGFLT)f_i +
            (self->formant_shift / self->band_pitch_spacing);
        f_floor = floorf(f_pos);
        f_idx = (int)f_floor;
        /*Split by logarithmic distance: the lower neighbor gets the
         * share (1 - frac), the upper neighbor frac.*/
        f_w1 = f_pos - f_floor;
        f_w0 = 1.0f - f_w1;
        f_power = self->band_gain[f_i] * self->band_gain[f_i];

        /*Indices outside the real bands land in the virtual empty bands
         * that extend the grid one step past each end; that power share
         * is dropped instead of accumulating on the edge band.*/
        if(f_idx >= 0 && f_idx < VOCODER_BAND_COUNT){
            self->band_power[f_idx] += f_w0 * f_power;
        }
        if((f_idx + 1) >= 0 && (f_idx + 1) < VOCODER_BAND_COUNT){
            self->band_power[f_idx + 1] += f_w1 * f_power;
        }
    }

    for(f_i = 0; f_i < VOCODER_BAND_COUNT; ++f_i){
        self->band_gain[f_i] = sqrtf(self->band_power[f_i]);
    }
}

/*Energy-linked path.  The modulator channels are analyzed separately and
 * RMS-combined per band, the same envelopes modulate both carrier
 * channels, and the low/high direct-through keeps each side separate.*/
static void v_vdr_run_energy(
    t_vdr_vocoder * self,
    SGFLT a_mod_in0,
    SGFLT a_mod_in1,
    SGFLT a_input0,
    SGFLT a_input1
){
    int f_i;
    t_vdr_band * f_band;
    SGFLT f_mod0, f_mod1, f_detected;

    self->output0 = 0.0f;
    self->output1 = 0.0f;

    for(f_i = 0; f_i < VOCODER_BAND_COUNT; ++f_i){
        f_band = &self->bands[f_i];
        /*Each modulator channel gets its own analysis filter state so a
         * phase inversion on one side cannot leak into the other.*/
        f_mod0 = v_svf_run_2_pole_bp(&f_band->m_filter, a_mod_in0);
        f_mod1 = v_svf_run_2_pole_bp(&f_band->m_filter2, a_mod_in1);
        f_detected = f_vdr_rms_pair(f_mod0, f_mod1);
        v_enf_run(&f_band->env_follower, f_detected);
        self->band_gain[f_i] = f_band->env_follower.envelope;
    }

    v_vdr_apply_formant_shift(self);

    for(f_i = 0; f_i < VOCODER_BAND_COUNT; ++f_i){
        f_band = &self->bands[f_i];
        v_svf2_run_2_pole_bp(&f_band->c_filter, a_input0, a_input1);
        self->output0 += f_band->c_filter.output0 * self->band_gain[f_i];
        self->output1 += f_band->c_filter.output1 * self->band_gain[f_i];
    }

    f_band = &self->low_band;

    f_mod0 = v_svf_run_2_pole_lp(&f_band->m_filter, a_mod_in0);
    f_mod1 = v_svf_run_2_pole_lp(&f_band->m_filter2, a_mod_in1);
    f_detected = f_vdr_rms_pair(f_mod0, f_mod1);
    v_enf_run(&f_band->env_follower, f_detected);

    v_svf2_run_2_pole_lp(&f_band->c_filter, a_input0, a_input1);
    self->output0 += f_band->c_filter.output0 * f_band->env_follower.envelope;
    self->output1 += f_band->c_filter.output1 * f_band->env_follower.envelope;

    /*Legacy 0.25 direct-through, returned to the channel it came from*/
    self->output0 += f_mod0 * 0.25f;
    self->output1 += f_mod1 * 0.25f;

    f_band = &self->high_band;

    f_mod0 = v_svf_run_2_pole_hp(&f_band->m_filter, a_mod_in0);
    f_mod1 = v_svf_run_2_pole_hp(&f_band->m_filter2, a_mod_in1);
    f_detected = f_vdr_rms_pair(f_mod0, f_mod1);
    v_enf_run(&f_band->env_follower, f_detected);

    v_svf2_run_2_pole_hp(&f_band->c_filter, a_input0, a_input1);
    self->output0 += f_band->c_filter.output0 * f_band->env_follower.envelope;
    self->output1 += f_band->c_filter.output1 * f_band->env_follower.envelope;

    self->output0 += f_mod0 * 0.25f;
    self->output1 += f_mod1 * 0.25f;
}

void v_vdr_run(
    t_vdr_vocoder * self,
    SGFLT a_mod_in0,
    SGFLT a_mod_in1,
    SGFLT a_input0,
    SGFLT a_input1
){
    int f_i;
    SGFLT f_env_val;
    t_state_variable_filter * f_m_filter;
    t_svf2_filter * f_c_filter;
    t_enf2_env_follower * f_envf;
    SGFLT f_mono_input = (a_mod_in0 + a_mod_in1) * 0.5f;

    if(self->energy_mode){
        v_vdr_run_energy(
            self,
            a_mod_in0,
            a_mod_in1,
            a_input0,
            a_input1
        );
        return;
    }

    self->output0 = 0.0f;
    self->output1 = 0.0f;

    for(f_i = 0; f_i < VOCODER_BAND_COUNT; ++f_i){
        f_m_filter = &self->bands[f_i].m_filter;
        f_envf = &self->bands[f_i].env_follower;
        f_c_filter = &self->bands[f_i].c_filter;

        f_env_val = v_svf_run_2_pole_bp(
            f_m_filter,
            f_mono_input
        );
        v_enf_run(f_envf, f_env_val);

        v_svf2_run_2_pole_bp(f_c_filter, a_input0, a_input1);
        self->output0 += f_c_filter->output0 * f_envf->envelope;
        self->output1 += f_c_filter->output1 * f_envf->envelope;
    }

    f_m_filter = &self->low_band.m_filter;
    f_envf = &self->low_band.env_follower;
    f_c_filter = &self->low_band.c_filter;

    f_env_val = v_svf_run_2_pole_lp(f_m_filter, f_mono_input);
    v_enf_run(f_envf, f_env_val);

    v_svf2_run_2_pole_lp(f_c_filter, a_input0, a_input1);
    self->output0 += f_c_filter->output0 * f_envf->envelope;
    self->output1 += f_c_filter->output1 * f_envf->envelope;

    f_env_val *= 0.25f;
    self->output0 += f_env_val;
    self->output1 += f_env_val;

    f_m_filter = &self->high_band.m_filter;
    f_envf = &self->high_band.env_follower;
    f_c_filter = &self->high_band.c_filter;

    f_env_val = v_svf_run_2_pole_hp(f_m_filter, f_mono_input);
    v_enf_run(f_envf, f_env_val);

    v_svf2_run_2_pole_hp(f_c_filter, a_input0, a_input1);
    self->output0 += f_c_filter->output0 * f_envf->envelope;
    self->output1 += f_c_filter->output1 * f_envf->envelope;

    f_env_val *= 0.25f;
    self->output0 += f_env_val;
    self->output1 += f_env_val;
}
