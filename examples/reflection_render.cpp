/*
// Copyright (c) 2012-2017 CICM - Universite Paris 8 - Labex Arts H2H.
// Authors :
// 2012: Pierre Guillot, Eliott Paris & Julien Colafrancesco.
// 2012-2015: Pierre Guillot & Eliott Paris & Thomas Le Meur (Light version)
// 2016-2017: Pierre Guillot.
// For information on usage and redistribution, and for a DISCLAIMER OF ALL
// WARRANTIES, see the file, "LICENSE.txt," in this distribution.
*/

// Fixed, standalone rendering routine for the directional 3D reflection.
// It exercises the full production object (parameter preparation, per-degree
// delay lines, feedback) and writes a 64-frame, two-channel virtual-microphone
// PCM file. See task_support/API.md for the exact contract.

#include "Sources/Hoa_Reflection.hpp"
#include "Sources/Hoa_Encoder.hpp"

#include <cstdio>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    if(argc != 2)
    {
        std::fprintf(stderr, "usage: %s output.csv\n", argv[0]);
        return 2;
    }

    static const size_t order = 1;
    static const size_t frames = 64;
    static const size_t channels = (order + 1) * (order + 1);

    const size_t delays[order + 1] = {2, 3};
    hoa::Reflection3d processor(order, delays, 0.4);

    hoa::ReflectionParameters params{};
    params.rotation[0] = 1.;                 // identity rotation
    params.direction[0] = 1.;                // v = (1, 0, 0)
    params.mask[0] = 0.5;                    // constant absorption r = 0.5
    if(!processor.submit(params, 0))
        throw std::runtime_error("reflection_render: initial submit failed");

    // Interleaved ACN/SN3D input: two encoded plane-wave impulses, then silence.
    std::vector<double> input(frames * channels, 0.);
    hoa::Encoder<hoa::Hoa3d, double> encoder(order);
    double amplitude = 1.;
    encoder.setCoordinates(1., 0.2, 0.3);
    encoder.process(&amplitude, input.data() + 0 * channels);
    amplitude = 0.5;
    encoder.setCoordinates(1., -0.7, -0.2);
    encoder.process(&amplitude, input.data() + 1 * channels);

    // Pure wet signal produced by the real processor (full history chain).
    std::vector<double> wet(frames * channels, 0.);
    processor.process(input.data(), wet.data(), frames);

    // Virtual microphones: f(u) = sum_a c_a Y_a(u), no dry path, no extra gain.
    double microphone[2][channels];
    double one = 1.;
    encoder.setCoordinates(1., 0.1, 0.2);
    encoder.process(&one, microphone[0]);
    encoder.setCoordinates(1., 1.1, -0.3);
    encoder.process(&one, microphone[1]);

    std::ofstream out(argv[1]);
    if(!out)
        throw std::runtime_error("reflection_render: cannot open output file");
    out << std::setprecision(17);
    for(size_t n = 0; n < frames; ++n)
    {
        double pcm[2] = {0., 0.};
        for(int c = 0; c < 2; ++c)
            for(size_t a = 0; a < channels; ++a)
                pcm[c] += wet[n * channels + a] * microphone[c][a];
        out << pcm[0] << ',' << pcm[1] << '\n';
    }
    if(!out)
        throw std::runtime_error("reflection_render: write failed");
    return 0;
}
