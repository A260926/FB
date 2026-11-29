#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>
#include "ggwave/ggwave.h"

int main() {
    auto parameters = GGWave::getDefaultParameters();
    parameters.soundMarkerThreshold = 3.0f;
    const std::string payload = "cue-27";
    GGWave encoder(parameters);
    encoder.init(payload.c_str(), GGWAVE_PROTOCOL_DT_FASTEST, 25);
    const size_t bytes = encoder.encode();
    const auto *first = static_cast<const uint8_t *>(encoder.txWaveform());
    if (!bytes || !first) return 1;
    std::vector<uint8_t> wave(first, first + bytes);
    GGWave decoder(parameters);
    decoder.rxProtocols().only(GGWAVE_PROTOCOL_DT_FASTEST);
    if (!decoder.decode(wave.data(), bytes)) return 2;
    GGWave::TxRxData output;
    if (decoder.rxTakeData(output) != static_cast<int>(payload.size())) return 3;
    for (size_t i = 0; i < payload.size(); ++i) if (output[i] != payload[i]) return 4;
    std::cout << "ggwave baseline message=" << payload << '\n';
}
