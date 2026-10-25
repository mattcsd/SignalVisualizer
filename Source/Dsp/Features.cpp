#include "Features.h"

#include "FftEngine.h"

#include <cassert>
#include <cmath>

namespace sv
{
SteResult shortTimeEnergy (const Signal& signal, int winLengthSamples, int hopLengthSamples,
                           WindowType windowType, float kaiserBeta)
{
    assert (winLengthSamples > 0 && hopLengthSamples > 0);

    SteResult result;
    const int n = static_cast<int> (signal.samples.size());
    const float* x = signal.samples.data();

    if (n < winLengthSamples)
        return result;

    const auto window = makeWindow (windowType, static_cast<size_t> (winLengthSamples), kaiserBeta);

    const int numFrames = 1 + (n - winLengthSamples) / hopLengthSamples;
    result.energyDb.reserve (static_cast<size_t> (numFrames));
    result.times.reserve (static_cast<size_t> (numFrames));

    for (int i = 0; i + winLengthSamples <= n; i += hopLengthSamples)
    {
        double acc = 0.0;
        for (int j = 0; j < winLengthSamples; ++j)
        {
            const float v = x[i + j] * window[static_cast<size_t> (j)];
            acc += static_cast<double> (v) * v;
        }

        const double mean = acc / static_cast<double> (winLengthSamples);
        const double energyDb = 10.0 * std::log10 (mean + 1e-12);

        result.energyDb.push_back (static_cast<float> (energyDb));
        result.times.push_back (static_cast<double> (i + winLengthSamples / 2) / signal.sampleRate);
    }

    return result;
}

double spectralCentroid (const float* segment, int numSamples, double sampleRate)
{
    assert (numSamples > 0);

    const int fftSize = nextPowerOfTwo (numSamples);
    auto spectrum = realSpectrum (segment, numSamples, fftSize);

    double num = 0.0, den = 0.0;
    for (int k = 0; k <= fftSize / 2; ++k)
    {
        const double mag = spectrum.magnitudes[static_cast<size_t> (k)];
        const double power = mag * mag;
        const double freq = static_cast<double> (k) * sampleRate / static_cast<double> (fftSize);
        num += power * freq;
        den += power;
    }

    if (den <= 1e-15)
        return 0.0;
    return num / den;
}

std::vector<double> spectralCentroidCurve (const Signal& signal, int winLengthSamples, int hopLengthSamples)
{
    assert (winLengthSamples > 0 && hopLengthSamples > 0);

    const int n = static_cast<int> (signal.samples.size());
    const float* x = signal.samples.data();
    const int fftSize = nextPowerOfTwo (winLengthSamples);

    std::vector<double> curve;
    if (n < winLengthSamples)
        return curve;

    // librosa.feature.spectral_centroid uses centred frames without windowing.
    const int pad = fftSize / 2;
    const int padded = n + 2 * pad;
    const int numFrames = 1 + (padded - winLengthSamples) / hopLengthSamples;
    curve.reserve (static_cast<size_t> (numFrames));

    std::vector<float> frame (static_cast<size_t> (fftSize));

    for (int f = 0; f < numFrames; ++f)
    {
        const int start = f * hopLengthSamples - pad;
        std::fill (frame.begin(), frame.end(), 0.0f);

        for (int j = 0; j < winLengthSamples; ++j)
        {
            const int s = start + j;
            if (s >= 0 && s < n)
                frame[static_cast<size_t> (j)] = x[s];
        }

        auto spectrum = realSpectrum (frame.data(), winLengthSamples, fftSize);

        double num = 0.0, den = 0.0;
        for (int k = 0; k <= fftSize / 2; ++k)
        {
            const double mag = spectrum.magnitudes[static_cast<size_t> (k)];
            const double power = mag * mag;
            const double freq = static_cast<double> (k) * signal.sampleRate / static_cast<double> (fftSize);
            num += power * freq;
            den += power;
        }

        curve.push_back (den > 1e-15 ? num / den : 0.0);
    }

    return curve;
}
} // namespace sv
