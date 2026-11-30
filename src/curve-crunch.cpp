/* Copyright 2022+ Signalsmith Audio Ltd. / Geraint Luff
MIT License - see LICENSE.txt and SUPPORT.txt */

// Production entry points for curve-driven Crunch.  These definitions live here
// (not in a header) as required by task_support/contract.md; the actual DSP and
// state live in `CrunchSTFX` so the non-curve API is entirely unaffected.

#include "signalsmith-basics/curve-crunch.h"

#include <utility>
#include <vector>

namespace signalsmith { namespace basics {

namespace {
	std::vector<curve_detail::CurvePoint> toCurvePoints(const std::vector<CrunchCurvePoint> &in) {
		std::vector<curve_detail::CurvePoint> out;
		out.reserve(in.size());
		for (const auto &p : in) {
			curve_detail::CurvePoint q;
			q.frame = p.frame;
			q.value = p.value;
			out.push_back(q);
		}
		return out;
	}
} // namespace

bool setCrunchCurves(CrunchDouble &fx, const std::vector<CrunchCurvePoint> &drive,
                     const std::vector<CrunchCurvePoint> &fuzz) {
	// Copy/prepare storage up-front; an invalid set leaves the previous state intact.
	auto drivePoints = toCurvePoints(drive);
	auto fuzzPoints = toCurvePoints(fuzz);
	return fx.prepareCurves(drivePoints, fuzzPoints);
}

void processCrunchCurves(CrunchDouble &fx, const double *const *input,
                         double *const *output, std::size_t frames) {
	fx.processCurves(input, output, frames);
}

std::uint64_t crunchCurveFrame(const CrunchDouble &fx) {
	return fx.curveFrame();
}

double crunchPathGain(double x0, double k0, double x1, double k1) {
	return curve_detail::pathGain(x0, k0, x1, k1);
}

}} // namespace
