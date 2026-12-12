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
// tvmpch : finite impulse response (FIR) filter
//

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "fading_util.h"

// tvmpch object structure
struct TVMPCH(_s) {
    TC * h;             // filter coefficients array [size; h_len x 1]
                        // h[h_len-1] is the constant direct (zero-delay) tap;
                        // h[0..h_len-2] are the time-varying scattering taps
    unsigned int h_len; // filter length

    TC * z;             // delay line with the same layout as the legacy window
                        // read pointer: z[h_len-1] is the newest sample

    //
    float std;         // configured per-tap standard deviation
    float tau;         // configured normalized coherence time
    float rho;         // AR(1) coefficient between successive taps (1 - tau)
    float innov;       // innovation scale: std*sqrt(1-rho^2)
    fb_rng_t rng;      // fast normal RNG state
};

// create time-varying multi-path channel emulator object
//  _n      :   number of coefficients, _n > 0
//  _std    :   standard deviation of each scattering coefficient
//  _tau    :   normalized coherence time in [0,1]; 0 means the channel is
//              frozen for the whole burst
//
// Each scattering tap is a stationary circular complex Gaussian AR(1) process
//     h_i[n] = rho*h_i[n-1] + _std*sqrt(1-rho^2)*e_i[n],  rho = 1 - _tau,
// with e_i[n] circular standard normal (E|e|^2 = 1).  Hence E|h_i|^2 =
// _std^2 exactly for every _tau, the tap amplitude is Rayleigh distributed,
// and the adjacent-sample coefficient correlation is rho -- the same pole as
// the original recursion.  Taps are drawn from the stationary distribution at
// creation, so the statistics are valid from the first sample of each burst.
// For _tau == 0 the innovation scale vanishes and every tap is held fixed
// (a fresh frozen Rayleigh realization per burst); the direct tap stays 1.
TVMPCH() TVMPCH(_create)(unsigned int _n,
                         float        _std,
                         float        _tau)
{
    // validate input
    if (_n < 1)
        return liquid_error_config("tvmpch_%s_create(), filter length must be greater than one", EXTENSION_FULL);
    if (_std < 0.0f)
        return liquid_error_config("tvmpch_%s_create(), standard deviation must be positive", EXTENSION_FULL);
    if (_tau < 0.0f || _tau > 1.0f)
        return liquid_error_config("tvmpch_%s_create(), coherence time must be in [0,1]", EXTENSION_FULL);

    // create filter object and initialize
    TVMPCH() q = (TVMPCH()) malloc(sizeof(struct TVMPCH(_s)));
    q->h_len = _n;

    // one allocation holds the coefficient array followed by the delay line
    TC * block = (TC*) malloc(2 * (q->h_len) * sizeof(TC));
    q->h = block;
    q->z = block + q->h_len;
    memset(q->z, 0, q->h_len * sizeof(TC));

    q->std   = _std;
    q->tau   = _tau;
    q->rho   = 1.0f - _tau;
    // stable form of sqrt(1-rho^2) = sqrt(2*_tau - _tau^2); zero at _tau=0
    q->innov = _std * sqrtf(2.0f*_tau - _tau*_tau);

    fb_rng_seed(&q->rng, fb_rng_fresh_seed());

    // direct (zero-delay) path: constant unit gain, never updated
    q->h[q->h_len-1] = 1.0f;

    // scattering paths: initialize from the stationary Rayleigh distribution
    unsigned int i;
    for (i=0; i<q->h_len-1; i++)
        q->h[i] = _std * fb_crandn(&q->rng);

    // reset filter state (clear delay buffer)
    TVMPCH(_reset)(q);

    //
    return q;
}

// copy object
TVMPCH() TVMPCH(_copy)(TVMPCH() q_orig)
{
    // validate input
    if (q_orig == NULL)
        return liquid_error_config("tvmpch_%s_copy(), object cannot be NULL", EXTENSION_FULL);

    // create filter object and copy base parameters
    TVMPCH() q_copy = (TVMPCH()) malloc(sizeof(struct TVMPCH(_s)));
    memmove(q_copy, q_orig, sizeof(struct TVMPCH(_s)));

    // copy coefficient and delay-line arrays (single combined allocation)
    TC * block = (TC*) malloc(2 * q_copy->h_len * sizeof(TC));
    q_copy->h = block;
    q_copy->z = block + q_copy->h_len;
    memmove(q_copy->h, q_orig->h, q_copy->h_len*sizeof(TC));
    memmove(q_copy->z, q_orig->z, q_copy->h_len*sizeof(TC));

    return q_copy;
}

