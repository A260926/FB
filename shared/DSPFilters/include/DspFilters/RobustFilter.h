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

#ifndef DSPFILTERS_ROBUSTFILTER_H
#define DSPFILTERS_ROBUSTFILTER_H

#include "DspFilters/Common.h"
#include "DspFilters/MathSupplement.h"
#include "DspFilters/PoleFilter.h"

namespace Dsp {

// Force inlining of the hot block kernels so they collapse into the channel
// processing loop exactly like the legacy Cascade Direct Form path.
#if defined(__GNUC__) || defined(__clang__)
#  define DSP_ROBUST_INLINE inline __attribute__ ((always_inline))
#  define DSP_LIKELY(x) __builtin_expect (!!(x), 1)
#else
#  define DSP_ROBUST_INLINE inline
#  define DSP_LIKELY(x) (x)
#endif

/*
 * Well-conditioned realization for Butterworth and Chebyshev type I low/high
 * pass filters whose normalized cutoff is tiny (de-trending / DC removal
 * channels, fc/fs down to ~1e-6 and below).
 *
 * Two problems of the generic pole/zero -> biquad -> Direct Form route are
 * avoided:
 *
 *  1. Coefficient generation.  The digital pole z = (1+q s)/(1-q s) sits a
 *     hair inside z = +/-1, so rebuilding a1 ~= -2 and a2 ~= 1 from that pole
 *     destroys the small correction terms.  Sections are instead built with
 *     closed-form factored formulas that never subtract nearly equal numbers,
 *     storing the small corrections directly as delta = 2+a1, gamma = 1-a2.
 *
 *  2. Runtime round-off.  Three engines are selected from the normalized
 *     cutoff:
 *       - fast Direct Form II for ordinary audio-range cutoffs (hot path,
 *         same arithmetic cost as the legacy realization);
 *       - a plain double backward-difference (increment) realization for the
 *         middle band, where a constant input produces zero differences and
 *         therefore no per-sample integrator drift;
 *       - a full double-double increment realization for the most extreme
 *         de-trending ratios, where every delay element keeps its low-order
 *         half so both the high-pass transient and the long-run settled floor
 *         stay below 1e-9 after hundreds of millions of samples.
 *
 * The fast numerator coefficients are exactly (K, +/-2K, K), which also lets
 * the increment engines evaluate the numerator sum from signal differences.
 */

// Switch the runtime engine based on the normalized cutoff frequency. Separate
// boundaries for low and high pass; see RobustFilter.cpp for the rationale.
extern const double robustFastCutoffLp;
extern const double robustFastCutoffHp;
extern const double robustDDCutoffLp;
extern const double robustDDCutoffHp;

enum RobustMode
{
  robustModeFastDF2 = 0,
  robustModeIncrement = 1,
  robustModeIncrementDD = 2
};

// One second-order section (or a single pole).  Holds both the fast Direct
// Form II coefficients and the small-correction increment coefficients.
// Fast-path coefficients (a0 normalized to 1). Exactly five doubles, matching
// the legacy Biquad working set so the hot loop streams them densely; the
// single/sign flags live in a separate array that the fast kernel never reads.
struct RobustStage
{
  double b0;
  double b1;
  double b2;
  double a1;
  double a2;
};

// Per-section flags and small corrections, used only by the increment engines.
struct RobustIncrement
{
  double K;          // factored numerator gain
  double delta;      // 2 + a1  (single pole: 1 + a1)
  double gamma;      // 1 - a2  (biquad only)
  double sign;       // numerator middle sign: +1 low pass, -1 high pass
  bool single;       // true = first-order section
};

// Double-double pair: value == hi + lo with |lo| ~ eps*|hi|.
struct DoubleDouble
{
  double hi;
  double lo;
};

inline DoubleDouble ddMake (double hi, double lo = 0.0)
{
  DoubleDouble r; r.hi = hi; r.lo = lo; return r;
}

inline DoubleDouble ddAdd (DoubleDouble a, DoubleDouble b)
{
  double s = a.hi + b.hi;
  double bb = std::fabs (a.hi) > std::fabs (b.hi)
              ? (a.hi - s) + b.hi
              : (b.hi - s) + a.hi;
  double e = bb + a.lo + b.lo;
  double r = s + e;
  DoubleDouble out; out.hi = r; out.lo = e - (r - s); return out;
}

inline DoubleDouble ddMul (double a, DoubleDouble b)
{
  double p = a * b.hi;
  double e = std::fma (a, b.hi, -p) + a * b.lo;
  double r = p + e;
  DoubleDouble out; out.hi = r; out.lo = e - (r - p); return out;
}

inline DoubleDouble ddSub (DoubleDouble a, DoubleDouble b)
{
  return ddAdd (a, ddMake (-b.hi, -b.lo));
}

// The two delay elements of a Direct Form II section, kept adjacent so the
// hot loop loads them with a single load-pair.
struct RobustFastPair
{
  double v1;
  double v2;
};

// Compact state for the fast Direct Form II engine. Array-of-structs matches
// the legacy DirectFormII layout and its cache footprint exactly.
template <int MaxStages>
struct RobustFastState
{
  RobustFastState () { reset (); }
  void reset ()
  {
    for (int i = 0; i < MaxStages; ++i) { sec[i].v1 = 0.0; sec[i].v2 = 0.0; }
  }
  RobustFastPair sec[MaxStages];
};

// State for the two increment engines (structure-of-arrays).
template <int MaxStages>
struct RobustIncrementState
{
  RobustIncrementState () { reset (); }
  void reset ()
  {
    for (int i = 0; i < MaxStages; ++i)
    {
      x1[i] = dx1[i] = dx2[i] = y1[i] = dy1[i] = dy2[i] = 0.0;
      dy1Hi[i] = dy1Lo[i] = 0.0;
    }
  }

