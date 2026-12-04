/* Curve-driven Crunch path: absolute-frame drive/fuzz curves integrated into
   the existing CrunchDouble state chain (2x FIR, cut, ADAA gain, tone,
   output highpass).  See task_support/contract.md and
   include/signalsmith-basics/curve-crunch.h. */
#include "signalsmith-basics/curve-crunch.h"

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace signalsmith { namespace basics {

namespace {

bool validCurvePoints(const std::vector<CrunchCurvePoint> &points, bool isDrive) {
	if (points.empty()) return false;
	for (std::size_t i = 0; i < points.size(); ++i) {
		double value = points[i].value;
		if (!std::isfinite(value)) return false;
		if (isDrive) {
			// Drive is strictly positive.
			if (!(value > 0.0)) return false;
		} else {
			// Fuzz lives in [0, 1].
			if (value < 0.0 || value > 1.0) return false;
		}
		// Frames must be strictly increasing (a single point is fine).
		if (i > 0 && points[i].frame <= points[i - 1].frame) return false;
	}
	return true;
}

/* Mean gain on one side of a sign discontinuity, with sign sigma fixed for
   the whole unit parameter segment:
     x(t) = xa + d*t,  k(t) = ka + dk*t,  t in [0,1]
     G(x,k) = (1 + sigma*k - k^2)/sqrt(1 + x^2).
   Returns integral_0^1 G(x(t), k(t)) dt using closed-form antiderivatives
   (no fixed-subdivision or per-sample quadrature).

   For |d| below the switch threshold the denominator is expanded as a
   Taylor series in d about xa and integrated term by term against the
   quadratic numerator.  The Taylor coefficients C_m of
   (1+y^2)^(-1/2) at y=xa obey the stable recurrence derived from
   (1+y^2)g'(y) + y*g(y) = 0, so x0 == x1 and 1e-12-scale endpoint
   separations stay accurate in double.  Larger |d| use the direct
   x-substitution antiderivative, where the endpoint difference is
   well conditioned. */
double segmentMeanGain(double xa, double ka, double xb, double kb, int sigma) {
	const double d = xb - xa;
	const double dk = kb - ka;

	// Numerator N(t) = n0 + n1*t + n2*t^2.
	const double n0 = 1.0 + static_cast<double>(sigma)*ka - ka*ka;
	const double n1 = dk*(static_cast<double>(sigma) - 2.0*ka);
	const double n2 = -dk*dk;

	if (std::fabs(d) < 0.2) {
		const double r2 = 1.0 + xa*xa;
		double cPrev = 0.0;        // C_{m-1}
		double cCur = 1.0/std::sqrt(r2); // C_0
		double dPow = 1.0;         // d^m
		double sum = 0.0;
		for (int m = 0; m < 24; ++m) {
			const double mIntegral = n0/static_cast<double>(m + 1)
			                        + n1/static_cast<double>(m + 2)
			                        + n2/static_cast<double>(m + 3);
			sum += dPow*cCur*mIntegral;
			// C_{m+1} = -(xa*(2m+1)*C_m + m*C_{m-1}) / (r2*(m+1))
			const double cNext = -(xa*(2.0*m + 1.0)*cCur + static_cast<double>(m)*cPrev)
			                    /(r2*static_cast<double>(m + 1));
			cPrev = cCur;
			cCur = cNext;
			dPow *= d;
		}
		return sum;
	}

	// x-substitution: k(x) = alpha + beta*x with beta = dk/d.  Then
	// N(x) = m0 + m1*x + m2*x^2 and
	//   integral N(x)/sqrt(1+x^2) dx =
	//     (m0 - m2/2)*asinh(x) + m1*sqrt(1+x^2) + (m2/2)*x*sqrt(1+x^2).
	const double beta = dk/d;
	const double alpha = ka - beta*xa;
	const double m0 = 1.0 + static_cast<double>(sigma)*alpha - alpha*alpha;
	const double m1 = beta*(static_cast<double>(sigma) - 2.0*alpha);
	const double m2 = -beta*beta;

	auto antiderivative = [&](double x) {
		const double r = std::sqrt(1.0 + x*x);
		const double asinhX = std::asinh(x);
		return (m0 - 0.5*m2)*asinhX + m1*r + 0.5*m2*x*r;
	};
	return (antiderivative(xb) - antiderivative(xa))/d;
}

} // namespace

double crunchPathGain(double x0, double k0, double x1, double k1) {
	const bool crossesZero = (x0 < 0.0 && x1 > 0.0) || (x0 > 0.0 && x1 < 0.0);
	if (crossesZero) {
		// Split the unit parameter segment at x(t*) = 0 and integrate each
		// side with its own sign.  Each side helper integrates a re-parameterised
		// unit segment, so multiply by the global t-interval lengths.
		const double tStar = -x0/(x1 - x0);
		const double xStar = 0.0;
		const double kStar = k0 + tStar*(k1 - k0);
		const int sign0 = x0 < 0.0 ? -1 : +1;
		const int sign1 = x1 < 0.0 ? -1 : +1;
		return tStar*segmentMeanGain(x0, k0, xStar, kStar, sign0)
		     + (1.0 - tStar)*segmentMeanGain(xStar, kStar, x1, k1, sign1);
	}
	// No sign crossing: the sign over the segment is the sign of its interior.
	// Endpoint-zero cases follow sign(0) = +1 unless the segment leaves to
	// the negative side, matching the piecewise definition of G.
	const int sigma = (x0 + x1 < 0.0) ? -1 : +1;
	return segmentMeanGain(x0, k0, x1, k1, sigma);
}

bool setCrunchCurves(CrunchDouble &fx,
                     const std::vector<CrunchCurvePoint> &drive,
                     const std::vector<CrunchCurvePoint> &fuzz) {
	// Validate everything before touching the live state, so an invalid set
	// returns false and preserves the previous curves/clock/sound state.
	if (!validCurvePoints(drive, true) || !validCurvePoints(fuzz, false))
		return false;
	if (fx.curveChannelCount() == 0)
		return false; // configure() must be called first

	using CurveKey = CrunchSTFX<stfx::LibraryEffectBase<double>>::CurveKey;
	std::vector<CurveKey> driveKeys;
	std::vector<CurveKey> fuzzKeys;
	driveKeys.reserve(drive.size());
	fuzzKeys.reserve(fuzz.size());
	for (const CrunchCurvePoint &p : drive) driveKeys.push_back(CurveKey{p.frame, p.value});
	for (const CrunchCurvePoint &p : fuzz) fuzzKeys.push_back(CurveKey{p.frame, p.value});

	const double sampleRate = fx.config.sampleRate;
	if (!fx.prepareCurveRuntime(std::move(driveKeys), std::move(fuzzKeys), sampleRate))
		return false;

	// A successful set starts the curve clock at zero and clears the sound
	// state.  LibraryEffect::reset() reaches CrunchSTFX::reset(), which resets
	// the oversampler/filters/ADAA state and calls CurveRuntime::resetSound(),
	// restarting the per-channel predecessors at (x=0, k=k(0)) while keeping
	// the freshly prepared keyframes.
	fx.reset();
	return true;
}

void processCrunchCurves(CrunchDouble &fx, const double *const *input,
                         double *const *output, std::size_t frames) {
	// Empty block: nothing is processed, the shared time axis does not advance
	// and no storage is touched.
	if (frames == 0) return;
	// The contract requires configure() + a successful setCrunchCurves() first;
	// without prepared keyframes/history there is no curve clock to drive.
	if (!fx.curve.prepared) return;
	fx.processCurveSTFX(input, output, frames);
}

std::uint64_t crunchCurveFrame(const CrunchDouble &fx) {
	return fx.curve.frame;
}

}} // namespace signalsmith::basics
