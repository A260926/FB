/**
 * @file FusionBias.c
 * @author Seb Madgwick
 * @brief Run-time estimation and compensation of gyroscope offset.
 */

//------------------------------------------------------------------------------
// Includes

#include "FusionBias.h"
#include <math.h>

//------------------------------------------------------------------------------
// Definitions

/**
 * @brief Most significant bit of the timer records whether an offset has been
 * established (the slow-motion lock). The remaining bits hold the stationary
 * sample counter.
 */
#define LOCK_BIT (0x80000000u)

#define COUNTER_MASK (0x7FFFFFFFu)

/**
 * @brief Block-mean magnitude (degrees per second) above which a stationary
 * block is treated as genuine slow rotation rather than offset. Once an offset
 * has been established, offset learning is frozen while this limit is exceeded
 * so that slow motion is never absorbed into the offset. The limit sits above
 * the noise floor of a stationary block mean (well below 0.001 dps for a
 * three-second block at 1 kHz with typical MEMS noise) and below the slowest
 * turntable rate of interest (0.01 dps or more).
 */
#define SLOW_MOTION_THRESHOLD (0.002f)

//------------------------------------------------------------------------------
// Variables

const FusionBiasSettings fusionBiasDefaultSettings = {
    .sampleRate = 100.0f,
    .stationaryThreshold = 3.0f,
    .stationaryPeriod = 3.0f,
};

//------------------------------------------------------------------------------
// Functions

/**
 * @brief Initialises the bias structure.
 * @param bias Bias structure.
 */
void FusionBiasInitialise(FusionBias *const bias) {
    FusionBiasSetSettings(bias, &fusionBiasDefaultSettings);
    bias->timer = 0;
    bias->offset = FUSION_VECTOR_ZERO;
    bias->sum = FUSION_VECTOR_ZERO;
}

/**
 * @brief Sets the settings.
 * @param bias Bias structure.
 * @param settings Settings.
 */
void FusionBiasSetSettings(FusionBias *const bias, const FusionBiasSettings *const settings) {
    const uint32_t lock = bias->timer & LOCK_BIT;
    bias->settings = *settings;
    bias->timeout = (uint32_t) (bias->settings.stationaryPeriod * bias->settings.sampleRate);
    if (bias->timeout == 0u) {
        bias->timeout = 1u;
    }
    bias->timer = lock;
    bias->sum = FUSION_VECTOR_ZERO;
}

/**
 * @brief Updates the bias algorithm and returns the offset-corrected
 * gyroscope. This function must be called for every gyroscope sample at the
 * configured sample rate.
 *
 * While the gyroscope remains below the stationary threshold for the
 * stationary period, measurements are accumulated into blocks of one
 * stationary period. The offset is corrected by the block mean, which rejects
 * uncorrelated noise in proportion to the square root of the block length.
 * Once an offset has been established, a block whose mean exceeds the slow
 * motion threshold is treated as real rotation and discarded without changing
 * the offset, so slow turns are not mistaken for bias.
 *
 * @param bias Bias structure.
 * @param gyroscope Gyroscope in degrees per second.
 * @return Offset-corrected gyroscope in degrees per second.
 */
FusionVector FusionBiasUpdate(FusionBias *const bias, FusionVector gyroscope) {
    // Apply gyroscope offset
    gyroscope = FusionVectorSubtract(gyroscope, bias->offset);

    const uint32_t lock = bias->timer & LOCK_BIT;

    // Reset stationary detection and discard the current block on coarse motion
    if ((fabsf(gyroscope.axis.x) > bias->settings.stationaryThreshold) ||
        (fabsf(gyroscope.axis.y) > bias->settings.stationaryThreshold) ||
        (fabsf(gyroscope.axis.z) > bias->settings.stationaryThreshold)) {
        bias->timer = lock;
        bias->sum = FUSION_VECTOR_ZERO;
        return gyroscope;
    }

    // Wait for the stationary period to elapse before accumulating
    if ((bias->timer & COUNTER_MASK) < bias->timeout) {
        bias->timer = lock | ((bias->timer & COUNTER_MASK) + 1u);
        return gyroscope;
    }

    // Accumulate measurements for the current stationary block
    bias->sum = FusionVectorAdd(bias->sum, gyroscope);
    const uint32_t blockSamples = (bias->timer & COUNTER_MASK) - bias->timeout + 1u;
    bias->timer = lock | ((bias->timer & COUNTER_MASK) + 1u);
    if (blockSamples < bias->timeout) {
        return gyroscope;
    }

    // Block complete: calculate block mean and begin the next block immediately
    const FusionVector mean = FusionVectorScale(bias->sum, 1.0f / (float) bias->timeout);
    bias->sum = FUSION_VECTOR_ZERO;
    bias->timer = lock | bias->timeout;

    // Before an offset exists, always learn. Afterwards, freeze learning when
    // the block mean indicates real slow rotation.
    if (lock &&
        ((fabsf(mean.axis.x) > SLOW_MOTION_THRESHOLD) ||
         (fabsf(mean.axis.y) > SLOW_MOTION_THRESHOLD) ||
         (fabsf(mean.axis.z) > SLOW_MOTION_THRESHOLD))) {
        return gyroscope;
    }
    bias->offset = FusionVectorAdd(bias->offset, mean);
    bias->timer |= LOCK_BIT;
    return gyroscope;
}

/**
 * @brief Returns the gyroscope offset.
 * @param bias Bias structure.
 * @return Gyroscope offset in degrees per second.
 */
FusionVector FusionBiasGetOffset(const FusionBias *const bias) {
    return bias->offset;
}

/**
 * @brief Sets the gyroscope offset. The offset is treated as established, so
 * slow-motion protection is enabled.
 * @param bias Bias structure.
 * @param offset Gyroscope offset in degrees per second.
 */
void FusionBiasSetOffset(FusionBias *const bias, const FusionVector offset) {
    bias->offset = offset;
    bias->sum = FUSION_VECTOR_ZERO;
    bias->timer = LOCK_BIT;
}

//------------------------------------------------------------------------------
// End of file
