#include "Recorder.h"

namespace sv
{
Recorder::~Recorder()
{
    stopRecording();
}

void Recorder::startRecording (double fs, double maxSeconds)
{
    stopRecording();

    sampleRate.store (fs, std::memory_order_release);
    const int64_t capacity = static_cast<int64_t> (fs * maxSeconds);
    scratch.assign (static_cast<size_t> (capacity), 0.0f);
    scratchSize.store (capacity, std::memory_order_release);
    maxSamples.store (capacity, std::memory_order_release);
    writePosition.store (0, std::memory_order_release);
    recording.store (true, std::memory_order_release);
}

void Recorder::stopRecording()
{
    recording.store (false, std::memory_order_release);
}

double Recorder::getRecordedSeconds() const noexcept
{
    const double fs = sampleRate.load (std::memory_order_acquire);
    if (fs <= 0.0)
        return 0.0;
    return static_cast<double> (writePosition.load (std::memory_order_acquire)) / fs;
}

std::shared_ptr<const Signal> Recorder::getSignal() const
{
    const int64_t n = writePosition.load (std::memory_order_acquire);
    auto sig = std::make_shared<Signal>();
    sig->sampleRate = sampleRate.load (std::memory_order_acquire);
    sig->samples.assign (scratch.begin(), scratch.begin() + static_cast<ptrdiff_t> (n));
    return sig;
}

void Recorder::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                 int numInputChannels,
                                                 float* const* outputChannelData,
                                                 int numOutputChannels,
                                                 int numSamples,
                                                 const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOutputChannels; ++ch)
        juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);

    if (! recording.load (std::memory_order_acquire) || numInputChannels < 1 || inputChannelData[0] == nullptr)
        return;

    const int64_t capacity = scratchSize.load (std::memory_order_acquire);
    int64_t pos = writePosition.load (std::memory_order_relaxed);

    const float* input = inputChannelData[0];

    // Average multiple input channels into mono, then copy to the scratch buffer.
    for (int n = 0; n < numSamples; ++n)
    {
        if (pos >= capacity)
        {
            recording.store (false, std::memory_order_release);
            break;
        }

        float value = input[n];
        for (int ch = 1; ch < numInputChannels; ++ch)
            value += inputChannelData[ch][n];
        value /= static_cast<float> (numInputChannels);

        scratch[static_cast<size_t> (pos)] = value;
        ++pos;
    }

    writePosition.store (pos, std::memory_order_release);
}
} // namespace sv