  // plain increment
  double x1[MaxStages];
  double dx1[MaxStages];
  double dx2[MaxStages];
  double y1[MaxStages];
  double dy1[MaxStages];
  double dy2[MaxStages];

  // double-double increment (dy1 pair replaces dy1; dy2 stays double)
  double dy1Hi[MaxStages];
  double dy1Lo[MaxStages];
};

// Full double-double increment state. Every delay element keeps its low-order
// half; this is what pushes the high-pass transient (and the long-run DC
// floor of the most extreme cutoffs) below 1e-9. Used only below robustDDCutoff.
template <int MaxStages>
struct RobustDDState
{
  RobustDDState () { reset (); }
  void reset ()
  {
    for (int i = 0; i < MaxStages; ++i)
      for (int j = 0; j < 6; ++j) cell[i][j] = ddMake (0.0);
  }
  // per section: x1, dx1, dx2, y1, dy1, dy2
  DoubleDouble cell[MaxStages][6];
};

// Build the factored sections directly from the analog pole layout.
// Returns the selected runtime mode.  Fast-path coefficients go into
// stages[], increment-only coefficients into inc[].
int robustDesign (const LayoutBase& analog,
                  double normalizedCutoff,
                  bool highPass,
                  bool highQ,
                  double referenceGain,
                  RobustStage* stages,
                  RobustIncrement* inc,
                  int maxStages,
                  int& numStages);

// Non-template cascade holding the designed stages.
class RobustCascade
{
public:
  RobustCascade () : m_numStages (0), m_mode (robustModeFastDF2) { }

  int getNumStages () const { return m_numStages; }
  RobustMode getMode () const { return static_cast<RobustMode> (m_mode); }

