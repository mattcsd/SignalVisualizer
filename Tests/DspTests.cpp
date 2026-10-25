#include "TestRunner.h"

#include "Dsp/Features.h"
#include "Dsp/FftEngine.h"
#include "Dsp/Filter.h"
#include "Dsp/Generators.h"
#include "Dsp/PitchDetector.h"
#include "Dsp/Spectrogram.h"
#include "Dsp/Stft.h"
#include "Dsp/WindowFunctions.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <random>

using namespace sv;

namespace
{
constexpr double pi = 3.14159265358979323846264338327950288;

/** Naive DFT for independent verification of the FFT implementation. */
std::vector<std::complex<double>> naiveDft (const std::vector<float>& x)
{
    const size_t n = x.size();
    std::vector<std::complex<double>> out (n);
    for (size_t k = 0; k < n; ++k)
    {
        std::complex<double> acc (0.0, 0.0);
        for (size_t j = 0; j < n; ++j)
            acc += std::complex<double> (x[j], 0.0) * std::exp (std::complex<double> (0.0, -2.0 * pi * static_cast<double> (k * j) / static_cast<double> (n)));
        out[k] = acc;
    }
    return out;
}

/** Direct STFT computation for cross-checking computeStft framing/windowing. */
std::vector<std::vector<double>> naiveStft (const std::vector<float>& x, int winLen, int hop, int nfft,
                                            const std::vector<float>& window, double /*sr*/)
{
    std::vector<std::vector<double>> frames;
    const int pad = nfft / 2;
    const int numSamples = static_cast<int> (x.size());
    const int padded = numSamples + 2 * pad;
    const int numFrames = padded >= winLen ? 1 + (padded - winLen) / hop : 1;

    for (int f = 0; f < numFrames; ++f)
    {
        const int start = f * hop - pad;
        std::vector<float> frame (static_cast<size_t> (nfft), 0.0f);
        for (int i = 0; i < winLen; ++i)
        {
            const int s = start + i;
            if (s >= 0 && s < numSamples)
                frame[static_cast<size_t> (i)] = x[static_cast<size_t> (s)] * window[static_cast<size_t> (i)];
        }

        const auto spec = naiveDft (frame);
        std::vector<double> mags (static_cast<size_t> (nfft / 2 + 1));
        for (int k = 0; k <= nfft / 2; ++k)
            mags[static_cast<size_t> (k)] = std::abs (spec[static_cast<size_t> (k)]);
        frames.push_back (std::move (mags));
    }
    return frames;
}
} // namespace

