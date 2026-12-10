#include "aquila/global.h"
#include "aquila/source/generator/SineGenerator.h"
#include "aquila/transform/Mfcc.h"
#include "UnitTest++/UnitTest++.h"
#include <cstddef>
#include <vector>


SUITE(Mfcc)
{
    TEST(Sine9Coeffs)
    {
        const std::size_t NUM_FEATURES = 9;
        Aquila::SineGenerator generator(2048);
        generator.setAmplitude(1).setFrequency(128).generate(2048);

        Aquila::Mfcc mfcc(generator.getSamplesCount());
        auto mfccValues = mfcc.calculate(generator, NUM_FEATURES);
        Aquila::SampleType expected[NUM_FEATURES] = {
            418.046, 200.327, 35.796, 485.892, 311.312, -111.424, 214.684, 311.887, -194.111
        };
        CHECK_ARRAY_CLOSE(expected, mfccValues, NUM_FEATURES, 0.001);
    }

    TEST(ArrayOverloadMatchesVectorOverload)
    {
        const std::size_t NUM_FEATURES = 12;
        Aquila::SineGenerator generator(2048);
        generator.setAmplitude(3).setFrequency(256).generate(2048);

        Aquila::Mfcc mfcc(generator.getSamplesCount());
        std::vector<double> fromVector = mfcc.calculate(generator, NUM_FEATURES);
        double fromArray[NUM_FEATURES];
        mfcc.calculate(generator, fromArray, NUM_FEATURES);

        CHECK_ARRAY_CLOSE(fromVector, fromArray, NUM_FEATURES, 1e-12);
    }

    TEST(RepeatedCallsAreStable)
    {
        const std::size_t NUM_FEATURES = 12;
        Aquila::SineGenerator generator(2048);
        generator.setAmplitude(2).setFrequency(100).generate(2048);

        Aquila::Mfcc mfcc(generator.getSamplesCount());
        double first[NUM_FEATURES];
        mfcc.calculate(generator, first, NUM_FEATURES);
        for (int repeat = 0; repeat < 5; ++repeat)
        {
            double again[NUM_FEATURES];
            mfcc.calculate(generator, again, NUM_FEATURES);
            CHECK_ARRAY_CLOSE(first, again, NUM_FEATURES, 1e-12);
        }
    }
}
