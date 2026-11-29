#pragma once
#include "signalsmith-basics/curve-crunch.h"
#include <cmath>
#include <vector>
namespace fixture {
constexpr std::size_t frames=2048, channels=3;
using P=signalsmith::basics::CrunchCurvePoint;
inline std::vector<P> drive() { return {{0,1.1},{31,5.0},{32,0.6},{257,3.8},{1023,1.3},{2047,4.0}}; }
inline std::vector<P> fuzz() { return {{0,0.1},{31,0.95},{32,0.0},{257,1.0},{1023,0.2},{2047,0.75}}; }
inline double input(std::size_t c, std::size_t i) {
 return c==2 ? 0 : 0.2*std::sin(i*0.137)+0.11*std::cos(i*0.031);
}
inline void settings(signalsmith::basics::CrunchDouble &fx) {
 fx.drive=1.1; fx.fuzz=0.1; fx.cutHz=60; fx.toneHz=3000; fx.outGain=0.8;
}
}
// Implement in examples/curve_crunch.cpp. Return 0 after filling frame-major PCM.
int curveCrunchExample(double *interleaved, std::size_t frames);