// =============================================================================
// Window functions (reference values generated with NumPy)
// =============================================================================
TEST (windows_match_numpy)
{
    {
        auto w = makeWindow (WindowType::bartlett, 5);
        CHECK_NEAR (w[0], 0.0, 1e-6);
        CHECK_NEAR (w[1], 0.5, 1e-6);
        CHECK_NEAR (w[2], 1.0, 1e-6);
        CHECK_NEAR (w[3], 0.5, 1e-6);
        CHECK_NEAR (w[4], 0.0, 1e-6);
    }
    {
        auto w = makeWindow (WindowType::blackman, 5);
        CHECK_NEAR (w[0], 0.0, 1e-6);
        CHECK_NEAR (w[1], 0.34, 1e-6);
        CHECK_NEAR (w[2], 1.0, 1e-6);
        CHECK_NEAR (w[3], 0.34, 1e-6);
        CHECK_NEAR (w[4], 0.0, 1e-6);
    }
    {
        auto w = makeWindow (WindowType::hamming, 5);
        CHECK_NEAR (w[0], 0.08, 1e-6);
        CHECK_NEAR (w[1], 0.54, 1e-6);
        CHECK_NEAR (w[2], 1.0, 1e-6);
        CHECK_NEAR (w[3], 0.54, 1e-6);
        CHECK_NEAR (w[4], 0.08, 1e-6);
    }
    {
        auto w = makeWindow (WindowType::hanning, 5);
        CHECK_NEAR (w[0], 0.0, 1e-6);
        CHECK_NEAR (w[1], 0.5, 1e-6);
        CHECK_NEAR (w[2], 1.0, 1e-6);
        CHECK_NEAR (w[3], 0.5, 1e-6);
        CHECK_NEAR (w[4], 0.0, 1e-6);
    }
    {
        auto w = makeWindow (WindowType::kaiser, 5, 14.0f);
        CHECK_NEAR (w[0], 7.726866835270368e-06, 1e-6);
        CHECK_NEAR (w[1], 0.16493218754795194, 1e-6);
        CHECK_NEAR (w[2], 1.0, 1e-6);
        CHECK_NEAR (w[3], 0.16493218754795194, 1e-6);
        CHECK_NEAR (w[4], 7.726866835270368e-06, 1e-6);
    }
    {
        auto w = makeWindow (WindowType::kaiser, 8, 8.6f);
        const double expected[] = { 0.0013325139979024198, 0.09113651292826536, 0.45964377459338085,
                                    0.9204615832581574, 0.9204615832581574, 0.45964377459338085,
                                    0.09113651292826536, 0.0013325139979024198 };
        for (int i = 0; i < 8; ++i)
            CHECK_NEAR (w[static_cast<size_t> (i)], expected[i], 1e-6);
    }
    {
        // N == 1 edge case: all windows are { 1 }.
        for (auto t : { WindowType::bartlett, WindowType::blackman, WindowType::hamming,
                        WindowType::hanning, WindowType::kaiser })
        {
            auto w = makeWindow (t, 1, 14.0f);
            CHECK_EQ (w.size(), size_t (1));
            CHECK_NEAR (w[0], 1.0, 1e-6);
        }
    }
}

// =============================================================================
// FFT
// =============================================================================
TEST (fft_matches_numpy_rfft)
{
    const float data[] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    auto spectrum = realSpectrum (data, 8, 8);

    const double expected[] = { 36.0, 10.452503719011013, 5.656854249492381, 4.329568801169575, 4.0 };
    CHECK_EQ (spectrum.fftSize, 8);
    CHECK_EQ (spectrum.magnitudes.size(), size_t (5));
    for (size_t i = 0; i < 5; ++i)
        CHECK_NEAR (spectrum.magnitudes[i], expected[i], 1e-5);
}

TEST (fft_matches_naive_dft)
{
    std::mt19937 gen (42);
    std::uniform_real_distribution<float> dist (-1.0f, 1.0f);

    std::vector<float> x (64);
    for (auto& v : x)
        v = dist (gen);

    const auto spectrum = realSpectrum (x.data(), 64, 64);
    const auto dft = naiveDft (x);

    for (int k = 0; k <= 32; ++k)
        CHECK_NEAR (spectrum.magnitudes[static_cast<size_t> (k)], std::abs (dft[static_cast<size_t> (k)]), 1e-3);
}

TEST (fft_zero_padding_spectrum)
{
    // 440 Hz sine, fs 44100, 16384-point FFT: peak bin must be near 440 Hz.
    constexpr double fs = 44100.0;
    constexpr int n = 16384;
    constexpr int nfft = 16384;

    std::vector<float> x (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t> (i)] = std::sin (2.0 * pi * 440.0 * i / fs);

    auto spectrum = realSpectrum (x.data(), n, nfft);

    int peakBin = 0;
    for (int k = 1; k <= nfft / 2; ++k)
        if (spectrum.magnitudes[static_cast<size_t> (k)] > spectrum.magnitudes[static_cast<size_t> (peakBin)])
            peakBin = k;

    const double freq = static_cast<double> (peakBin) * fs / nfft;
    CHECK_NEAR (freq, 440.0, 2.0 * fs / nfft); // within a couple of bins
}

