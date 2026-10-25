#include "Stft.h"

#include "FftEngine.h"

#include <juce_dsp/juce_dsp.h>

#include <cassert>
#include <cstring>

namespace sv
{
std::vector<double> StftResult::frameTimes() const
{
    std::vector<double> t (static_cast<size_t> (numFrames));
    for (int i = 0; i < numFrames; ++i)
        t[static_cast<size_t> (i)] = static_cast<double> (hopLength) * static_cast<double> (i) / sampleRate;
    return t;
}

std::vector<double> StftResult::timeEdges() const
{
    // Bin edges at hop*i / sampleRate. librosa (center=True) places the frame
    // *centres* on these times and extends the first/last bins half a hop past
    // the signal; we instead use them as bin edges so the axis runs exactly
    // from 0 to the signal duration.
    std::vector<double> t (static_cast<size_t> (numFrames) + 1);
    for (int i = 0; i <= numFrames; ++i)
        t[static_cast<size_t> (i)] = static_cast<double> (hopLength) * static_cast<double> (i) / sampleRate;
    return t;
}

std::vector<double> StftResult::binFrequencies() const
{
    std::vector<double> f (static_cast<size_t> (numBins));
    for (int k = 0; k < numBins; ++k)
        f[static_cast<size_t> (k)] = static_cast<double> (k) * sampleRate / static_cast<double> (nfft);
    return f;
}

StftResult computeStft (const Signal& signal,
                        int winLengthSamples, int hopLengthSamples, int nfft,
                        WindowType windowType, float kaiserBeta)
{
    return computeStft (signal.samples.data(), static_cast<int> (signal.samples.size()),
                        signal.sampleRate, winLengthSamples, hopLengthSamples, nfft,
                        windowType, kaiserBeta);
}

StftResult computeStft (const float* samples, int numSamples, double sampleRate,
                        int winLengthSamples, int hopLengthSamples, int nfft,
                        WindowType windowType, float kaiserBeta)
{
    assert (numSamples >= 0);
    assert (winLengthSamples > 0 && hopLengthSamples > 0);
    assert (nfft > 0 && (nfft & (nfft - 1)) == 0);

    // Defensive clamp: the UI validates NFFT >= window size, but never let a
    // bad combination overflow the FFT work buffer (this caused a heap
    // corruption crash when NFFT was smaller than the window).
    const int winUsed = juce::jmin (winLengthSamples, nfft);

    StftResult result;
    result.nfft = nfft;
    result.hopLength = hopLengthSamples;
    result.winLength = winLengthSamples;
    result.sampleRate = sampleRate;
    result.numBins = nfft / 2 + 1;

    // Centering: pad by nfft/2 on each side (librosa center=True, pad_mode constant).
    const int pad = nfft / 2;
    const int paddedLength = numSamples + 2 * pad;

    if (paddedLength < winUsed)
    {
        // Signal shorter than one frame: still produce one frame (librosa
        // produces frames as long as there is at least one sample of overlap).
        result.numFrames = 1;
        result.magnitudes.resize (static_cast<size_t> (result.numBins));

        std::vector<float> frame (static_cast<size_t> (nfft), 0.0f);
        const int copy = std::min (numSamples, winUsed);
        if (copy > 0)
            std::memcpy (frame.data(), samples, static_cast<size_t> (copy) * sizeof (float));

        const auto window = makeWindow (windowType, static_cast<size_t> (winLengthSamples), kaiserBeta);
        for (int i = 0; i < copy; ++i)
            frame[static_cast<size_t> (i)] *= window[static_cast<size_t> (i)];

        auto spectrum = oneSidedSpectrum (frame.data(), nfft, 1.0f);
        std::memcpy (result.magnitudes.data(), spectrum.magnitudes.data(),
                     static_cast<size_t> (result.numBins) * sizeof (float));
        return result;
    }

    result.numFrames = 1 + (paddedLength - winUsed) / hopLengthSamples;
    result.magnitudes.resize (static_cast<size_t> (result.numFrames) * static_cast<size_t> (result.numBins));

    const auto window = makeWindow (windowType, static_cast<size_t> (winLengthSamples), kaiserBeta);

    juce::dsp::FFT fft ([] (int size) {
        int order = 0;
        while ((1 << order) < size)
            ++order;
        return order;
    }(nfft));

    std::vector<float> work (static_cast<size_t> (2 * nfft), 0.0f);

    for (int f = 0; f < result.numFrames; ++f)
    {
        const int frameStart = f * hopLengthSamples - pad;

        std::fill (work.begin(), work.end(), 0.0f);

        // Copy the (windowed) signal samples that overlap this frame.
        for (int i = 0; i < winUsed; ++i)
        {
            const int src = frameStart + i;
            if (src >= 0 && src < numSamples)
                work[static_cast<size_t> (i)] = samples[src] * window[static_cast<size_t> (i)];
        }

        fft.performRealOnlyForwardTransform (work.data());

        auto* out = result.magnitudes.data() + static_cast<size_t> (f) * static_cast<size_t> (result.numBins);
        for (int k = 0; k < result.numBins; ++k)
            out[k] = std::hypot (work[static_cast<size_t> (2 * k)], work[static_cast<size_t> (2 * k + 1)]);
    }

    return result;
}
} // namespace sv
