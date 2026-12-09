#include "../../../Fusion/Fusion.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>

// Soak test on synthetic data: a level IMU sampled at 1 kHz.
// Part 1: the board sits still with a small gyroscope offset and sensor noise,
//         FusionBias is enabled, so the heading should stay put.
// Part 2: the board turns slowly on a turntable at a known rate (offset already
//         removed), so the heading should follow rate x time.

#define SAMPLE_RATE (1000)

static uint64_t state = 0x9E3779B97F4A7C15ull;

static double Uniform(void) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return (double) (state >> 11) * (1.0 / 9007199254740992.0);
}

static double Gaussian(void) {
    return sqrt(-2.0 * log(Uniform() + 1e-300)) * cos(2.0 * M_PI * Uniform());
}

static double Quantise(const double value, const double lsb) {
    return lsb * round(value / lsb);
}

static float Heading(const FusionAhrs *const ahrs) {
    return FusionQuaternionToEuler(FusionAhrsGetQuaternion(ahrs)).angle.yaw;
}

static void Setup(FusionAhrs *const ahrs, FusionBias *const bias) {
    FusionAhrsInitialise(ahrs);
    FusionAhrsSettings settings = fusionAhrsDefaultSettings;
    settings.sampleRate = SAMPLE_RATE;
    FusionAhrsSetSettings(ahrs, &settings);
    FusionAhrsSkipStartup(ahrs);
    FusionBiasInitialise(bias);
    FusionBiasSettings biasSettings = fusionBiasDefaultSettings;
    biasSettings.sampleRate = SAMPLE_RATE;
    FusionBiasSetSettings(bias, &biasSettings);
}

int main(void) {
    const FusionVector accelerometer = {.axis = {0.0f, 0.0f, 1.0f}};
    FusionAhrs ahrs;
    FusionBias bias;

    printf("stationary, gyroscope offset (0.25, -0.15, 1.12) dps, 16-bit +/-250 dps quantisation\n");
    Setup(&ahrs, &bias);
    float reference = 0.0f;
    for (int hour = 0; hour < 4; hour++) {
        for (long i = 0; i < 3600L * SAMPLE_RATE; i++) {
            FusionVector gyroscope = {.axis = {
                (float) Quantise(0.25 + 0.004 * Gaussian(), 0.0076),
                (float) Quantise(-0.15 + 0.004 * Gaussian(), 0.0076),
                (float) Quantise(1.12 + 0.004 * Gaussian(), 0.0076),
            }};
            gyroscope = FusionBiasUpdate(&bias, gyroscope);
            FusionAhrsUpdateNoMagnetometer(&ahrs, gyroscope, accelerometer);
            if ((hour == 0) && (i == 60L * SAMPLE_RATE)) {
                reference = Heading(&ahrs);
            }
        }
        printf("  after %d h: heading moved %+8.4f deg since minute 1\n", hour + 1, Heading(&ahrs) - reference);
    }

    printf("turntable, 0.015 dps about vertical axis\n");
    Setup(&ahrs, &bias);
    const FusionVector rotation = {.axis = {0.0f, 0.0f, 0.015f}};
    for (int hour = 0; hour < 2; hour++) {
        for (long i = 0; i < 3600L * SAMPLE_RATE; i++) {
            FusionAhrsUpdateNoMagnetometer(&ahrs, rotation, accelerometer);
        }
        const double expected = 0.015 * 3600.0 * (hour + 1);
        printf("  after %d h: heading %+9.4f deg, expected %+9.4f deg\n", hour + 1, Heading(&ahrs), expected);
    }
    return 0;
}
