#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include "rates.h"

using signalsmith::rates::Oversampler2xFIR;

struct AudioSlot {
    double value;
    static unsigned writes;
    AudioSlot(double v = 0) : value(v) {}
    AudioSlot(const AudioSlot&) = default;
    AudioSlot& operator=(const AudioSlot& other) {
        value = other.value;
        ++writes;
        return *this;
    }
    AudioSlot& operator+=(AudioSlot other) { value += other.value; return *this; }
    AudioSlot& operator*=(double gain) { value *= gain; return *this; }
    friend AudioSlot operator+(AudioSlot a, AudioSlot b) { return a.value + b.value; }
    friend AudioSlot operator*(AudioSlot a, AudioSlot b) { return a.value * b.value; }
};
unsigned AudioSlot::writes = 0;

int main() {
    Oversampler2xFIR<double> live(2, 8, 24, .34);
    Oversampler2xFIR<double> steady(2, 8, 24, .34);
    double maxError = 0;
    for (int tick = 0; tick < 160; ++tick) {
        if (tick == 80) live.resize(2, 12);
        for (int channel = 0; channel < 2; ++channel) {
            double input[] = {std::sin((.46 + channel*.71)*tick)};
            double a[1], b[1];
            live.upChannel(channel, input, 1);
            steady.upChannel(channel, input, 1);
            live[channel][1] *= .6;
            steady[channel][1] *= .6;
            live.downChannel(channel, a, 1);
            steady.downChannel(channel, b, 1);
            if (tick >= 80) maxError = std::max(maxError, std::abs(a[0] - b[0]));
        }
    }

    Oversampler2xFIR<AudioSlot> counted(1, 4, 24, .38);
    AudioSlot input[] = {.2}, output[1];
    AudioSlot::writes = 0;
    for (int i = 0; i < 64; ++i) {
        counted.upChannel(0, input, 1);
        counted.downChannel(0, output, 1);
    }
    std::cout << std::fixed << std::setprecision(9)
              << "capacity_change_peak_delta=" << maxError << '\n'
              << "slot_assignments_per_frame=" << AudioSlot::writes/64.0 << '\n';
}
