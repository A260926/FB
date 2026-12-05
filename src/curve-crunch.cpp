/* Copyright 2022+ Signalsmith Audio Ltd. / Geraint Luff
MIT License - see LICENSE.txt and SUPPORT.txt */
#include "signalsmith-basics/curve-crunch.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace signalsmith { namespace basics {

namespace {
	// Analytic mean of G along a *single-sign* segment.  Within it
	//   G(x(t), k(t)) = (1 + s*k - k*k)/sqrt(1 + x*x)
	// with x, k both linear in t.  That makes the numerator a quadratic
	// polynomial in t, so the integral reduces to
	//   A*J0 + B*J1 + C*J2,   Jn = integral(t^n / sqrt(1 + x(t)^2), t=0..1).
	// No sampling or numerical quadrature is used.

	struct RegionIntegrals {
		long double j0, j1, j2; // integrals of 1, t, t^2 over [0,1] divided by sqrt(1+x^2)
	};

	// Closed forms for the Jn, expressed through stable rationalised
	// differences of the endpoint values (so they stay accurate as the
	// endpoints approach each other).  With x(t)=xa+w*t, w=xb-xa:
	//   j0 = [asinh]_xa^xb / w
	//   j1 = ([sqrt]_xa^xb - xa [asinh]_xa^xb) / w^2
	//   j2 = (K - 2xa [sqrt] + xa^2 [asinh]) / w^3,
	//   K = 0.5*([x sqrt]_xa^xb - [asinh]_xa^xb)
	RegionIntegrals regionIntegralsClosed(long double xa, long double xb) {
		const long double sa = std::sqrt(1 + xa*xa), sb = std::sqrt(1 + xb*xb);
		const long double w = xb - xa;

		// asinh(xb) - asinh(xa) = asinh(xb*sa - xa*sb), rationalised.
		const long double denomAsinh = xb*sa + xa*sb;
		const long double lAsinh = std::asinh(w*(xb + xa)/denomAsinh);

		// sqrt(1+xb^2) - sqrt(1+xa^2)
		const long double dSqrt = w*(xb + xa)/(sb + sa);

		// xb*sb - xa*sa, rationalised.
		const long double denomUSqrt = xb*sb + xa*sa;
		const long double uSqrt = w*(xb + xa)*(1 + xb*xb + xa*xa)/denomUSqrt;
		const long double K = 0.5*(uSqrt - lAsinh);

		RegionIntegrals r;
		r.j0 = lAsinh/w;
		r.j1 = (dSqrt - xa*lAsinh)/(w*w);
		r.j2 = (K - 2*xa*dSqrt + xa*xa*lAsinh)/(w*w*w);
		return r;
	}

	// Taylor expansion in w = xb-xa around zero, used when the endpoints are
	// very close.  This avoids the cancellation of the closed forms.  The
	// derivatives of f(x)=(1+x^2)^(-1/2) are advanced with the exact linear
	// recurrence
	//   (1+x^2) f^(k+1) + (2k+1) x f^(k) + k^2 f^(k-1) = 0
	// so no large polynomial coefficients are ever formed.  It is an analytic
	// expansion of the exact integral, not a quadrature rule; no allocation.
	RegionIntegrals regionIntegralsSeries(long double xa, long double w) {
		constexpr int K = 24;
		const long double sSquared = 1 + xa*xa;

		// g_k = f^(k)(xa).  The derivatives satisfy (differentiate the ODE
		// (1+x^2) f' + x f = 0, k times)
		//   (1+x^2) g_{k+1} + (2k+1) x g_k + k^2 g_{k-1} = 0.
		long double gPrev = 0;                 // g_{-1} (unused)
		long double gCur = 1/std::sqrt(sSquared); // g_0
		RegionIntegrals r{0, 0, 0};

		long double wPow = 1.0L;   // w^k
		long double factorial = 1.0L; // k!
		for (int k = 0; k <= K; ++k) {
			const long double term = gCur*wPow/factorial;
			r.j0 += term/(k + 1);
			r.j1 += term/(k + 2);
			r.j2 += term/(k + 3);
			if (k == K) break;
			// Advance to g_{k+1}.
			const long double gNext =
				(-(2*k + 1)*xa*gCur - static_cast<long double>(k)*k*gPrev)/sSquared;
			gPrev = gCur;
			gCur = gNext;
			wPow *= w;
			factorial *= (k + 1);
		}
		return r;
	}

