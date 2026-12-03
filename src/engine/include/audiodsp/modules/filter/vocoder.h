/*
This file is part of the Stargate project, Copyright Stargate Team

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; version 3 of the License.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#ifndef VOCODER_H
#define VOCODER_H

#include "audiodsp/modules/filter/svf_stereo.h"
#include "audiodsp/modules/modulation/env_follower2.h"
#include "compiler.h"


#define VOCODER_BAND_COUNT 64
#define VOCODER_BAND_COUNT_M1 (VOCODER_BAND_COUNT - 1)

/*Formant shift bounds, in semitones*/
#define VOCODER_SHIFT_MIN (-12.0f)
#define VOCODER_SHIFT_MAX (12.0f)

typedef struct
{
    t_state_variable_filter m_filter;
    /*Second independent analysis kernel, identical tuning to m_filter.
     * Only the energy mode uses it, so the two modulator channels are
     * filtered with separate state instead of sharing one.*/
    t_state_variable_filter m_filter2;
    t_enf2_env_follower env_follower;
    t_svf2_filter c_filter;
}t_vdr_band;

typedef struct
{
    SGFLT output0, output1;
    t_vdr_band bands[VOCODER_BAND_COUNT];
    t_vdr_band low_band;
    t_vdr_band high_band;
    /*When zero, v_vdr_run uses the legacy mono-summed modulator path.
     * When non-zero, the two modulator channels are analyzed separately
     * and RMS-combined per band so opposite-phase material is not
     * cancelled.*/
    int energy_mode;
    /*Analysis-to-synthesis band remapping, in semitones.  Only used in
     * energy mode, and it never retunes the carrier filters.*/
    SGFLT formant_shift;
    /*Log-frequency grid of the inner band centers, in MIDI notes*/
    SGFLT band_pitch_first;
    SGFLT band_pitch_spacing;
    /*Per-band modulation gain after formant remapping, and the power
     * accumulator used while building it*/
    SGFLT band_gain[VOCODER_BAND_COUNT];
    SGFLT band_power[VOCODER_BAND_COUNT];
}t_vdr_vocoder;


void g_vdr_band_init(
    t_vdr_band * self,
    SGFLT a_sr,
    SGFLT a_pitch,
    SGFLT a_res
);

void g_vdr_init(t_vdr_vocoder * self, SGFLT a_sr);

void v_vdr_run(
    t_vdr_vocoder * self,
    SGFLT a_mod_in0,
    SGFLT a_mod_in1,
    SGFLT a_input0,
    SGFLT a_input1
);

/*Enable (non-zero) or disable (zero) the stereo energy-linked analysis.
 * Disabled instances keep the exact legacy v_vdr_run behavior.*/
void v_vdr_set_energy_mode(t_vdr_vocoder * self, int a_enabled);

/*Set the formant shift in semitones.  Non-finite values become zero and
 * out-of-range values are clamped to VOCODER_SHIFT_MIN/MAX.  Call before
 * or between processing runs; it only changes how the analyzed envelopes
 * are mapped onto the synthesis bands.*/
void v_vdr_set_formant_shift(t_vdr_vocoder * self, SGFLT a_semitones);

/*Remap the per-band envelopes in self->band_gain onto the synthesis band
 * grid, splitting envelope power by logarithmic distance to the two
 * neighboring carrier centers.  Virtual empty bands extend the grid one
 * step past each end, so the out-of-range power share is discarded rather
 * than piled onto the last real band.  Zero shift maps every band onto
 * itself.  Exposed for offline testing of the power allocation.*/
void v_vdr_apply_formant_shift(t_vdr_vocoder * self);

#endif /* VOCODER_H */