// =============================================================================
// STFT
// =============================================================================
TEST (stft_matches_naive_implementation)
{
    constexpr double fs = 8000.0;
    constexpr int n = 4000;
    constexpr int winLen = 256;
    constexpr int hop = 128;
    constexpr int nfft = 256;

    std::mt19937 gen (7);
    std::uniform_real_distribution<float> dist (-1.0f, 1.0f);
    std::vector<float> x (static_cast<size_t> (n));
    for (auto& v : x)
        v = dist (gen);

    const auto window = makeWindow (WindowType::hamming, winLen);
    const auto reference = naiveStft (x, winLen, hop, nfft, window, fs);
    const auto result = computeStft (x.data(), n, fs, winLen, hop, nfft, WindowType::hamming);

    CHECK_EQ (result.numFrames, static_cast<int> (reference.size()));
    CHECK_EQ (result.numBins, nfft / 2 + 1);

    for (int f = 0; f < result.numFrames; ++f)
        for (int k = 0; k < result.numBins; ++k)
            CHECK_NEAR (result.frame (f)[k], reference[static_cast<size_t> (f)][static_cast<size_t> (k)], 1e-3);

    // Frame times: hop * f / fs
    auto times = result.frameTimes();
    CHECK_EQ (times.size(), reference.size());
    for (size_t f = 0; f < times.size(); ++f)
        CHECK_NEAR (times[f], hop * static_cast<double> (f) / fs, 1e-12);

    // Frequency bins
    auto freqs = result.binFrequencies();
    CHECK_EQ (freqs.size(), static_cast<size_t> (nfft / 2 + 1));
    CHECK_NEAR (freqs[1], fs / nfft, 1e-9);
    CHECK_NEAR (freqs.back(), fs / 2.0, 1e-9);
}

// =============================================================================
// Spectrogram / mel
// =============================================================================
TEST (amplitude_to_db_matches_librosa_convention)
{
    const std::vector<float> mags { 1.0f, 0.5f, 0.25f };
    auto db = amplitudeToDb (mags, 1.0f);
    CHECK_NEAR (db[0], 0.0, 1e-4);
    CHECK_NEAR (db[1], -6.0206, 1e-3);
    CHECK_NEAR (db[2], -12.0412, 1e-3);

    // ref = max => peak at 0 dB (librosa amplitude_to_db(ref=np.max))
    auto dbRef = amplitudeToDb (mags, 1.0f);
    CHECK_NEAR (*std::max_element (dbRef.begin(), dbRef.end()), 0.0, 1e-4);

    // topDb clipping: values below max-80 are clamped
    std::vector<float> quiet { 1.0f, 1e-6f, 1e-9f };
    auto dbClip = amplitudeToDb (quiet, 1.0f);
    CHECK_NEAR (*std::min_element (dbClip.begin(), dbClip.end()), -80.0, 1e-4);
}

TEST (mel_scale_roundtrip)
{
    for (double hz : { 0.0, 100.0, 440.0, 1000.0, 5000.0, 20000.0 })
        CHECK_NEAR (melToHz (hzToMel (hz)), hz, 1e-9);
}

TEST (mel_filterbank_matches_reference)
{
    const int nMel = 8, nfft = 64;
    const double fs = 8000.0, fmin = 100.0, fmax = 4000.0;

    auto weights = melFilterbank (nMel, nfft, fs, fmin, fmax);
    CHECK_EQ (weights.size(), size_t (nMel) * size_t (nfft / 2 + 1));

    const double row0[] = { 0.0, 0.0004020520618924424, 0.0024123123713546543, 0.003597921686913267,
                            0.0015876613774510545 };
    const double row7[] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0,
                            0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.000192146146397507, 0.00041377075789893723,
                            0.0006353953694003675, 0.0008570199809017976, 0.0010786445924032277,
                            0.0011995896123440685, 0.0010282196677234873, 0.000856849723102906,
                            0.0006854797784823247, 0.0005141098338617437, 0.00034273988924116237,
                            0.00017136994462058118, 0.0 };

    for (int k = 0; k < 5; ++k)
        CHECK_NEAR (weights[static_cast<size_t> (k)], row0[k], 1e-9);
    for (int k = 0; k < 33; ++k)
        CHECK_NEAR (weights[7 * 33 + static_cast<size_t> (k)], row7[k], 1e-9);

    // Non-negativity and bounded support per row.
    for (float w : weights)
        CHECK (w >= 0.0f);
}

