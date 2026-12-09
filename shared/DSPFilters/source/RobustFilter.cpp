/*******************************************************************************

"A Collection of Useful C++ Classes for Digital Signal Processing"
 By Vinnie Falco

Official project location:
https://github.com/vinniefalco/DSPFilters

--------------------------------------------------------------------------------

License: MIT License (http://www.opensource.org/licenses/mit-license.php)
Copyright (c) 2009 by Vinnie Falco

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

*******************************************************************************/

#include "DspFilters/Common.h"
#include "DspFilters/RobustFilter.h"

namespace Dsp {

// Normalized-cutoff engine boundaries, kept as extern constants so the choice
// is documented and tunable in one place. The fast factored Direct Form II is
// exact enough for audio-range cutoffs; smaller cutoffs move to increment
// engines, with the full double-double path reserved for the most extreme
// de-trending ratios. High pass needs the double-double path sooner because
// its (1-z^-1)^2 numerator cancels aggressively at low cutoffs.
const double robustFastCutoffLp = 3.0e-5;
const double robustFastCutoffHp = 3.0e-5;
const double robustDDCutoffLp   = 1.0e-5;
const double robustDDCutoffHp   = 2.5e-5;

int robustDesign (const LayoutBase& analog,
                  double fn,
                  bool highPass,
                  bool highQ,
                  double referenceGain,
                  RobustStage* stages,
                  RobustIncrement* inc,
                  int maxStages,
                  int& numStages)
{
  const double q = std::tan (doublePi * fn);
  const double q2 = q * q;
  const int numPoles = analog.getNumPoles ();
  const int pairs = numPoles / 2;

  int count = 0;

  for (int i = 0; i < pairs; ++i)
  {
    const PoleZeroPair& pz = analog[i];
    const double alpha = pz.poles.first.real ();
    const double beta  = pz.poles.first.imag ();
    const double g = alpha * alpha + beta * beta;

    const double d0 = 1.0 - 2.0 * alpha * q + g * q2;

    // Small feedback corrections, computed without any near-equal subtraction.
    // LP and HP share the same poles and hence the same denominator.
    const double delta = 4.0 * q * (g * q - alpha) / d0; // 2 + a1
    const double gamma = -4.0 * alpha * q / d0;          // 1 - a2
    const double a1 = delta - 2.0;
    const double a2 = 1.0 - gamma;

    double K;
    if (!highPass)
    {
      // Numerator K(1+z^-1)^2 with the section DC gain made exactly 1.
      // D0 = 1+a1+a2 = 4 g q^2 / d0 analytically; use the closed form to
      // avoid the O(q^2) cancellation in (delta - gamma).
      K = g * q2 / d0;            // 0.25 * D0
    }
    else
    {
      // Numerator K(1-z^-1)^2; normalized to unit passband gain below.
      K = q2 / d0;
    }

    RobustStage& st = stages[count];
    RobustIncrement& zi = inc[count];
    ++count;
    const double sign = highPass ? -1.0 : 1.0;
    st.a1 = a1;
    st.a2 = a2;
    st.b0 = K;
    st.b1 = sign * 2.0 * K;
    st.b2 = K;
    zi.K = K;
    zi.delta = delta;
    zi.gamma = gamma;
    zi.sign = sign;
    zi.single = false;
  }

  if (numPoles & 1)
  {
    const PoleZeroPair& pz = analog[pairs];
    const double alpha = pz.poles.first.real ();
    const double den = 1.0 - alpha * q;
    const double d = -2.0 * alpha * q / den;   // 1 + a1
    const double a1 = d - 1.0;

    double K;
    if (!highPass)
      K = 0.5 * d;                 // K(1+z^-1), section DC gain exactly 1
    else
      K = 1.0 / den;               // K(1-z^-1), Nyquist gain exactly 1

    RobustStage& st = stages[count];
    RobustIncrement& zi = inc[count];
    ++count;
    const double sign = highPass ? -1.0 : 1.0;
    st.a1 = a1;
    st.a2 = 0.0;
    st.b0 = K;
    st.b1 = sign * K;
    st.b2 = 0.0;
    zi.K = K;
    zi.delta = d;
    zi.gamma = 0.0;
    zi.sign = sign;
    zi.single = true;
  }

  numStages = count;
  assert (numStages <= maxStages);

  // Passband normalization.
  //  Low pass: every section was built with exact unit DC gain, so the
  //  reference gain (1 for Butterworth, ripple attenuation for even-order
  //  Chebyshev I) scales the first numerator directly.
  //  High pass: evaluate the actual product of the section gains at Nyquist
  //  (z = -1) from the generated coefficients, then normalize to the reference
  //  gain. Computing it numerically avoids fragile closed-form assumptions
  //  about the per-section numerator/denominator ratio.
  double scale = referenceGain;
  if (highPass)
  {
    double nyquistGain = 1.0;
    for (int i = 0; i < numStages; ++i)
    {
      const RobustStage& c = stages[i];
      const double num = c.b0 - c.b1 + c.b2;     // H(z) numerator at z = -1
      const double den = 1.0 - c.a1 + c.a2;      // denominator at z = -1
      nyquistGain *= num / den;
    }
    scale = referenceGain / nyquistGain;
  }
  RobustStage& first = stages[0];
  RobustIncrement& firstInc = inc[0];
  first.b0 *= scale;
  first.b1 *= scale;
  first.b2 *= scale;
  firstInc.K *= scale;

  // Higher-order filters lose more accuracy in plain double DF2 for a given
  // normalized cutoff, so the fast-path boundary scales up with the order.
  // The factor is ~1 at order 8 and ~4 at order 16, which keeps the audio
  // benchmark filters (orders 10-14 at fn ~ 4e-5..4e-4) on the fast path while
  // moving small-cutoff, high-order de-trending filters to the robust engines.
  const double orderFactor = (numPoles / 8.0) * (numPoles / 8.0);
  // Chebyshev poles have a higher Q than Butterworth, so they require the
  // robust engines at somewhat larger normalized cutoffs.
  const double qFactor = highQ ? 4.0 : 1.0;
  const double fastCutoff =
      (highPass ? robustFastCutoffHp : robustFastCutoffLp) * orderFactor * qFactor;
  const double ddCutoff =
      (highPass ? robustDDCutoffHp : robustDDCutoffLp) * orderFactor * qFactor;
  if (fn >= fastCutoff)
    return robustModeFastDF2;
  if (fn >= ddCutoff)
    return robustModeIncrement;
  return robustModeIncrementDD;
}
complex_t RobustCascade::response (double normalizedFrequency) const
{
  const double w = 2.0 * doublePi * normalizedFrequency;
  const complex_t z1 = std::polar (1.0, -w);
  const complex_t z2 = z1 * z1;
  complex_t h (1.0);
  for (int i = 0; i < m_numStages; ++i)
  {
    const RobustStage& c = m_stages[i];
    complex_t num, den;
    if (c.b2 == 0.0)
    {
      num = c.b0 + c.b1 * z1;
      den = 1.0 + c.a1 * z1;
    }
    else
    {
      num = c.b0 + c.b1 * z1 + c.b2 * z2;
      den = 1.0 + c.a1 * z1 + c.a2 * z2;
    }
    h *= num / den;
  }
  return h;
}

std::vector<PoleZeroPair> RobustCascade::getPoleZeros () const
{
  std::vector<PoleZeroPair> vpz;
  vpz.reserve (m_numStages);
  for (int i = 0; i < m_numStages; ++i)
  {
    const RobustStage& c = m_stages[i];
    const RobustIncrement& z = m_inc[i];
    if (z.single)
    {
      const complex_t pole (-c.a1, 0.0);
      const complex_t zero (-z.sign, 0.0);
      vpz.push_back (PoleZeroPair (pole, zero));
    }
    else
    {
      // Roots of 1 + a1 z^-1 + a2 z^-2.
      const complex_t disc = std::sqrt (complex_t (c.a1 * c.a1 - 4.0 * c.a2, 0.0));
      const complex_t p1 = (-c.a1 + disc) / 2.0;
      const complex_t p2 = (-c.a1 - disc) / 2.0;
      const complex_t z1 (-z.sign, 0.0);
      const complex_t z2 (-z.sign, 0.0);
      vpz.push_back (PoleZeroPair (p1, z1, p2, z2));
    }
  }
  return vpz;
}

}
