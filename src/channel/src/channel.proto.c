/*
 * Copyright (c) 2007 - 2022 Joseph Gaeddert
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

//
// Generic channel
//

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#include "fading_util.h"

// portable structured channel object
struct CHANNEL(_s) {
    // additive white Gauss noise
    int             enabled_awgn;       // AWGN enabled?
    T               gamma;              // channel gain
    T               nstd;               // noise standard deviation
    float           noise_floor;        // noise floor density [dB]
    float           snr;                // signal-to-noise ratio [dB]

    // carrier offset
    int             enabled_carrier;    // carrier offset enabled?
    float           dphi;               // channel gain
    float           phi;                // noise standard deviation
    NCO()           nco;                // oscillator

    // multi-path channel
    int             enabled_multipath;  // enable multi-path channel filter?
    FIRFILT()       channel_filter;     // multi-path channel filter object
    TC *            h;                  // multi-path channel filter coefficients
    unsigned int    h_len;              // multi-path channel filter length

    // shadowing channel: stationary AR(1) log-normal dB process
    int             enabled_shadowing;  // enable shadowing?
    fb_rng_t        fading_rng;        // fast normal RNG for fading/noise
    float           shadow_g;           // current shadow level [dB], N(0,std^2)
    float           shadow_rho;         // AR(1) coefficient (1 - Doppler fd)
    float           shadow_innov;       // innovation std: sigma*sqrt(1-rho^2)
    float           shadowing_std;      // shadowing standard deviation [dB]
    float           shadowing_fd;       // shadowing Doppler frequency
};

// create structured channel object with default parameters
CHANNEL() CHANNEL(_create)(void)
{
    CHANNEL() q = (CHANNEL()) malloc(sizeof(struct CHANNEL(_s)));

    // initialize all options as off
    q->enabled_awgn      = 0;
    q->enabled_carrier   = 0;
    q->enabled_multipath = 0;
    q->enabled_shadowing = 0;

    // create internal objects
    q->nco              = NCO(_create)(LIQUID_VCO);
    q->h_len            = 1;
    q->h                = (TC*) malloc(q->h_len*sizeof(TC));
    q->h[0]             = 1.0f;
    q->channel_filter   = FIRFILT(_create)(q->h, q->h_len);

    // shadowing state (configured later via CHANNEL(_add_shadowing))
    fb_rng_seed(&q->fading_rng, fb_rng_fresh_seed());
    q->shadow_g         = 0.0f;
    q->shadow_rho       = 1.0f;
    q->shadow_innov     = 0.0f;
    q->shadowing_std    = 0.0f;
    q->shadowing_fd     = 0.0f;

    // return object
    return q;
}

// copy object
CHANNEL() CHANNEL(_copy)(CHANNEL() q_orig)
{
    // validate input
    if (q_orig == NULL)
        return liquid_error_config("channel_%s_copy(), object cannot be NULL", EXTENSION_FULL);

    // create filter object and copy base parameters
    CHANNEL() q_copy = (CHANNEL()) malloc(sizeof(struct CHANNEL(_s)));
    memmove(q_copy, q_orig, sizeof(struct CHANNEL(_s)));

    // copy nco
    q_copy->nco = NCO(_copy)(q_orig->nco);

    // copy channel filter
    q_copy->h = (TC*) malloc(q_copy->h_len*sizeof(TC));
    memmove(q_copy->h, q_orig->h, q_copy->h_len*sizeof(TC));
    q_copy->channel_filter = FIRFILT(_copy)(q_orig->channel_filter);

    // shadowing state (AR level and RNG state) is copied by the struct
    // memmove above; no external shadowing filter object exists anymore

    return q_copy;
}

// destroy channel object
int CHANNEL(_destroy)(CHANNEL() _q)
{
    // destroy internal objects
    NCO(_destroy)(_q->nco);
    FIRFILT(_destroy)(_q->channel_filter);
    free(_q->h);

    // free main object memory
    free(_q);
    return LIQUID_OK;
}

// print channel object
int CHANNEL(_print)(CHANNEL() _q)
{
    printf("channel\n");
    if (_q->enabled_awgn)       printf("  AWGN:      SNR=%.3f dB, gamma=%.3f, std=%.6f\n", _q->snr, _q->gamma, _q->nstd);
    if (_q->enabled_carrier)    printf("  carrier:   dphi=%.3f, phi=%.3f\n", _q->dphi, _q->phi);
    if (_q->enabled_multipath)  printf("  multipath: h_len=%u\n", _q->h_len);
    if (_q->enabled_shadowing)  printf("  shadowing: std=%.3fdB, fd=%.3f\n", _q->shadowing_std, _q->shadowing_fd);
    return LIQUID_OK;
}

// apply additive white Gausss noise impairment
//  _q           : channel object
//  _noise_floor : noise floor power spectral density
//  _snr         : signal-to-noise ratio [dB]
int CHANNEL(_add_awgn)(CHANNEL() _q,
                       float     _noise_floor,
                       float     _snr)
{
    // enable module
    _q->enabled_awgn = 1;

    //
    _q->noise_floor = _noise_floor;
    _q->snr         = _snr;

    // set values appropriately
    _q->nstd  = powf(10.0f, _noise_floor/20.0f);
    _q->gamma = powf(10.0f, (_q->snr+_q->noise_floor)/20.0f);
    return LIQUID_OK;
}

// apply carrier offset impairment
//  _q          : channel object
//  _frequency  : carrier frequency offse [radians/sample
//  _phase      : carrier phase offset    [radians]
int CHANNEL(_add_carrier_offset)(CHANNEL() _q,
                                 float     _frequency,
                                 float     _phase)
{
    // enable module
    _q->enabled_carrier = 1;

    // carrier frequency/phase offsets
    _q->dphi = _frequency;
    _q->phi  = _phase;

    // set values appropriately
    NCO(_set_frequency)(_q->nco, _q->dphi);
    NCO(_set_phase)    (_q->nco, _q->phi);
    return LIQUID_OK;
}

// apply multi-path channel impairment
//  _q          : channel object
//  _h          : channel coefficients (NULL for random)
//  _h_len      : number of channel coefficients
int CHANNEL(_add_multipath)(CHANNEL()    _q,
                            TC *         _h,
                            unsigned int _h_len)
{
    if (_h_len == 0)
        return liquid_error(LIQUID_EIMODE,"channel_%s_add_multipath(), filter length is zero (ignoring)", EXTENSION_FULL);
    if (_h_len > 1000)
        return liquid_error(LIQUID_EIMODE,"channel_%s_add_multipath(), filter length exceeds maximum", EXTENSION_FULL);

    // enable module
    _q->enabled_multipath = 1;

    // set values appropriately
    // TODO: test for types other than float complex
    if (_q->h_len != _h_len)
        _q->h = (TC*) realloc(_q->h, _h_len*sizeof(TC));

    // update length
    _q->h_len = _h_len;
    
    // copy coefficients internally
    if (_h == NULL) {
        // generate random coefficients using m-sequence generator
        // TODO: support types other than float
        _q->h[0] = 1.0f;
        unsigned int i;
        msequence ms = msequence_create_default(14);
        for (i=1; i<_q->h_len; i++) {
            float vi = msequence_generate_symbol(ms, 8) / 256.0f - 0.5f;
            float vq = msequence_generate_symbol(ms, 8) / 256.0f - 0.5f;
            _q->h[i] = (vi + _Complex_I*vq) * 0.5f;
        }
        msequence_destroy(ms);
    } else {
        // copy coefficients internally
        memmove(_q->h, _h, _q->h_len*sizeof(TC));
    }

    // re-create channel filter
    _q->channel_filter = FIRFILT(_recreate)(_q->channel_filter, _q->h, _q->h_len);
    return LIQUID_OK;
}

// apply slowly-varying shadowing impairment
//  _q          : channel object
//  _sigma      : std. deviation for log-normal shadowing [dB]
//  _fd         : Doppler frequency, _fd in (0,0.5)
//
// The shadow level G[n] (in dB) is a stationary zero-mean Gaussian AR(1)
// process,
//     G[n] = rho*G[n-1] + sigma*sqrt(1-rho^2)*z[n],  rho = 1 - _fd,
// with z[n] ~ N(0,1).  Its adjacent-sample correlation is exactly rho, the same
// pole as the original one-pole low-pass implementation, while its steady
// state (and initial) standard deviation is exactly _sigma for every _fd.
// The state is drawn from the stationary distribution at creation so the
// statistics hold from the first sample of every (short) burst.
int CHANNEL(_add_shadowing)(CHANNEL() _q,
                            float     _sigma,
                            float     _fd)
{
    if (_q->enabled_shadowing)
        return liquid_error(LIQUID_EIMODE,"channel_%s_add_shadowing(), shadowing already enabled", EXTENSION_FULL);
    if (_sigma <= 0)
        return liquid_error(LIQUID_EIMODE,"channel_%s_add_shadowing(), standard deviation less than or equal to zero", EXTENSION_FULL);
    if (_fd <= 0 || _fd >= 0.5)
        return liquid_error(LIQUID_EIMODE,"channel_%s_add_shadowing(), Doppler frequency must be in (0,0.5)", EXTENSION_FULL);

    // enable module
    _q->enabled_shadowing = 1;

    _q->shadowing_std = _sigma;
    _q->shadowing_fd  = _fd;

    // AR(1) dynamics: same correlation pole as the legacy IIR filter
    _q->shadow_rho   = 1.0f - _fd;
    // stable form of sqrt(1-rho^2) = sqrt(2*_fd - _fd^2)
    _q->shadow_innov = _sigma * sqrtf(2.0f*_fd - _fd*_fd);

    // initialize the dB level from the stationary N(0,sigma^2) distribution
    _q->shadow_g = _sigma * fb_randn(&_q->fading_rng);

    return LIQUID_OK;
}

// apply channel impairments on single input sample
//  _q      : channel object
//  _x      : input sample
//  _y      : output sample pointer
int CHANNEL(_execute)(CHANNEL() _q,
                      TI        _x,
                      TO *      _y)
{
    float complex r;
    // apply filter
    if (_q->enabled_multipath) {
        FIRFILT(_push)(   _q->channel_filter, _x);
        FIRFILT(_execute)(_q->channel_filter, &r);
    } else {
        r = _x;
    }

    // apply shadowing if enabled
    if (_q->enabled_shadowing) {
        // advance the stationary AR(1) log-normal dB process and convert to
        // a linear amplitude gain: g = 10^(G/20)
        float z = fb_randn(&_q->fading_rng);
        _q->shadow_g = _q->shadow_rho * _q->shadow_g
                     + _q->shadow_innov * z;
        float g = fb_db_to_gain(_q->shadow_g);
        r *= g;
    }

    // apply carrier if enabled
    if (_q->enabled_carrier) {
        NCO(_mix_up)(_q->nco, r, &r);
        NCO(_step)  (_q->nco);
    }

    // apply AWGN if enabled (same level and circular Gaussian distribution)
    if (_q->enabled_awgn) {
        float ng_re = fb_randn(&_q->fading_rng);
        float ng_im = fb_randn(&_q->fading_rng);
        r *= _q->gamma;
        r += _q->nstd * ( ng_re + _Complex_I*ng_im ) * M_SQRT1_2;
    }

    // set output value
    *_y = r;
    return LIQUID_OK;
}

// apply channel impairments on single input sample
//  _q      : channel object
//  _x      : input array [size: _n x 1]
//  _n      : input array length
//  _y      : output array [size: _n x 1]
int CHANNEL(_execute_block)(CHANNEL()    _q,
                            TI *         _x,
                            unsigned int _n,
                            TO *         _y)
{
    // apply channel effects on each input sample
    // TODO: apply in blocks
    unsigned int i;
    for (i=0; i<_n; i++)
        CHANNEL(_execute)(_q, _x[i], &_y[i]);
    return LIQUID_OK;
}

