#include "Spectrogram.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace sv
{
std::vector<float> amplitudeToDb (const std::vector<float>& magnitudes, float ref,
                                  float amin, float topDb)
{
    const float refDb = 20.0f * std::log10 (std::max (amin, ref));

    std::vector<float> db (magnitudes.size());
    for (size_t i = 0; i < magnitudes.size(); ++i)
        db[i] = 20.0f * std::log10 (std::max (amin, magnitudes[i])) - refDb;

    if (topDb > 0.0f)
    {
        const float maxDb = *std::max_element (db.begin(), db.end());
        const float minDb = maxDb - topDb;
        for (auto& v : db)
            v = std::max (v, minDb);
    }
    return db;
}

std::vector<float> amplitudeToDb (const StftResult& stft, float amin, float topDb)
{
    // ref = np.max of the magnitudes
    float ref = 0.0f;
    for (float m : stft.magnitudes)
        ref = std::max (ref, m);
    return amplitudeToDb (stft.magnitudes, ref, amin, topDb);
}

std::vector<float> powerToDb (const std::vector<float>& power, float amin, float topDb)
{
    std::vector<float> db (power.size());
    float ref = 0.0f;
    for (float p : power)
        ref = std::max (ref, p);

    const float refDb = 10.0f * std::log10 (std::max (amin, ref));
    for (size_t i = 0; i < power.size(); ++i)
        db[i] = 10.0f * std::log10 (std::max (amin, power[i])) - refDb;

    if (topDb > 0.0f)
    {
        const float maxDb = *std::max_element (db.begin(), db.end());
        const float minDb = maxDb - topDb;
        for (auto& v : db)
            v = std::max (v, minDb);
    }
    return db;
}

//==============================================================================
double hzToMel (double hz)
{
    // librosa.hz_to_mel (Slaney)
    constexpr double fSp = 200.0 / 3.0;
    constexpr double minLogHz = 1000.0;
    const double minLogMel = (minLogHz - 0.0) / fSp;
    const double logStep = std::log (6.4) / 27.0;

    const double mel = hz / fSp;
    if (hz >= minLogHz)
        return minLogMel + std::log (hz / minLogHz) / logStep;
    return mel;
}

double melToHz (double mel)
{
    constexpr double fSp = 200.0 / 3.0;
    constexpr double minLogHz = 1000.0;
    const double minLogMel = (minLogHz - 0.0) / fSp;
    const double logStep = std::log (6.4) / 27.0;

    if (mel >= minLogMel)
        return minLogHz * std::exp (logStep * (mel - minLogMel));
    return fSp * mel;
}

std::vector<double> melFrequencies (int n, double fmin, double fmax)
{
    const double minMel = hzToMel (fmin);
    const double maxMel = hzToMel (fmax);

    std::vector<double> freqs (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
    {
        const double mel = minMel + (maxMel - minMel) * static_cast<double> (i) / static_cast<double> (n - 1);
        freqs[static_cast<size_t> (i)] = melToHz (mel);
    }
    return freqs;
}

std::vector<float> melFilterbank (int nMel, int nfft, double sampleRate, double fmin, double fmax)
{
    assert (nMel > 0);
    const int nBins = nfft / 2 + 1;

    // librosa.mel_frequencies(n_mels + 2, fmin, fmax)
    const auto melF = melFrequencies (nMel + 2, fmin, fmax);

    std::vector<double> fftFreqs (static_cast<size_t> (nBins));
    for (int k = 0; k < nBins; ++k)
        fftFreqs[static_cast<size_t> (k)] = static_cast<double> (k) * sampleRate / static_cast<double> (nfft);

    std::vector<float> weights (static_cast<size_t> (nMel) * static_cast<size_t> (nBins), 0.0f);

    // librosa.filters.mel
    std::vector<double> fdiff (static_cast<size_t> (nMel) + 1);
    for (int i = 0; i < nMel + 1; ++i)
        fdiff[static_cast<size_t> (i)] = melF[static_cast<size_t> (i) + 1] - melF[static_cast<size_t> (i)];

    for (int m = 0; m < nMel; ++m)
    {
        for (int k = 0; k < nBins; ++k)
        {
            // librosa.filters.mel: lower = (f[k] - melF[m]) / fdiff[m],
            //                      upper = (melF[m+2] - f[k]) / fdiff[m+1].
            const double lower = (fftFreqs[static_cast<size_t> (k)] - melF[static_cast<size_t> (m)]) / fdiff[static_cast<size_t> (m)];
            const double upper = (melF[static_cast<size_t> (m) + 2] - fftFreqs[static_cast<size_t> (k)]) / fdiff[static_cast<size_t> (m) + 1];
            weights[static_cast<size_t> (m) * static_cast<size_t> (nBins) + static_cast<size_t> (k)]
                = static_cast<float> (std::max (0.0, std::min (lower, upper)));
        }

        // Slaney normalisation: enorm = 2 / (melF[m+2] - melF[m])
        const double enorm = 2.0 / (melF[static_cast<size_t> (m) + 2] - melF[static_cast<size_t> (m)]);
        for (int k = 0; k < nBins; ++k)
            weights[static_cast<size_t> (m) * static_cast<size_t> (nBins) + static_cast<size_t> (k)] *= static_cast<float> (enorm);
    }

    return weights;
}

//==============================================================================
static std::vector<double> linearFreqEdges (int nfft, double sampleRate)
{
    const int nBins = nfft / 2 + 1;
    std::vector<double> edges (static_cast<size_t> (nBins) + 1);
    for (int k = 0; k <= nBins; ++k)
        edges[static_cast<size_t> (k)] = static_cast<double> (k) * sampleRate / static_cast<double> (nfft);
    return edges;
}

SpectrogramResult spectrogramLinear (const Signal& signal, const StftParams& params,
                                     int winLengthSamples, int hopLengthSamples)
{
    auto stft = computeStft (signal, winLengthSamples, hopLengthSamples, params.nfft,
                             params.windowType, params.kaiserBeta);

    SpectrogramResult result;
    result.numBins = stft.numBins;
    result.numFrames = stft.numFrames;
    result.nfft = stft.nfft;
    result.sampleRate = signal.sampleRate;
    result.mel = false;
    result.dbValues = amplitudeToDb (stft);
    result.timeEdges = stft.timeEdges();
    result.freqEdges = linearFreqEdges (params.nfft, signal.sampleRate);
    return result;
}

SpectrogramResult spectrogramMel (const Signal& signal, const StftParams& params,
                                  int winLengthSamples, int hopLengthSamples, int nMel)
{
    auto stft = computeStft (signal, winLengthSamples, hopLengthSamples, params.nfft,
                             params.windowType, params.kaiserBeta);

    const double fmin = params.minFrequencyHz;
    const double fmax = params.maxFrequencyHz > 0.0 ? params.maxFrequencyHz : signal.sampleRate / 2.0;

    auto filterbank = melFilterbank (nMel, params.nfft, signal.sampleRate, fmin, fmax);

    // S = melBasis @ |D|^2 (power spectrogram)
    const int nBins = stft.numBins;
    std::vector<float> power (static_cast<size_t> (nMel) * static_cast<size_t> (stft.numFrames), 0.0f);

    for (int f = 0; f < stft.numFrames; ++f)
    {
        const float* mag = stft.frame (f);
        float* out = power.data() + static_cast<size_t> (f) * static_cast<size_t> (nMel);
        for (int m = 0; m < nMel; ++m)
        {
            const float* row = filterbank.data() + static_cast<size_t> (m) * static_cast<size_t> (nBins);
            float acc = 0.0f;
            for (int k = 0; k < nBins; ++k)
            {
                const float magSq = mag[k] * mag[k];
                acc += row[k] * magSq;
            }
            out[m] = acc;
        }
    }

    SpectrogramResult result;
    result.numBins = nMel;
    result.numFrames = stft.numFrames;
    result.nfft = stft.nfft;
    result.sampleRate = signal.sampleRate;
    result.mel = true;
    result.dbValues = powerToDb (power);
    result.timeEdges = stft.timeEdges();

    // Mel band edges in Hz: librosa.mel_frequencies(n_mels + 2, fmin, fmax)
    result.freqEdges = melFrequencies (nMel + 2, fmin, fmax);
    return result;
}
} // namespace sv