TEST (spectrogram_linear_peak_frequency)
{
    // 1 kHz sine at 8 kHz -> spectrogram maximum should sit at the 1 kHz bin.
    constexpr double fs = 8000.0;
    constexpr int n = 16000;
    Signal sig;
    sig.sampleRate = fs;
    sig.samples.resize (n);
    for (int i = 0; i < n; ++i)
        sig.samples[static_cast<size_t> (i)] = std::sin (2.0 * pi * 1000.0 * i / fs);

    StftParams params;
    params.windowSizeSeconds = 0.064; // 512 samples
    params.overlapSeconds = 0.032;    // 256 samples
    params.nfft = 1024;

    const int winLen = 512, hop = 256;
    auto spec = spectrogramLinear (sig, params, winLen, hop);

    CHECK_EQ (spec.numFrames, 1 + (n + 1024 - 512) / 256);
    CHECK_EQ (spec.numBins, 1024 / 2 + 1);

    // Peak bin across all frames.
    int peakBin = 0;
    for (int f = 0; f < spec.numFrames; ++f)
        for (int k = 1; k < spec.numBins; ++k)
            if (spec.frame (f)[k] > spec.frame (f)[peakBin])
                peakBin = k;

    const double freq = static_cast<double> (peakBin) * fs / 1024.0;
    CHECK_NEAR (freq, 1000.0, fs / 1024.0);
    // Peak must be at 0 dB.
    float maxDb = -1000.0f;
    for (float v : spec.dbValues)
        maxDb = std::max (maxDb, v);
    CHECK_NEAR (maxDb, 0.0, 1e-4);
}