  // Standard-coefficient view of one section, matching the legacy
  // Cascade::operator[] used for coefficient introspection.
  struct StageView
  {
    const RobustStage& s;
    double getA0 () const { return 1.0; }
    double getA1 () const { return s.a1; }
    double getA2 () const { return s.a2; }
    double getB0 () const { return s.b0; }
    double getB1 () const { return s.b1; }
    double getB2 () const { return s.b2; }
  };

  StageView operator[] (int index) const
  {
    assert (index >= 0 && index < m_numStages);
    return StageView { m_stages[index] };
  }

  complex_t response (double normalizedFrequency) const;
  std::vector<PoleZeroPair> getPoleZeros () const;

  // One sample through every section, dispatching on the setup-time mode.
  template <int MaxStages>
  inline double processOne (double in,
                            RobustFastState<MaxStages>& fs,
                            RobustIncrementState<MaxStages>& is,
                            RobustDDState<MaxStages>& ds) const
  {
    double y = in;
    if (m_mode == robustModeFastDF2)
    {
      for (int i = 0; i < m_numStages; ++i)
        y = processFast (m_stages[i], fs.sec[i], y);
    }
    else if (m_mode == robustModeIncrement)
    {
      for (int i = 0; i < m_numStages; ++i)
        y = processIncrement (m_stages[i], m_inc[i], is, i, y);
    }
    else
    {
      for (int i = 0; i < m_numStages; ++i)
        y = processIncrementDD (m_stages[i], m_inc[i], ds, i, y);
    }
    return y;
  }

  // Three compact block kernels, one per mode. Kept separate so each is a
  // single tight loop and therefore inlined into the channel driver.
  template <int MaxStages, typename Sample>
  DSP_ROBUST_INLINE void processFastBlock (int numSamples, Sample* dest,
                         RobustFastState<MaxStages>& s) const
  {
    while (--numSamples >= 0)
    {
      double y = static_cast<double> (*dest);
      for (int i = 0; i < m_numStages; ++i)
        y = processFast (m_stages[i], s.sec[i], y);
      *dest++ = static_cast<Sample> (y);
    }
  }

  template <int MaxStages, typename Sample>
  DSP_ROBUST_INLINE void processIncrementBlock (int numSamples, Sample* dest,
                              RobustIncrementState<MaxStages>& s) const
  {
    while (--numSamples >= 0)
    {
      double y = static_cast<double> (*dest);
      for (int i = 0; i < m_numStages; ++i)
        y = processIncrement (m_stages[i], m_inc[i], s, i, y);
      *dest++ = static_cast<Sample> (y);
    }
  }

  template <int MaxStages, typename Sample>
  DSP_ROBUST_INLINE void processIncrementDDBlock (int numSamples, Sample* dest,
                                RobustDDState<MaxStages>& s) const
  {
    while (--numSamples >= 0)
    {
      double y = static_cast<double> (*dest);
      for (int i = 0; i < m_numStages; ++i)
        y = processIncrementDD (m_stages[i], m_inc[i], s, i, y);
      *dest++ = static_cast<Sample> (y);
    }
  }

private:
  // Uniform Direct Form II. A first-order section is stored with a2=b2=0, so
  // the same branch-free formula handles both; this keeps the per-section loop
  // identical to the legacy Cascade hot path (no inner conditional).
  static inline double processFast (const RobustStage& c,
                                    RobustFastPair& p, double x)
  {
    double w = x - c.a1 * p.v1 - c.a2 * p.v2;
    double o = c.b0 * w + c.b1 * p.v1 + c.b2 * p.v2;
    p.v2 = p.v1;
    p.v1 = w;
    return o;
  }

