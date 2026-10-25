#include "FftEngine.h"

#include <juce_dsp/juce_dsp.h>

#include <cassert>
#include <cmath>
#include <cstring>

namespace sv
{
namespace
{
int fftOrderFor (int fftSize)
{
    int order = 0;
    while ((1 << order) < fftSize)
        ++order;
    return order;
}

// Fills 'output' with the interleaved magnitudes of the packed real FFT
// result for bins 0..numBins-1 (numBins <= fftSize/2 + 1).
void unpackMagnitudes (const float* packed, int fftSize, int numBins, float scale, std::vector<float>& output)
{
    output.resize (static_cast<size_t> (numBins));
    for (int k = 0; k < numBins; ++k)
    {
        const float re = packed[2 * k];
        const float im = packed[2 * k + 1];
        output[static_cast<size_t> (k)] = std::hypot (re, im) * scale;
    }
}
} // namespace

int nextPowerOfTwo (int n)
{
    if (n <= 0)
        return 0;
    int p = 1;
    while (p < n)
        p <<= 1;
    return p;
}

int maxFftOrderForSize (int numSamples)
{
    int order = 0;
    while ((2 << order) <= numSamples)
        ++order;
    return order;
}

RealSpectrum realSpectrum (const float* data, int numSamples, int fftSize, float scale)
{
    assert (numSamples > 0);
    assert (fftSize >= numSamples && (fftSize & (fftSize - 1)) == 0); // power of two

    juce::dsp::FFT fft (fftOrderFor (fftSize));

    // juce::dsp::FFT requires a buffer of 2*fftSize floats; the packed output
    // (bins 0..fftSize/2, real/imag interleaved) is written at the front.
    std::vector<float> buf (static_cast<size_t> (2 * fftSize), 0.0f);
    std::memcpy (buf.data(), data, static_cast<size_t> (numSamples) * sizeof (float));

    fft.performRealOnlyForwardTransform (buf.data());

    RealSpectrum out;
    out.fftSize = fftSize;
    unpackMagnitudes (buf.data(), fftSize, fftSize / 2 + 1, scale, out.magnitudes);
    return out;
}

RealSpectrum oneSidedSpectrum (const float* data, int fftSize, float scale)
{
    return realSpectrum (data, fftSize, fftSize, scale);
}

std::vector<double> fftFrequencies (int fftSize, double sampleRate)
{
    std::vector<double> freqs (static_cast<size_t> (fftSize / 2 + 1));
    for (int k = 0; k <= fftSize / 2; ++k)
        freqs[static_cast<size_t> (k)] = static_cast<double> (k) * sampleRate / static_cast<double> (fftSize);
    return freqs;
}
} // namespace sv