TEST (spectrogram_matches_numpy_reference)
{
    // Reference values generated by tools/reference_gen.py (pure numpy,
    // replicating librosa.stft center=True + amplitude/power_to_db with
    // ref=np.max + Slaney mel filterbank).
    constexpr double fs = 8000.0;
    constexpr int n = 8000;
    Signal sig;
    sig.sampleRate = fs;
    sig.samples.resize (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        sig.samples[static_cast<size_t> (i)] = 0.8f * std::sin (2.0 * pi * 440.0 * i / fs);

    StftParams params;
    params.windowSizeSeconds = 0.064; // 512 samples
    params.overlapSeconds = 0.032;    // 256 samples
    params.nfft = 1024;
    params.windowType = WindowType::hanning;
    params.minFrequencyHz = 0.0;
    params.maxFrequencyHz = 4000.0;

    const int winLen = 512, hop = 256;

    const auto lin = spectrogramLinear (sig, params, winLen, hop);
    CHECK_EQ (lin.numFrames, 34);
    CHECK_EQ (lin.numBins, 513);
    CHECK_EQ (lin.timeEdges.size(), size_t (35));
    CHECK_EQ (lin.freqEdges.size(), size_t (514));

    // frame 3, bins [10, 20, 40]
    CHECK_NEAR (lin.frame (3)[10], -80.0, 1e-3);
    CHECK_NEAR (lin.frame (3)[20], -80.0, 1e-3);
    CHECK_NEAR (lin.frame (3)[40], -71.50113263508273, 0.01);
    // frame 30, bins [10, 20, 40]
    CHECK_NEAR (lin.frame (30)[10], -80.0, 1e-3);
    CHECK_NEAR (lin.frame (30)[20], -80.0, 1e-3);
    CHECK_NEAR (lin.frame (30)[40], -71.4861619499182, 0.01);

    float linMax = -1000.0f;
    for (float v : lin.dbValues)
        linMax = std::max (linMax, v);
    CHECK_NEAR (linMax, 0.0, 1e-4);

    const auto mel = spectrogramMel (sig, params, winLen, hop, 32);
    CHECK_EQ (mel.numFrames, 34);
    CHECK_EQ (mel.numBins, 32);
    CHECK_EQ (mel.freqEdges.size(), size_t (34)); // 32 bands + 2 edges

    // frame 3, bands [0, 8, 16, 31]
    CHECK_NEAR (mel.frame (3)[0], -75.47848992659664, 0.01);
    CHECK_NEAR (mel.frame (3)[8], -71.29592153666695, 0.01);
    CHECK_NEAR (mel.frame (3)[16], -75.47848992659664, 0.01);
    CHECK_NEAR (mel.frame (3)[31], -75.47848992659664, 0.01);
    // frame 30, bands [0, 8, 16, 31]
    CHECK_NEAR (mel.frame (30)[0], -75.47848992659664, 0.01);
    CHECK_NEAR (mel.frame (30)[8], -71.2720519022779, 0.01);
    CHECK_NEAR (mel.frame (30)[16], -75.47848992659664, 0.01);
    CHECK_NEAR (mel.frame (30)[31], -75.47848992659664, 0.01);

    float melMax = -1000.0f;
    for (float v : mel.dbValues)
        melMax = std::max (melMax, v);
    CHECK_NEAR (melMax, 0.0, 1e-4);
}

// =============================================================================
// Pitch estimation
// =============================================================================
TEST (yin_detects_pure_tone_frequencies)
{
    constexpr double fs = 44100.0;
    const int n = static_cast<int> (fs); // 1 second

    for (double target : { 110.0, 220.0, 440.0, 880.0 })
    {
        Signal sig;
        sig.sampleRate = fs;
        sig.samples.resize (static_cast<size_t> (n));
        for (int i = 0; i < n; ++i)
            sig.samples[static_cast<size_t> (i)] = 0.8f * std::sin (2.0 * pi * target * i / fs);

        auto result = yin (sig, 75.0, 1200.0, 2048, 512);

        // Take the median of voiced frames.
        std::vector<float> voicedF0;
        for (size_t i = 0; i < result.f0Hz.size(); ++i)
            if (result.voiced[i])
                voicedF0.push_back (result.f0Hz[i]);

        CHECK (voicedF0.size() > static_cast<size_t> (result.f0Hz.size() / 2));

        std::sort (voicedF0.begin(), voicedF0.end());
        const float median = voicedF0[voicedF0.size() / 2];
        CHECK_NEAR (median, target, std::max (1.0, target * 0.01)); // within ~1%
    }
}

TEST (autocorrelation_detects_pure_tone)
{
    constexpr double fs = 44100.0;
    const int n = static_cast<int> (fs);
    Signal sig;
    sig.sampleRate = fs;
    sig.samples.resize (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        sig.samples[static_cast<size_t> (i)] = std::sin (2.0 * pi * 440.0 * i / fs);

    auto result = autocorrelationPitch (sig, 75.0, 1200.0, 2048, 512);
    std::vector<float> f0s;
    for (size_t i = 0; i < result.f0Hz.size(); ++i)
        if (result.voiced[i])
            f0s.push_back (result.f0Hz[i]);

    CHECK (f0s.size() > 10);
    std::sort (f0s.begin(), f0s.end());
    CHECK_NEAR (f0s[f0s.size() / 2], 440.0, 10.0);
}

TEST (yin_returns_no_pitch_for_silence)
{
    Signal sig;
    sig.sampleRate = 44100.0;
    sig.samples.assign (44100, 0.0f);

    auto result = yin (sig, 75.0, 1200.0, 2048, 512);
    for (char v : result.voiced)
        CHECK (! v);
}

// =============================================================================
// Short-time energy & spectral centroid
// =============================================================================
TEST (short_time_energy_of_dc_signal)
{
    // DC signal of ones, hanning window:
    // energy = 10 log10(mean(w^2)) = 10 log10(0.375) for a large window.
    constexpr double fs = 44100.0;
    Signal sig;
    sig.sampleRate = fs;
    sig.samples.assign (44100, 1.0f);

    auto ste = shortTimeEnergy (sig, 4096, 2048, WindowType::hanning);
    CHECK (ste.energyDb.size() > 5);

    // mean of hanning^2 -> 0.375
    const double expected = 10.0 * std::log10 (0.375);
    for (float e : ste.energyDb)
        CHECK_NEAR (e, expected, 0.2);

    // times at frame centre
    CHECK_NEAR (ste.times[0], 4096.0 / 2.0 / fs, 1e-12);
}

TEST (spectral_centroid_of_pure_tone)
{
    // 1 kHz sine, 8 kHz fs, exactly one period per 8-sample FFT -> centroid == 1 kHz.
    constexpr double fs = 8000.0;
    std::vector<float> seg (8);
    for (int i = 0; i < 8; ++i)
        seg[static_cast<size_t> (i)] = std::sin (2.0 * pi * 1000.0 * i / fs);

    CHECK_NEAR (spectralCentroid (seg.data(), 8, fs), 1000.0, 1.0);
}

// =============================================================================
// Filters
// =============================================================================
TEST (butterworth_lowpass_response)
{
    constexpr double fs = 44100.0;
    const double fcut = 1000.0;

    auto sections = FilterDesign::butterworthLowpass (2, fcut, fs);
    CHECK (sections.size() == 1); // 2nd order -> one biquad

    SosFilter filter (sections);
    double magDb = 0.0, phase = 0.0;

    // -3 dB at the cutoff (prewarped Butterworth).
    filter.response (fcut, fs, magDb, phase);
    CHECK_NEAR (magDb, -3.01, 0.05);

    // Unity gain at DC.
    filter.response (1.0, fs, magDb, phase);
    CHECK_NEAR (magDb, 0.0, 0.01);

    // Strong attenuation one decade above cutoff.
    filter.response (10000.0, fs, magDb, phase);
    CHECK (magDb < -35.0);
}

TEST (butterworth_highpass_response)
{
    constexpr double fs = 44100.0;
    auto sections = FilterDesign::butterworthHighpass (2, 1000.0, fs);
    SosFilter filter (sections);

    double magDb = 0.0, phase = 0.0;
    filter.response (fs / 2.0, fs, magDb, phase);
    CHECK_NEAR (magDb, 0.0, 0.01);

    filter.response (100.0, fs, magDb, phase);
    CHECK (magDb < -35.0);
}

TEST (butterworth_bandpass_response)
{
    constexpr double fs = 44100.0;
    auto sections = FilterDesign::butterworthBandpass (2, 200.0, 2000.0, fs);
    CHECK (sections.size() == 2); // 2nd-order prototype -> 2 biquads

    SosFilter filter (sections);

    double magDb = 0.0, phase = 0.0;
    const double center = std::sqrt (200.0 * 2000.0);
    filter.response (center, fs, magDb, phase);
    CHECK_NEAR (magDb, 0.0, 0.05);

    filter.response (10.0, fs, magDb, phase);
    CHECK (magDb < -40.0);

    filter.response (20000.0, fs, magDb, phase);
    CHECK (magDb < -40.0);
}

TEST (butterworth_bandstop_response)
{
    constexpr double fs = 44100.0;
    auto sections = FilterDesign::butterworthBandstop (2, 500.0, 1500.0, fs);
    SosFilter filter (sections);

    double magDb = 0.0, phase = 0.0;
    const double center = std::sqrt (500.0 * 1500.0);
    filter.response (center, fs, magDb, phase);
    CHECK (magDb < -20.0);

    filter.response (100.0, fs, magDb, phase);
    CHECK_NEAR (magDb, 0.0, 0.5);
}

TEST (lowpass_filtering_rejects_high_frequency)
{
    constexpr double fs = 44100.0;
    const int n = 44100;

    auto sections = FilterDesign::butterworthLowpass (4, 1000.0, fs);
    SosFilter filter (sections);

    auto rms = [&] (double freq) {
        filter.reset();
        std::vector<float> x (static_cast<size_t> (n));
        for (int i = 0; i < n; ++i)
            x[static_cast<size_t> (i)] = std::sin (2.0 * pi * freq * i / fs);

        filter.processInPlace (x.data(), n);

        // Skip the transient; measure steady-state RMS.
        double acc = 0.0;
        for (int i = n / 2; i < n; ++i)
            acc += static_cast<double> (x[static_cast<size_t> (i)]) * x[static_cast<size_t> (i)];
        return std::sqrt (acc / (n / 2));
    };

    const double pass = rms (200.0);
    const double stop = rms (8000.0);

    // 200 Hz passes (~0 dB gain), 8 kHz is attenuated by >40 dB.
    CHECK_NEAR (20.0 * std::log10 (pass / (1.0 / std::sqrt (2.0))), 0.0, 0.5);
    CHECK (20.0 * std::log10 (stop / pass) < -40.0);
}

TEST (design_filter_params_cover_all_types)
{
    constexpr double fs = 44100.0;

    FilterParams lp;
    lp.type = FilterType::lowpass;
    lp.fcut = 1000.0;
    CHECK (! designFilter (lp, fs).empty());

    FilterParams hp;
    hp.type = FilterType::highpass;
    hp.fcut = 1000.0;
    CHECK (! designFilter (hp, fs).empty());

    FilterParams bp;
    bp.type = FilterType::bandpass;
    bp.fcut1 = 200.0;
    bp.fcut2 = 600.0;
    CHECK (! designFilter (bp, fs).empty());

    FilterParams bs;
    bs.type = FilterType::bandstop;
    bs.fcut1 = 200.0;
    bs.fcut2 = 600.0;
    CHECK (! designFilter (bs, fs).empty());

    FilterParams harm;
    harm.type = FilterType::harmonic;
    harm.fundamentalMult = 2.0;
    harm.centerFrequency = 400.0;
    CHECK (! designFilter (harm, fs).empty());
}

// =============================================================================
// Generators
// =============================================================================
TEST (pure_tone_generation)
{
    // 441 Hz at 44100 Hz -> exactly 100 samples per period, so exact sample
    // values can be checked without interpolation.
    auto sig = pureTone (1.0, 0.5, 441.0, 0.0, 0.1, 44100.0);
    CHECK_EQ (sig.samples.size(), size_t (44100));
    CHECK_NEAR (sig.samples[0], 0.5 + 0.1, 1e-6);  // cos(0) = 1
    CHECK_NEAR (sig.samples[25], 0.1, 1e-6);       // quarter period -> cos(pi/2) = 0
    CHECK_NEAR (sig.samples[50], -0.5 + 0.1, 1e-6); // half period  -> cos(pi) = -1
    CHECK_NEAR (sig.samples[100], 0.6, 1e-6);      // full period

    // Amplitude + offset bounds
    float lo = 1e9f, hi = -1e9f;
    for (float v : sig.samples)
    {
        lo = std::min (lo, v);
        hi = std::max (hi, v);
    }
    CHECK_NEAR (hi, 0.6, 1e-6);
    CHECK_NEAR (lo, -0.4, 1e-6);
}

TEST (free_addition_generation)
{
    auto sig = freeAddition (1.0, { 440.0, 880.0 }, { 0.5, 0.25 }, 44100.0);
    CHECK_EQ (sig.samples.size(), size_t (44100));

    // Verify a few samples against the closed form.
    for (int i : { 0, 100, 4410, 22050 })
    {
        const double t = static_cast<double> (i) / 44100.0;
        const double expected = 0.5 * std::sin (2 * pi * 440.0 * t) + 0.25 * std::sin (2 * pi * 880.0 * t);
        CHECK_NEAR (sig.samples[static_cast<size_t> (i)], expected, 1e-6);
    }
}

TEST (square_wave_generation)
{
    // scipy.signal.square(2*pi*f*t, 0.5): +1 for phase in [0, pi), -1 otherwise.
    auto sig = squareWave (1.0, 0.8, 100.0, 0.0, 0.5, 0.0, 44100.0);

    const int period = 441; // 44100 / 100
    CHECK_NEAR (sig.samples[10], 0.8, 1e-6);                              // rising half
    CHECK_NEAR (sig.samples[static_cast<size_t> (period) / 2 + 10], -0.8, 1e-6); // falling half
}

TEST (sawtooth_wave_generation)
{
    // scipy.signal.sawtooth(t, 1): y = 2*(t/2pi - floor(t/2pi + 1/2)).
    // With f = 100 Hz and fs = 44100 Hz the phase is exactly 2*pi*i/441, so:
    //   i=110 -> 2*(110/441) = 0.4988662...
    //   i=330 -> 2*(330/441 - 1) = -0.5034013...
    //   i=441 -> 2*(1 - 1) = 0
    auto sig = sawtoothWave (1.0, 1.0, 100.0, 0.0, 1.0, 0.0, 44100.0);

    CHECK_NEAR (sig.samples[110], 2.0 * (110.0 / 441.0), 1e-6);
    CHECK_NEAR (sig.samples[330], 2.0 * (330.0 / 441.0 - 1.0), 1e-6);
    CHECK_NEAR (sig.samples[441], 0.0, 1e-6);
}

TEST (noise_statistics)
{
    // White noise: std ~1 (before peak normalisation), mean ~0.
    auto white = powerLawNoise (0.0, 100000, 1234);
    CHECK_EQ (white.size(), size_t (100000));

    double mean = 0.0, var = 0.0;
    for (float v : white)
        mean += v;
    mean /= 100000.0;
    for (float v : white)
        var += (v - mean) * (v - mean);
    var /= 100000.0;

    CHECK_NEAR (mean, 0.0, 0.01);
    CHECK_NEAR (std::sqrt (var), 1.0, 0.05);

    // Pink noise: std ~1 after normalisation, mean ~0.
    auto pink = powerLawNoise (1.0, 100000, 1234);
    mean = 0.0;
    for (float v : pink)
        mean += v;
    mean /= 100000.0;
    CHECK_NEAR (mean, 0.0, 0.05);

    // Brown noise: low-frequency dominant; std ~1.
    auto brown = powerLawNoise (2.0, 100000, 1234);
    var = 0.0;
    double m2 = 0.0;
    for (float v : brown)
        m2 += v;
    m2 /= 100000.0;
    for (float v : brown)
        var += (v - m2) * (v - m2);
    var /= 100000.0;
    CHECK_NEAR (std::sqrt (var), 1.0, 0.1);
}

TEST (noise_spectral_slope)
{
    // Pink noise (beta=1) should have ~ -3 dB/octave amplitude slope.
    // Compare total energy below 500 Hz vs above 4 kHz: pink has more low
    // frequency energy than white.
    const int n = 1 << 16;
    auto white = powerLawNoise (0.0, n, 99);
    auto pink = powerLawNoise (1.0, n, 99);

    auto spectrum = realSpectrum (pink.data(), n, n);
    auto spectrumWhite = realSpectrum (white.data(), n, n);

    double lowPink = 0.0, highPink = 0.0, lowWhite = 0.0, highWhite = 0.0;
    const int lowLimit = static_cast<int> (500.0 * n / 44100.0);
    const int highStart = static_cast<int> (4000.0 * n / 44100.0);

    for (int k = 1; k < lowLimit; ++k)
    {
        lowPink += spectrum.magnitudes[static_cast<size_t> (k)];
        lowWhite += spectrumWhite.magnitudes[static_cast<size_t> (k)];
    }
    for (int k = highStart; k <= n / 2; ++k)
    {
        highPink += spectrum.magnitudes[static_cast<size_t> (k)];
        highWhite += spectrumWhite.magnitudes[static_cast<size_t> (k)];
    }

    // Pink: low/high ratio must be larger than white's ratio.
    CHECK ((lowPink / highPink) > (lowWhite / highWhite) * 2.0);
}
