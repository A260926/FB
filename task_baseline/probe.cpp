#include <chowdsp_wdf/chowdsp_wdf.h>
#include <cassert>
#include <cmath>

int main() {
    using namespace chowdsp::wdft;
    ResistorT<double> r(1000.0);
    CapacitorT<double> c(1e-6, 48000.0);
    InductorT<double> l(0.025, 48000.0);
    auto rc = makeSeries<double>(r, c);
    auto rlc = makeSeries<double>(rc, l);
    auto terminal = makeInverter<double>(rlc);
    IdealVoltageSourceT<double, decltype(terminal)> src(terminal);
    src.setVoltage(1.0);
    for (int i = 0; i < 1000; ++i) {
        src.incident(terminal.reflected());
        terminal.incident(src.reflected());
        assert(std::isfinite(current<double>(l)));
        if (i == 0) assert(std::abs(voltage<double>(c)) < 0.1);
    }
    assert(std::abs(std::abs(voltage<double>(c)) - 1.0) < 1e-6);
}
