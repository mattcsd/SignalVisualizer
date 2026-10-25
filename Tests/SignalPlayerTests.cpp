#include "TestRunner.h"

#include "../Source/Audio/SignalPlayer.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <algorithm>
#include <cmath>

using namespace sv;

namespace
{
constexpr double pi = 3.14159265358979323846264338327950288;

std::shared_ptr<Signal> makeSine (double fs, int n, float amplitude = 0.9f, double freq = 1000.0)
{
    auto sig = std::make_shared<Signal>();
    sig->sampleRate = fs;
    sig->samples.resize (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        sig->samples[static_cast<size_t> (i)] = amplitude * static_cast<float> (std::sin (2.0 * pi * freq * i / fs));
    return sig;
}
} // namespace

// =============================================================================
// Regression tests for the playback fade logic. These protect against:
//  - a hard start (no fade-in -> click),
//  - a "restart burst" after the fade-out completes (the buffer replayed raw
//    samples from position 0 at full gain -> click + thump),
//  - a non-continuous gain when a fade-out interrupts a fade-in.
// =============================================================================

TEST (player_fade_in_starts_from_silence)
{
    constexpr double fs = 48000.0;
    constexpr int n = 24000;

    SignalPlayer player;
    player.setSignal (makeSine (fs, n));
    player.playAt (0.0);
    CHECK (player.isPlaying());

    std::vector<float> out (512);
    float* outPtr[1] = { out.data() };
    player.audioDeviceIOCallbackWithContext (nullptr, 0, outPtr, 1, 512, juce::AudioIODeviceCallbackContext());

    // The first output samples must be near zero and ramp up gradually.
    CHECK (std::abs (out[0]) < 0.02);
    CHECK (std::abs (out[1]) < 0.05);

    const auto peak = std::max_element (out.begin(), out.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); });
    CHECK (std::abs (*peak) > 0.8); // reaches ~full scale within the first block
}

TEST (player_ends_silently_no_restart_burst)
{
    constexpr double fs = 48000.0;
    constexpr int n = 24000;

    SignalPlayer player;
    player.setSignal (makeSine (fs, n));
    player.playAt (0.0);

    std::vector<float> out (512);
    float* outPtr[1] = { out.data() };

    // Process until playback stops naturally.
    for (int guard = 0; guard < 200 && player.isPlaying(); ++guard)
        player.audioDeviceIOCallbackWithContext (nullptr, 0, outPtr, 1, 512, juce::AudioIODeviceCallbackContext());

    CHECK (! player.isPlaying());

    // Every block after the end must be exactly silent (the old bug replayed
    // the signal from sample 0 for the rest of the final block).
    for (int block = 0; block < 3; ++block)
    {
        std::fill (out.begin(), out.end(), 1.0f);
        player.audioDeviceIOCallbackWithContext (nullptr, 0, outPtr, 1, 512, juce::AudioIODeviceCallbackContext());
        for (float v : out)
            CHECK (v == 0.0f);
    }
}

TEST (player_stop_with_fade_ends_silently)
{
    constexpr double fs = 48000.0;
    constexpr int n = 24000;

    SignalPlayer player;
    player.setSignal (makeSine (fs, n));
    player.playAt (0.0);

    std::vector<float> out (512);
    float* outPtr[1] = { out.data() };

    // Play a few blocks at full volume, then stop with a fade.
    for (int b = 0; b < 5; ++b)
        player.audioDeviceIOCallbackWithContext (nullptr, 0, outPtr, 1, 512, juce::AudioIODeviceCallbackContext());

    player.stopWithFade();

    for (int guard = 0; guard < 50 && player.isPlaying(); ++guard)
        player.audioDeviceIOCallbackWithContext (nullptr, 0, outPtr, 1, 512, juce::AudioIODeviceCallbackContext());

    CHECK (! player.isPlaying());

    std::fill (out.begin(), out.end(), 1.0f);
    player.audioDeviceIOCallbackWithContext (nullptr, 0, outPtr, 1, 512, juce::AudioIODeviceCallbackContext());
    for (float v : out)
        CHECK (v == 0.0f);
}

TEST (player_fade_out_interrupting_fade_in_is_continuous)
{
    constexpr double fs = 48000.0;
    constexpr int n = 24000;

    SignalPlayer player;
    player.setSignal (makeSine (fs, n));
    player.playAt (0.0);

    std::vector<float> out (512);
    float* outPtr[1] = { out.data() };

    // Stop immediately: the fade-out must begin at the fade-in's current gain
    // (a few samples in), not jump back up to full gain.
    player.audioDeviceIOCallbackWithContext (nullptr, 0, outPtr, 1, 64, juce::AudioIODeviceCallbackContext());
    player.stopWithFade();

    float lastAbs = 0.0f;
    for (int guard = 0; guard < 50 && player.isPlaying(); ++guard)
    {
        player.audioDeviceIOCallbackWithContext (nullptr, 0, outPtr, 1, 512, juce::AudioIODeviceCallbackContext());
        for (float v : out)
            lastAbs = std::max (lastAbs, std::abs (v));
    }

    // The peak after the stop must not exceed the pre-stop level
    // (no gain discontinuity towards full scale).
    CHECK (lastAbs < 0.3);
}
