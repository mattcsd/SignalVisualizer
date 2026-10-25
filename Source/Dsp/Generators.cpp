#include "Generators.h"

#include "FftEngine.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <complex>
#include <random>

namespace sv
{
namespace
{
constexpr double twoPi = 6.28318530717958647692528676655900577;

/** Builds the time axis exactly like np.linspace(0, duration, samples, endpoint=False). */
void fillTimeAxis (int samples, double duration, std::vector<double>& time)
{
    time.resize (static_cast<size_t> (samples));
    if (samples == 0)
        return;
    const double step = duration / static_cast<double> (samples);
    for (int i = 0; i < samples; ++i)
        time[static_cast<size_t> (i)] = step * static_cast<double> (i);
}
} // namespace

Signal pureTone (double durationS, double amplitude, double frequencyHz,
                 double phaseRadians, double offset, double sampleRate)
{
    const int samples = std::max (0, static_cast<int> (durationS * sampleRate));
    Signal sig;
    sig.sampleRate = sampleRate;
    sig.samples.resize (static_cast<size_t> (samples));

    std::vector<double> time;
    fillTimeAxis (samples, durationS, time);

    for (int i = 0; i < samples; ++i)
    {
        const double t = time[static_cast<size_t> (i)];
        sig.samples[static_cast<size_t> (i)] = static_cast<float> (
            amplitude * std::cos (twoPi * frequencyHz * t + phaseRadians) + offset);
    }
    return sig;
}

Signal freeAddition (double durationS, const std::vector<double>& frequenciesHz,
                     const std::vector<double>& amplitudes, double sampleRate)
{
    const int samples = std::max (0, static_cast<int> (durationS * sampleRate));
    Signal sig;
    sig.sampleRate = sampleRate;
    sig.samples.assign (static_cast<size_t> (samples), 0.0f);

    std::vector<double> time;
    fillTimeAxis (samples, durationS, time);

    const size_t n = std::min (frequenciesHz.size(), amplitudes.size());
    for (size_t c = 0; c < n; ++c)
    {
        const double f = frequenciesHz[c];
        const double a = amplitudes[c];
        if (f <= 0.0 || a == 0.0)
            continue;

        for (int i = 0; i < samples; ++i)
            sig.samples[static_cast<size_t> (i)] += static_cast<float> (a * std::sin (twoPi * f * time[static_cast<size_t> (i)]));
    }
    return sig;
}

Signal squareWave (double durationS, double amplitude, double frequencyHz,
                   double phaseRadians, double duty, double offset, double sampleRate)
{
    assert (duty > 0.0 && duty <= 1.0);

    const int samples = std::max (0, static_cast<int> (durationS * sampleRate));
    Signal sig;
    sig.sampleRate = sampleRate;
    sig.samples.resize (static_cast<size_t> (samples));

    std::vector<double> time;
    fillTimeAxis (samples, durationS, time);

    const double dutyRad = twoPi * duty;

    for (int i = 0; i < samples; ++i)
    {
        // scipy.signal.square: +1 while (phase) mod 2pi < 2pi*duty, else -1.
        const double phase = twoPi * frequencyHz * time[static_cast<size_t> (i)] + phaseRadians;
        const double wrapped = std::fmod (phase, twoPi);
        const double y = (wrapped < dutyRad) ? 1.0 : -1.0;
        sig.samples[static_cast<size_t> (i)] = static_cast<float> (amplitude * y + offset);
    }
    return sig;
}

Signal sawtoothWave (double durationS, double amplitude, double frequencyHz,
                     double phaseRadians, double width, double offset, double sampleRate)
{
    assert (width > 0.0 && width <= 1.0);

    const int samples = std::max (0, static_cast<int> (durationS * sampleRate));
    Signal sig;
    sig.sampleRate = sampleRate;
    sig.samples.resize (static_cast<size_t> (samples));

    std::vector<double> time;
    fillTimeAxis (samples, durationS, time);

    const double periodScaled = twoPi * width;

    for (int i = 0; i < samples; ++i)
    {
        // scipy.signal.sawtooth(t, width) = 2*(t/(2pi*width) - floor(t/(2pi*width) + 1/2))
        const double phase = twoPi * frequencyHz * time[static_cast<size_t> (i)] + phaseRadians;
        const double q = phase / periodScaled;
        const double y = 2.0 * (q - std::floor (q + 0.5));
        sig.samples[static_cast<size_t> (i)] = static_cast<float> (amplitude * y + offset);
    }
    return sig;
}

//==============================================================================
std::vector<float> powerLawNoise (double beta, int numSamples, uint32_t seed)
{
    if (numSamples <= 0)
        return {};

    std::mt19937 gen (seed);
    std::normal_distribution<float> gauss (0.0f, 1.0f);

    // White Gaussian noise.
    std::vector<float> x (static_cast<size_t> (numSamples));
    for (auto& v : x)
        v = gauss (gen);

    if (beta == 0.0)
    {
        // White: standard-normalise like colorednoise.
        double mean = 0.0, var = 0.0;
        for (float v : x)
            mean += v;
        mean /= static_cast<double> (numSamples);
        for (float v : x)
            var += (v - mean) * (v - mean);
        var /= static_cast<double> (numSamples);
        const float std = static_cast<float> (std::sqrt (var));
        if (std > 0.0f)
            for (auto& v : x)
                v /= std;
        return x;
    }

    // Frequency-domain shaping: X *= f^(-beta/2), f = max(bin, 1).
    const int fftSize = nextPowerOfTwo (numSamples);

    std::vector<float> buf (static_cast<size_t> (2 * fftSize), 0.0f);
    std::copy (x.begin(), x.end(), buf.begin());

    int order = 0;
    while ((1 << order) < fftSize)
        ++order;
    juce::dsp::FFT fft (order);

    using ComplexF = juce::dsp::Complex<float>;
    std::vector<ComplexF> in (static_cast<size_t> (fftSize)), out (static_cast<size_t> (fftSize));

    for (int i = 0; i < fftSize; ++i)
        in[static_cast<size_t> (i)] = { buf[static_cast<size_t> (2 * i)], buf[static_cast<size_t> (2 * i + 1)] };

    // Complex forward transform.
    fft.perform (in.data(), out.data(), false);

    const double halfBeta = beta / 2.0;
    for (int k = 0; k <= fftSize / 2; ++k)
    {
        const int bin = std::max (1, k);
        const double scale = std::pow (static_cast<double> (bin), -halfBeta);
        out[static_cast<size_t> (k)] *= static_cast<float> (scale);

        // Keep conjugate symmetry so the inverse transform yields a real signal.
        if (k > 0 && k < fftSize / 2)
            out[static_cast<size_t> (fftSize - k)] = std::conj (out[static_cast<size_t> (k)]);
    }

    // Complex inverse transform.
    fft.perform (out.data(), in.data(), true);

    // Scale by 1/N (juce::dsp::FFT inverse is unnormalised).
    const float invN = 1.0f / static_cast<float> (fftSize);
    for (int i = 0; i < numSamples; ++i)
        x[static_cast<size_t> (i)] = in[static_cast<size_t> (i)].real() * invN;

    // Normalise to unit standard deviation (colorednoise behaviour).
    double mean = 0.0, var = 0.0;
    for (float v : x)
        mean += v;
    mean /= static_cast<double> (numSamples);
    for (float v : x)
        var += (v - mean) * (v - mean);
    var /= static_cast<double> (numSamples);
    const float std = static_cast<float> (std::sqrt (var));
    if (std > 0.0f)
        for (auto& v : x)
            v /= std;

    return x;
}

Signal noise (NoiseType type, double durationS, double amplitude, double sampleRate, uint32_t seed)
{
    const int samples = std::max (0, static_cast<int> (durationS * sampleRate));

    double beta = 0.0;
    switch (type)
    {
        case NoiseType::white: beta = 0.0; break;
        case NoiseType::pink:  beta = 1.0; break;
        case NoiseType::brown: beta = 2.0; break;
    }

    auto raw = powerLawNoise (beta, samples, seed);

    // Normalise to unit peak (plot_noise: noise / max(abs(noise))).
    float peak = 0.0f;
    for (float v : raw)
        peak = std::max (peak, std::abs (v));

    Signal sig;
    sig.sampleRate = sampleRate;
    sig.samples.resize (raw.size());
    if (peak > 0.0f)
    {
        for (size_t i = 0; i < raw.size(); ++i)
            sig.samples[i] = static_cast<float> (amplitude) * raw[i] / peak;
    }
    return sig;
}
} // namespace sv