// destroy tvmpch object
int TVMPCH(_destroy)(TVMPCH() _q)
{
    free(_q->h);   // combined h[] + z[] allocation
    free(_q);
    return LIQUID_OK;
}

// reset internal state of filter object
int TVMPCH(_reset)(TVMPCH() _q)
{
    // clear delay line; coefficient trajectory is preserved
    memset(_q->z, 0, _q->h_len*sizeof(TC));
    return LIQUID_OK;
}

// print filter object internals (taps, buffer)
int TVMPCH(_print)(TVMPCH() _q)
{
    printf("tvmpch_%s:\n", EXTENSION_FULL);
    unsigned int i;
    unsigned int n = _q->h_len;
    for (i=0; i<n; i++) {
        printf("  h(%3u) = ", i+1);
        PRINTVAL_TC(_q->h[n-i-1],%12.8f);
        printf(";\n");
    }
    return LIQUID_OK;
}

// push sample into filter object's internal buffer
//  _q      :   filter object
//  _x      :   input sample
int TVMPCH(_push)(TVMPCH() _q,
                  TI       _x)
{
    // update scattering tap coefficients with the stationary AR(1) recursion.
    // The direct tap h[h_len-1] is intentionally left constant.
    unsigned int i;
    for (i=0; i<_q->h_len-1; i++) {
        float complex e = fb_crandn(&_q->rng);
        _q->h[i] = _q->rho * _q->h[i] + _q->innov * e;
    }

    // shift the delay line so that z[0] is the oldest sample and z[h_len-1]
    // is the newest (matching the ordering of the former window read pointer)
    for (i=0; i<_q->h_len-1; i++)
        _q->z[i] = _q->z[i+1];
    _q->z[_q->h_len-1] = _x;

    return LIQUID_OK;
}

// compute output sample (dot product between internal
// filter coefficients and internal buffer)
//  _q      :   filter object
//  _y      :   output sample pointer
int TVMPCH(_execute)(TVMPCH() _q,
                     TO *     _y)
{
    // execute dot product
    TO r = 0;
    unsigned int i;
    for (i=0; i<_q->h_len; i++)
        r += _q->h[i] * _q->z[i];

    *_y = r;
    return LIQUID_OK;
}

// run on single sample
int TVMPCH(_execute_one)(TVMPCH() _q,
                         TI       _x,
                         TO *     _y)
{
    TVMPCH(_push)(_q, _x);
    return TVMPCH(_execute)(_q, _y);
}

// execute the filter on a block of input samples; the
// input and output buffers may be the same
//  _q      : filter object
//  _x      : pointer to input array [size: _n x 1]
//  _n      : number of input, output samples
//  _y      : pointer to output array [size: _n x 1]
int TVMPCH(_execute_block)(TVMPCH()     _q,
                           TI *         _x,
                           unsigned int _n,
                           TO *         _y)
{
    unsigned int i;
    for (i=0; i<_n; i++) {
        // push sample into filter
        TVMPCH(_push)(_q, _x[i]);

        // compute output sample
        TVMPCH(_execute)(_q, &_y[i]);
    }
    return LIQUID_OK;
}

#if 0
// get filter length
unsigned int TVMPCH(_get_length)(TVMPCH() _q)
{
    return _q->h_len;
}

// compute complex frequency response
//  _q      :   filter object
//  _fc     :   frequency
//  _H      :   output frequency response
int TVMPCH(_freqresponse)(TVMPCH()        _q,
                          float           _fc,
                          float complex * _H)
{
    unsigned int i;
    float complex H = 0.0f;

    // compute dot product between coefficients and exp{ 2 pi fc {0..n-1} }
    for (i=0; i<_q->h_len; i++)
        H += _q->h[i] * cexpf(_Complex_I*2*M_PI*_fc*i);

    // apply scaling
    H *= _q->scale;

    // set return value
    *_H = H;
    return LIQUID_OK;
}


// compute group delay in samples
//  _q      :   filter object
//  _fc     :   frequency
float TVMPCH(_groupdelay)(TVMPCH() _q,
                          float    _fc)
{
    // copy coefficients to be in correct order
    float h[_q->h_len];
    unsigned int i;
    unsigned int n = _q->h_len;
    for (i=0; i<n; i++)
        h[i] = crealf(_q->h[n-i-1]);

    return fir_group_delay(h, n, _fc);
}
#endif
