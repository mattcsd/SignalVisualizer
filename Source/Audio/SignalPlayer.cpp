#include "SignalPlayer.h"

namespace sv
{
SignalPlayer::~SignalPlayer()
{
    stop();
}

void SignalPlayer::setSignal (std::shared_ptr<const Signal> signal)
{
    stop();
    std::atomic_store (&currentSignal, std::move (signal));

    auto loaded = std::atomic_load (&currentSignal);
    if (loaded != nullptr)
    {
        signalLength.store (static_cast<int64_t> (loaded->samples.size()), std::memory_order_release);
        sampleRate.store (loaded->sampleRate, std::memory_order_release);
    }
    else
    {
        signalLength.store (0, std::memory_order_release);
    }
}

void SignalPlayer::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (device != nullptr)
        fadeLength.store (juce::jmax (16, juce::roundToInt (0.010 * device->getCurrentSampleRate())),
                          std::memory_order_release);
}

void SignalPlayer::play (int64_t startSample)
{
    auto signal = std::atomic_load (&currentSignal);
    if (signal == nullptr || signal->samples.empty())
        return;

    positionSamples.store (juce::jlimit (int64_t (0), static_cast<int64_t> (signal->samples.size() - 1), startSample),
                           std::memory_order_release);
    beginFadeInFromCurrentGain();
    playing.store (true, std::memory_order_release);
}

void SignalPlayer::playAt (double startTimeSeconds)
{
    const double fs = sampleRate.load (std::memory_order_acquire);
    play (static_cast<int64_t> (startTimeSeconds * fs));
}

void SignalPlayer::stop()
{
    playing.store (false, std::memory_order_release);
    positionSamples.store (0, std::memory_order_release);
    fadeRemaining.store (0, std::memory_order_release);
}

void SignalPlayer::pause()
{
    if (! playing.load (std::memory_order_acquire))
        return;

    fadeKeepsPosition.store (true, std::memory_order_release);
    beginFadeOutFromCurrentGain();
}

void SignalPlayer::stopWithFade()
{
    if (! playing.load (std::memory_order_acquire))
        return;

    fadeKeepsPosition.store (false, std::memory_order_release);
    beginFadeOutFromCurrentGain();
}

void SignalPlayer::resume()
{
    auto signal = std::atomic_load (&currentSignal);
    if (signal != nullptr
        && positionSamples.load (std::memory_order_acquire) < static_cast<int64_t> (signal->samples.size()))
    {
        fadeKeepsPosition.store (false, std::memory_order_release);
        beginFadeInFromCurrentGain();
        playing.store (true, std::memory_order_release);
    }
}

/** Starts a fade-in ramp beginning at the gain currently being applied, so
    interrupting a fade-out (or re-triggering during a fade-in) never causes a
    gain discontinuity. From an idle state (no fade active) this is a full
    fade-in from silence. */
void SignalPlayer::beginFadeInFromCurrentGain()
{
    const int F = fadeLength.load (std::memory_order_acquire);
    const int fade = fadeRemaining.load (std::memory_order_acquire);

    if (fade == 0)
    {
        fadeRemaining.store (F, std::memory_order_release);
        return;
    }

    float gain = 1.0f;
    if (fade > 0)
        gain = 1.0f - static_cast<float> (fade) / static_cast<float> (F);
    else
        gain = static_cast<float> (-fade) / static_cast<float> (F);

    fadeRemaining.store (juce::roundToInt ((1.0f - gain) * static_cast<float> (F)), std::memory_order_release);
}

/** Starts a fade-out ramp beginning at the gain currently being applied, so
    interrupting a fade-in never causes a gain discontinuity. */