	// One same-sign region: x(t) = xa + (xb-xa)t, k(t) = ka + (kb-ka)t.
	long double regionIntegral(int sign, long double xa, long double xb,
			long double ka, long double kb) {
		const long double w = xb - xa;
		RegionIntegrals j;
		// f(x)=1/sqrt(1+x^2) has singularities at x=+-i, so its Taylor series
		// about xa converges inside |w| < sqrt(1+xa^2).  Use it there: it has
		// no cancellation.  (It also covers exactly-equal endpoints, where the
		// closed form would divide by zero.)  Outside the radius use the
		// closed form.
		const long double radius = std::sqrt(1 + xa*xa);
		if (std::abs(w) <= 0.5L*radius) {
			j = regionIntegralsSeries(xa, w);
		} else {
			j = regionIntegralsClosed(xa, xb);
		}

		const long double dk = kb - ka;
		const long double A = 1 + sign*ka - ka*ka;
		const long double B = dk*(sign - 2*ka);
		const long double C = -dk*dk;
		return A*j.j0 + B*j.j1 + C*j.j2;
	}
}

double crunchPathGain(double x0, double k0, double x1, double k1) {
	const long double X0 = x0, K0 = k0, X1 = x1, K1 = k1;

	if (X0 < 0 && X1 > 0) {
		const long double dx = X1 - X0;
		const long double t = -X0/dx, km = K0 + t*(K1 - K0);
		return double(t*regionIntegral(-1, X0, 0, K0, km)
			+ (1 - t)*regionIntegral(+1, 0, X1, km, K1));
	}
	if (X0 > 0 && X1 < 0) {
		const long double dx = X1 - X0;
		const long double t = -X0/dx, km = K0 + t*(K1 - K0);
		return double(t*regionIntegral(+1, X0, 0, K0, km)
			+ (1 - t)*regionIntegral(-1, 0, X1, km, K1));
	}
	// No strict sign change: x=0 counts as positive.
	const int sign = (X0 + X1) < 0 ? -1 : +1;
	return double(regionIntegral(sign, X0, X1, K0, K1));
}

namespace {
	bool validCurve(const std::vector<CrunchCurvePoint> &points,
			bool isDrive) {
		if (points.empty()) return false;
		for (std::size_t i = 0; i < points.size(); ++i) {
			const double v = points[i].value;
			if (!std::isfinite(v)) return false;
			if (isDrive) {
				if (v <= 0) return false;
			} else {
				if (v < 0 || v > 1) return false;
			}
			if (i > 0 && points[i].frame <= points[i - 1].frame) return false;
		}
		return true;
	}
}

bool setCrunchCurves(CrunchDouble &fx, const std::vector<CrunchCurvePoint> &drive,
		const std::vector<CrunchCurvePoint> &fuzz) {
	if (!validCurve(drive, true) || !validCurve(fuzz, false)) return false;

	// Storage is prepared here, before any processing.
	fx.curveDrive.assign(drive);
	fx.curveFuzz.assign(fuzz);

	// Ensure the inlined curve path uses the exact kernel defined here.
	crunchPathGainHook = &crunchPathGain;

	const std::size_t channels = fx.config.inputChannels;
	fx.curveInPtrs.assign(channels, nullptr);
	fx.curveOutPtrs.assign(channels, nullptr);

	// A successful set clears the sound state and starts the clock at zero.
	fx.reset();
	fx.curveFrame = 0;
	fx.curveFresh = true;
	return true;
}

void processCrunchCurves(CrunchDouble &fx, const double *const *input,
		double *const *output, std::size_t frames) {
	if (frames == 0) return;

	const std::size_t channels = fx.config.inputChannels;
	const std::size_t maxBlock = std::max<std::size_t>(1, fx.config.maxBlockSize);

	std::size_t pos = 0;
	while (pos < frames) {
		const std::size_t n = std::min(maxBlock, frames - pos);
		for (std::size_t c = 0; c < channels; ++c) {
			fx.curveInPtrs[c] = input[c] + pos;
			fx.curveOutPtrs[c] = output[c] + pos;
		}
		const double *const *in = fx.curveInPtrs.data();
		double *const *out = fx.curveOutPtrs.data();

		fx.curveActive = true;
		fx.process(in, out, n);
		fx.curveActive = false;
		fx.curveFrame += n;
		pos += n;
	}
}

std::uint64_t crunchCurveFrame(const CrunchDouble &fx) {
	return fx.curveFrame;
}

}} // namespace
