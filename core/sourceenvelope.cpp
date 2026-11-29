#include "config.h"

#include "sourceenvelope.h"

#include <algorithm>


float SourceEnvelope::gainAt(const std::int64_t frame) const noexcept
{
    if(mCount == 0u)
        return 1.0f;

    if(frame <= mFrames[0])
        return mGains[0];

    if(frame >= mFrames[mCount-1])
        return mGains[mCount-1];

    /* Find the first point at or after the frame. The interval to interpolate
     * over is then between the previous point and this one.
     */
    const auto iter = std::lower_bound(mFrames.begin(), mFrames.begin()+mCount, frame);
    const auto idx = static_cast<size_t>(std::distance(mFrames.begin(), iter));
    if(mFrames[idx] == frame)
        return mGains[idx];

    const auto prev = idx - 1;
    const auto span = mFrames[idx] - mFrames[prev];
    const auto offset = frame - mFrames[prev];
    const float frac = static_cast<float>(offset) / static_cast<float>(span);
    return mGains[prev] + (mGains[idx] - mGains[prev]) * frac;
}
