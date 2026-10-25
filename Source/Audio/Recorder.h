#pragma once

#include "../Dsp/Types.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>
#include <memory>
#include <vector>

namespace sv
{
/** Captures microphone input into an in-memory Signal.

    The audio callback writes into a pre-allocated scratch buffer (no
    allocation inside the callback). The recorded signal is assembled on the
    UI thread when recording stops. Max duration is bounded by `maxSeconds`.
*/
class Recorder final : public juce::AudioIODeviceCallback
{
public:
    Recorder() = default;
    ~Recorder() override;

    /** Starts a new recording at the given sample rate. */
    void startRecording (double sampleRate, double maxSeconds = 600.0);
    void stopRecording();

    bool isRecording() const noexcept { return recording.load (std::memory_order_acquire); }
    double getRecordedSeconds() const noexcept;

    /** Returns the recorded signal (mono, float [-1, 1]). Valid after stop. */
    std::shared_ptr<const Signal> getSignal() const;

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;

    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped() override {}

private:
    std::atomic<bool> recording { false };
    std::atomic<double> sampleRate { 44100.0 };
    std::atomic<int64_t> writePosition { 0 };

    std::vector<float> scratch;     // pre-allocated capture buffer
    std::atomic<int64_t> scratchSize { 0 };
    std::atomic<int64_t> maxSamples { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Recorder)
};
} // namespace sv