  template <int MaxStages>
  static inline double processIncrement (const RobustStage& c,
                                         const RobustIncrement& z,
                                         RobustIncrementState<MaxStages>& s,
                                         int i, double x)
  {
    if (z.single)
    {
      double dx = x - s.x1[i];
      // dy = K*(dx + sign*dx1) + dy1 - delta*dy1
      double dy = z.K * (dx + z.sign * s.dx1[i])
                + s.dy1[i] - z.delta * s.dy1[i];
      double o = s.y1[i] + dy;
      s.dx1[i] = dx; s.dy1[i] = dy; s.x1[i] = x; s.y1[i] = o;
      return o;
    }
    double dx = x - s.x1[i];
    double num = z.K * (dx + (z.sign * 2.0) * s.dx1[i] + s.dx2[i]);
    // dy = num + dy1 + (dy1-dy2) - delta*dy1 + gamma*dy2
    double dy = num + s.dy1[i] + (s.dy1[i] - s.dy2[i])
              - z.delta * s.dy1[i] + z.gamma * s.dy2[i];
    double o = s.y1[i] + dy;
    s.dx2[i] = s.dx1[i]; s.dx1[i] = dx;
    s.dy2[i] = s.dy1[i]; s.dy1[i] = dy;
    s.x1[i] = x; s.y1[i] = o;
    return o;
  }

  // Full double-double increment kernel. Every difference and every feedback
  // accumulation retains its low-order half, so both the high-pass transient
  // and the long-run settled floor stay well below 1e-9.
  template <int MaxStages>
  static inline double processIncrementDD (const RobustStage& c,
                                           const RobustIncrement& z,
                                           RobustDDState<MaxStages>& s,
                                           int i, double x)
  {
    enum { X1=0, DX1=1, DX2=2, Y1=3, DY1=4, DY2=5 };
    DoubleDouble* q = s.cell[i];
    const DoubleDouble xdd = ddMake (x);
    const DoubleDouble dx = ddSub (xdd, q[X1]);
    DoubleDouble dy;
    if (z.single)
    {
      // num = K*(dx + sign*dx1)
      const DoubleDouble num = ddMul (z.K,
          ddAdd (dx, ddMul (z.sign, q[DX1])));
      // dy = num + dy1 - delta*dy1
      dy = ddAdd (num, ddSub (q[DY1], ddMul (z.delta, q[DY1])));
    }
    else
    {
      // num = K*(dx + sign*2*dx1 + dx2)
      const DoubleDouble inner = ddAdd (ddAdd (dx, q[DX2]),
                                        ddMul (z.sign * 2.0, q[DX1]));
      const DoubleDouble num = ddMul (z.K, inner);
      // dy = num + dy1 + (dy1-dy2) - delta*dy1 + gamma*dy2
      dy = ddAdd (num, q[DY1]);
      dy = ddAdd (dy, ddSub (q[DY1], q[DY2]));
      dy = ddSub (dy, ddMul (z.delta, q[DY1]));
      dy = ddAdd (dy, ddMul (z.gamma, q[DY2]));
    }
    const DoubleDouble o = ddAdd (q[Y1], dy);
    q[DX2] = q[DX1]; q[DX1] = dx;
    q[DY2] = q[DY1]; q[DY1] = dy;
    q[X1] = xdd;      q[Y1] = o;
    return o.hi;
  }

protected:
  RobustStage m_stages[16];
  RobustIncrement m_inc[16];
  int m_numStages;
  int m_mode;
};

// State used by SimpleFilter / FilterDesign.  The StateType template parameter
// is accepted for source compatibility but the well-conditioned engine is
// always used internally.
template <int MaxStages>
class RobustState
{
public:
  RobustState () : m_inc (0), m_dd (0) { }

  ~RobustState () { delete m_inc; delete m_dd; }

  void reset ()
  {
    m_fast.reset ();
    if (m_inc) m_inc->reset ();
    if (m_dd) m_dd->reset ();
  }

  // Single-sample entry, retained for source compatibility.
  template <typename Sample>
  inline Sample process (const Sample in, const RobustCascade& cascade)
  {
    return static_cast<Sample> (
      cascade.processOne (static_cast<double> (in), m_fast,
                          ensureIncrement (), ensureDD ()));
  }

