#pragma once

#include "Types.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace sv
{
/** High-quality resampling of a mono signal to a target sample rate using
    windowed-sinc interpolation (not real-time: used when loading files).

    The original Python code loaded files at their native sample rate and
    relied on the audio backend to cope; here every signal in the application
    shares the audio device's sample rate, which keeps the playback callback
    trivial (no per-sample interpolation in the audio thread).
*/
inline Signal resample (const Signal& in, double targetRate)
{
    if (in.samples.empty() || targetRate <= 0.0 || std::abs (in.sampleRate - targetRate) < 1e-6)
        return in;

    const double ratio = in.sampleRate / targetRate;
    const size_t outLength = static_cast<size_t> (in.durationSeconds() * targetRate);

    Signal out;
    out.sampleRate = targetRate;
    out.samples.resize (outLength);

    juce::WindowedSincInterpolator interpolator;
    interpolator.process (ratio, in.samples.data(), out.samples.data(), static_cast<int> (outLength));

    return out;
}
} // namespace sv
