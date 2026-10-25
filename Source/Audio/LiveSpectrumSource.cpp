#include "LiveSpectrumSource.h"

namespace sv
{
LiveSpectrumSource::~LiveSpectrumSource() = default;

void LiveSpectrumSource::prepare (int numSamplesPerChunk)
{
    chunkSize = numSamplesPerChunk;
    history.assign (static_cast<size_t> (chunkSize), 0.0f);
    monoScratch.assign (16384, 0.0f);
    writePosition.store (0, std::memory_order_release);
    available.store (0, std::memory_order_release);
}

void LiveSpectrumSource::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (device != nullptr)
    {
        // Make sure the mono scratch buffer can hold the largest block the
        // device may deliver (no allocation inside the callback).
        const int blockSize = device->getCurrentBufferSizeSamples();
        if (static_cast<int> (monoScratch.size()) < blockSize)
            monoScratch.assign (static_cast<size_t> (blockSize), 0.0f);
    }
}

bool LiveSpectrumSource::readNewestChunk (std::vector<float>& out)
{
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        const int64_t total = writePosition.load (std::memory_order_acquire);
        if (total <= 0)
            return false;

        out.assign (static_cast<size_t> (chunkSize), 0.0f);

        if (total < chunkSize)
        {
            // Not a full window yet: copy what has been captured (the ring has
            // not wrapped, so it is a plain prefix) and zero-pad the rest.
            for (int64_t i = 0; i < total; ++i)
                out[static_cast<size_t> (i)] = history[static_cast<size_t> (i)];
        }
        else
        {
            // The newest `chunkSize` samples are [total - chunkSize, total).
            // Copy them in chronological order, wrapping around the ring.
            const int64_t start = total - chunkSize;
            for (int i = 0; i < chunkSize; ++i)
            {
                const int64_t idx = start + i; // always >= 0 here
                out[static_cast<size_t> (i)] = history[static_cast<size_t> (idx % chunkSize)];
            }
        }

        // If the writer advanced while we copied, retry for a consistent
        // snapshot (converges immediately: the writer advances by one block
        // per callback).
        if (writePosition.load (std::memory_order_acquire) == total)
            return true;
    }

    // Consistency best-effort only; this is a visualisation path.
    return true;
}

void LiveSpectrumSource::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                           int numInputChannels,
                                                           float* const* outputChannelData,
                                                           int numOutputChannels,
                                                           int numSamples,
                                                           const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOutputChannels; ++ch)
        juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);

    if (numInputChannels < 1 || inputChannelData[0] == nullptr
        || numSamples > static_cast<int> (monoScratch.size()))
        return;

    // Mix inputs to mono (pre-allocated scratch).
    for (int n = 0; n < numSamples; ++n)
    {
        float v = inputChannelData[0][n];
        for (int ch = 1; ch < numInputChannels; ++ch)
            v += inputChannelData[ch][n];
        monoScratch[static_cast<size_t> (n)] = v / static_cast<float> (numInputChannels);
    }

    // Append to the history ring. The reader copies the newest chunk; a float
    // write is atomic on the target platforms, and the worst case is a single
    // stale sample in the display (never memory corruption).
    int64_t pos = writePosition.load (std::memory_order_relaxed);
    for (int n = 0; n < numSamples; ++n)
    {
        history[static_cast<size_t> (pos % chunkSize)] = monoScratch[static_cast<size_t> (n)];
        ++pos;
    }

    writePosition.store (pos, std::memory_order_release);
}
} // namespace sv
