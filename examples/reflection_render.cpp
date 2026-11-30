/*
// Standalone rendering routine for the directional 3D reflection processor.
// Usage: reflection_render <output.csv>
// Fixed demo: order 1, delays {2, 3}, g = 0.4, identity rotation,
// direction {1, 0, 0}, mask {0.5, 0, 0}, immediate submission.
*/

#include "Sources/Hoa_Reflection.hpp"
#include "Sources/Hoa_Encoder.hpp"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <vector>

int main(int argc, char** argv)
{
    if(argc != 2)
    {
        std::fprintf(stderr, "usage: %s <output.csv>\n", argv[0]);
        return 2;
    }

    constexpr size_t order = 1;
    constexpr size_t channels = (order + 1) * (order + 1);
    constexpr size_t frames = 64;
    const size_t delays[order + 1] = {2, 3};

    hoa::Reflection3d processor(order, delays, 0.4);
    const hoa::ReflectionParameters params = {
        {1., 0., 0., 0.},   // identity quaternion
        {1., 0., 0.},       // direction v
        {0.5, 0., 0.}       // constant absorption r = 0.5
    };
    if(!processor.submit(params, 0))
    {
        throw std::runtime_error("reflection_render: fixed parameters were rejected");
    }

    hoa::Encoder<hoa::Hoa3d, double> encoder(order);
    std::vector<double> field(frames * channels, 0.);
    double amplitude = 1.;
    encoder.setCoordinates(1., 0.2, 0.3);
    encoder.process(&amplitude, field.data());
    amplitude = 0.5;
    encoder.setCoordinates(1., -0.7, -0.2);
    encoder.process(&amplitude, field.data() + channels);

    std::vector<double> wet(frames * channels, 0.);
    processor.process(field.data(), wet.data(), frames);

    // Virtual microphones: f(u) = sum c_a Y_a(u), no dry path, no extra gain.
    double microphones[2][channels];
    double one = 1.;
    encoder.setCoordinates(1., 0.1, 0.2);
    encoder.process(&one, microphones[0]);
    encoder.setCoordinates(1., 1.1, -0.3);
    encoder.process(&one, microphones[1]);

    std::FILE* file = std::fopen(argv[1], "w");
    if(file == nullptr)
    {
        std::fprintf(stderr, "reflection_render: cannot open %s\n", argv[1]);
        return 2;
    }

    for(size_t n = 0; n < frames; ++n)
    {
        double pcm[2] = {0., 0.};
        for(size_t c = 0; c < 2; ++c)
        {
            for(size_t a = 0; a < channels; ++a)
            {
                pcm[c] += wet[n * channels + a] * microphones[c][a];
            }
        }
        std::fprintf(file, "%.17g,%.17g\n", pcm[0], pcm[1]);
    }
    std::fclose(file);
    return 0;
}
