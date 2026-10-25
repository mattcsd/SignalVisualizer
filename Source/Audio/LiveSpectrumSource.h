#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>
#include <vector>

namespace sv
{
/** Captures the most recent chunk of microphone input for real-time FFT
    display (the "tuner" module).

    The audio callback appends samples to a fixed-size history ring (no
    allocation, no locking); the UI timer reads the newest `chunkSize` samples
    as a sliding window. Because the window slides with every UI tick the
    spectrum updates at the full timer rate (50 FPS) instead of once per full
    chunk, which makes the display feel much more responsive.
*/
class LiveSpectrumSource final : public juce::AudioIODeviceCallback
{
public:
    LiveSpectrumSource() = default;
    ~LiveSpectrumSource() override;

    /** Allocates the history buffer for `numSamplesPerChunk`. Call before starting. */
    void prepare (int numSamplesPerChunk = 8192);

    /** Copies the newest `chunkSize` samples (in order) into `out`.
        Returns false until enough audio has been captured. Thread-safe. */
    bool readNewestChunk (std::vector<float>& out);

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;

    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override {}

private:
    std::vector<float> history;       // ring buffer, size = chunkSize
    std::vector<float> monoScratch;   // pre-allocated mono mix buffer
    int chunkSize = 8192;

    std::atomic<int64_t> writePosition { 0 }; // total samples written
    std::atomic<int64_t> available { 0 };     // min(writePosition, chunkSize)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LiveSpectrumSource)
};
} // namespace sv
