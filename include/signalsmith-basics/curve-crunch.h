#pragma once
#include "crunch.h"
#include <cstddef>
#include <cstdint>
#include <vector>
namespace signalsmith { namespace basics {
struct CrunchCurvePoint { std::uint64_t frame; double value; };
// Definitions belong to src/curve-crunch.cpp and the existing Crunch state chain.
bool setCrunchCurves(CrunchDouble &, const std::vector<CrunchCurvePoint> &drive,
                     const std::vector<CrunchCurvePoint> &fuzz);
void processCrunchCurves(CrunchDouble &, const double *const *input,
                         double *const *output, std::size_t frames);
std::uint64_t crunchCurveFrame(const CrunchDouble &);
double crunchPathGain(double x0, double k0, double x1, double k1);
}}
