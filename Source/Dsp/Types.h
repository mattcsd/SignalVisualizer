#pragma once

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace sv
{
//==============================================================================
/** Window functions available to all analysis modules.
    Mirrors the window types offered in the original Python UI:
    Bartlett, Blackman, Hamming, Hanning, Kaiser (with beta).
*/
enum class WindowType
{
    bartlett,
    blackman,
    hamming,
    hanning,
    kaiser
};

/** A simple mono, in-memory audio signal.

    The original application represents loaded/generated audio as a
    NumPy array plus a sample rate. We keep the same model in C++:
    the samples are float in the range [-1, 1] and there is a single
    sample rate. Stereo sources are down-mixed by the caller (see
    AudioFileLoader).
*/
struct Signal
{
    std::vector<float> samples;
    double sampleRate = 44100.0;

    Signal() = default;
    Signal (std::vector<float> s, double fs) : samples (std::move (s)), sampleRate (fs) {}

    [[nodiscard]] size_t numSamples() const noexcept { return samples.size(); }
    [[nodiscard]] double durationSeconds() const noexcept
    {
        return sampleRate > 0.0 ? static_cast<double> (samples.size()) / sampleRate : 0.0;
    }

    [[nodiscard]] bool isEmpty() const noexcept { return samples.empty(); }
};

//==============================================================================
/** Parameters for a Short-Time Fourier Transform analysis.

    windowSize and overlap are expressed in seconds in the UI (as in the
    original Python version) and converted to samples by the analysis
    classes using the signal's sample rate.
*/
struct StftParams
{
    double windowSizeSeconds = 0.03;
    double overlapSeconds    = 0.01;
    int    nfft              = 2048;
    double minFrequencyHz    = 0.0;
    double maxFrequencyHz    = 0.0; // 0 => Nyquist
    WindowType windowType    = WindowType::hamming;
    float  kaiserBeta        = 0.0f;

    /** Validation mirroring ControlMenu::validate_spectrogram_parameters.
        Throws std::invalid_argument on invalid input.
    */
    void validate (double sampleRate) const;
};

//==============================================================================
/** Pitch estimation method selection (ControlMenu "Pitch" panel). */
enum class PitchMethod
{
    autocorrelation,   // autocorrelation based fundamental frequency estimation
    crossCorrelation,  // YIN (cross-correlation / difference function based)
    subharmonics,      // YIN + subharmonic consistency check
    cepstrum           // cepstral peak based
};

/** Short-Time Energy is simply a windowed RMS energy curve. */

//==============================================================================
/** Filter types offered by the Filtering panel. */
enum class FilterType
{
    lowpass,
    highpass,
    bandpass,
    bandstop,
    harmonic
};

/** Parameters for a filter request (UI "Filtering" panel). */
struct FilterParams
{
    FilterType type       = FilterType::lowpass;
    double fundamentalMult = 1.0;   // "Fund. freq. mult."
    double centerFrequency = 400.0; // "Center freq."
    double percentage      = 10.0;  // transition width as % of cutoff
    double fcut            = 1000.0;   // lowpass/highpass cutoff
    double fcut1           = 200.0;    // bandpass/bandstop lower
    double fcut2           = 600.0;    // bandpass/bandstop upper
};

//==============================================================================
// Small numeric helpers shared by the DSP layer.

[[nodiscard]] inline double amplitudeToDb (double magnitude, double epsilon = 1e-10)
{
    return 20.0 * std::log10 (magnitude + epsilon);
}

[[nodiscard]] inline float amplitudeToDbF (float magnitude, float epsilon = 1e-10f)
{
    return 20.0f * std::log10 (magnitude + epsilon);
}

} // namespace sv