void SignalPlayer::beginFadeOutFromCurrentGain()
{
    const int F = fadeLength.load (std::memory_order_acquire);
    const int fade = fadeRemaining.load (std::memory_order_acquire);

    float gain = 1.0f;
    if (fade > 0)
        gain = 1.0f - static_cast<float> (fade) / static_cast<float> (F);
    else if (fade < 0)
        gain = static_cast<float> (-fade) / static_cast<float> (F);

    const int newFade = -juce::roundToInt (gain * static_cast<float> (F));

    if (newFade == 0)
    {
        // Already at ~zero gain: nothing to fade - just stop.
        fadeRemaining.store (0, std::memory_order_release);
        playing.store (false, std::memory_order_release);
        if (! fadeKeepsPosition.load (std::memory_order_acquire))
            positionSamples.store (0, std::memory_order_release);
        return;
    }

    fadeRemaining.store (newFade, std::memory_order_release);
}

double SignalPlayer::getPositionSeconds() const noexcept
{
    const double fs = sampleRate.load (std::memory_order_acquire);
    if (fs <= 0.0)
        return 0.0;
    return static_cast<double> (positionSamples.load (std::memory_order_acquire)) / fs;
}

double SignalPlayer::getLengthSeconds() const noexcept
{
    const double fs = sampleRate.load (std::memory_order_acquire);
    if (fs <= 0.0)
        return 0.0;
    return static_cast<double> (signalLength.load (std::memory_order_acquire)) / fs;
}

void SignalPlayer::audioDeviceIOCallbackWithContext (const float* const*,
                                                     int,
                                                     float* const* outputChannelData,
                                                     int numOutputChannels,
                                                     int numSamples,
                                                     const juce::AudioIODeviceCallbackContext&)
{
    // Snapshot the shared pointer. The pointed-to object is immutable and only
    // ever replaced, so this is safe without a lock.
    std::shared_ptr<const Signal> signal = std::atomic_load (&currentSignal);

    if (! playing.load (std::memory_order_acquire) || signal == nullptr || numOutputChannels <= 0)
    {
        for (int ch = 0; ch < numOutputChannels; ++ch)
            juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);
        return;
    }

    const auto* samples = signal->samples.data();
    const int64_t total = static_cast<int64_t> (signal->samples.size());
    const int fadeLen = fadeLength.load (std::memory_order_acquire);
    const bool keepsPosition = fadeKeepsPosition.load (std::memory_order_acquire);

    int fade = fadeRemaining.load (std::memory_order_relaxed);
    int64_t pos = positionSamples.load (std::memory_order_relaxed);

    // Local playback flag: once it goes false mid-block, every remaining
    // sample of the block is silence (never jump back to sample data).
    bool isPlayingNow = true;
    bool stoppedDuringBlock = false;

    for (int n = 0; n < numSamples; ++n)
    {
        // Start a fade-out when the natural end of the signal approaches.
        if (isPlayingNow && fade == 0 && pos >= total - fadeLen)
            fade = -fadeLen;

        // Per-sample linear gain ramp.
        float gain = 1.0f;
        if (fade > 0)
            gain = 1.0f - static_cast<float> (fade) / static_cast<float> (fadeLen);
        else if (fade < 0)
            gain = static_cast<float> (-fade) / static_cast<float> (fadeLen);

        float value = 0.0f;
        if (isPlayingNow && pos < total)
        {
            value = samples[static_cast<size_t> (pos)];
            ++pos;
        }
        else
        {
            isPlayingNow = false;
            stoppedDuringBlock = true;
            fade = 0;
            pos = 0;
        }

        value *= gain;

        for (int ch = 0; ch < numOutputChannels; ++ch)
            outputChannelData[ch][n] = value;

        if (fade != 0)
        {
            if (fade > 0)
            {
                --fade;
            }
            else
            {
                ++fade;
                if (fade == 0) // fade-out completed
                {
                    isPlayingNow = false;
                    stoppedDuringBlock = true;
                    if (! keepsPosition)
                        pos = 0;
                }
            }
        }
    }

    if (stoppedDuringBlock)
        playing.store (false, std::memory_order_release);

    fadeRemaining.store (fade, std::memory_order_release);
    positionSamples.store (pos, std::memory_order_release);
}
} // namespace sv
