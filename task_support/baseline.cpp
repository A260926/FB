#include <cmath>
#include <iostream>
#include <vector>
#include "../rubberband/RubberBandStretcher.h"
int main() {
    using RubberBand::RubberBandStretcher;
    RubberBandStretcher s(16000, 1, RubberBandStretcher::OptionProcessOffline, 1.25, 1.0);
    std::vector<float> input(4096), out(8192);
    for (size_t i = 0; i < input.size(); ++i) input[i] = std::sin(i * 0.18f) * 0.15f;
    const float *data[] = {input.data()};
    s.setExpectedInputDuration(input.size());
    s.setMaxProcessSize(input.size());
    s.study(data, input.size(), true);
    s.process(data, input.size(), true);
    float *dest[] = {out.data()};
    const size_t n = s.retrieve(dest, out.size());
    if (n != 5120) return 1;
    double energy = 0;
    for (size_t i = 0; i < n; ++i) energy += out[i] * out[i];
    if (!std::isfinite(energy) || energy < 0.25) return 2;
    std::cout << "rubberband baseline R2=offline ratio=1.25\n";
}