  RobustFastState<MaxStages>& fast () { return m_fast; }

  // Pre-allocate off the hot path, then return with no per-sample null check.
  RobustIncrementState<MaxStages>& prepareIncrement ()
  {
    if (!m_inc) m_inc = new RobustIncrementState<MaxStages> ();
    return *m_inc;
  }
  RobustDDState<MaxStages>& prepareDD ()
  {
    if (!m_dd) m_dd = new RobustDDState<MaxStages> ();
    return *m_dd;
  }

private:
  RobustIncrementState<MaxStages>& ensureIncrement ()
  {
    if (!m_inc) m_inc = new RobustIncrementState<MaxStages> ();
    return *m_inc;
  }
  RobustDDState<MaxStages>& ensureDD ()
  {
    if (!m_dd) m_dd = new RobustDDState<MaxStages> ();
    return *m_dd;
  }

  RobustFastState<MaxStages> m_fast;
  RobustIncrementState<MaxStages>* m_inc;
  RobustDDState<MaxStages>* m_dd;
};

/*
 * Replacement engine for the Butterworth and Chebyshev I low/high pass
 * designs.  It owns the analog prototype directly (so the pole math and ripple
 * handling are unchanged) but bypasses the lossy s-plane transform and the
 * generic Cascade coefficient path.  It does not inherit Cascade, avoiding any
 * ambiguity with the conventional processing route.
 */
template <class AnalogPrototype, int MaxOrder, bool IsHighPass, bool IsHighQ = false>
class RobustPoleFilter : public RobustCascade
{
public:
  enum { MaxStages = (MaxOrder + 1) / 2 };

  template <class StateType = DirectFormII>
  class State : public RobustState <MaxStages>
  {
  };

  RobustPoleFilter ()
  {
    m_analogProto.setStorage (m_analogStorage);
  }

  // Block processing entry point expected by ChannelsState. The mode is
  // resolved once per block; the audio-range fast kernel is the straight-line
  // hot path, and the rare increment kernels are outlined as cold branches.
  template <class StateType, typename Sample>
  DSP_ROBUST_INLINE void process (int numSamples, Sample* dest, StateType& state) const
  {
    if (DSP_LIKELY (RobustCascade::m_mode == robustModeFastDF2))
    {
      RobustCascade::processFastBlock (numSamples, dest, state.fast ());
      return;
    }
    RobustIncrementState<MaxStages>& inc = state.prepareIncrement ();
    if (RobustCascade::m_mode == robustModeIncrement)
      RobustCascade::processIncrementBlock (numSamples, dest, inc);
    else
      RobustCascade::processIncrementDDBlock (numSamples, dest, state.prepareDD ());
  }

  // Introspection used by the GUI Design layer.
  complex_t response (double normalizedFrequency) const
  {
    return RobustCascade::response (normalizedFrequency);
  }

  std::vector<PoleZeroPair> getPoleZeros () const
  {
    return RobustCascade::getPoleZeros ();
  }

protected:
  // Runs the analog prototype design and builds the well-conditioned digital
  // sections.  The unit passband gain (1 for Butterworth, ripple attenuation
  // for even-order Chebyshev I) is read from the prototype.
  void buildRobust (int order,
                    double sampleRate,
                    double cutoffFrequency)
  {
    const double fn = cutoffFrequency / sampleRate;
    const double referenceGain = m_analogProto.getNormalGain ();
    int numStages = 0;
    int mode = robustDesign (m_analogProto, fn, IsHighPass, IsHighQ,
                             referenceGain, RobustCascade::m_stages,
                             RobustCascade::m_inc,
                             MaxStages, numStages);
    RobustCascade::m_numStages = numStages;
    RobustCascade::m_mode = mode;
  }

  AnalogPrototype m_analogProto;

private:
  Layout <MaxOrder> m_analogStorage;
  Layout <MaxOrder> m_digitalStorage;
};

}

#endif
