#pragma once

#include "Stft.h"
#include "Types.h"

#include <vector>

namespace sv
{
/** Converts linear magnitudes to dB relative to a reference, mirroring
    librosa.amplitude_to_db:
        db = 20*log10(max(amin, |x|)) - 20*log10(max(amin, ref))
    followed by clipping to [maxDb - topDb, maxDb].
*/
std::vector<float> amplitudeToDb (const std::vector<float>& magnitudes, float ref,
                                  float amin = 1e-5f, float topDb = 80.0f);

/** Same as amplitudeToDb but operating on an STFT result frame-major layout. */
std::vector<float> amplitudeToDb (const StftResult& stft, float amin = 1e-5f, float topDb = 80.0f);

/** librosa.power_to_db: 10*log10(max(amin, power)) - 10*log10(max(amin, ref)), clipped. */
std::vector<float> powerToDb (const std::vector<float>& power, float amin = 1e-5f, float topDb = 80.0f);

//==============================================================================
/** Mel scale conversions (librosa Slaney formulation, htk=false). */
double hzToMel (double hz);
double melToHz (double mel);

/** Slaney mel filterbank, mirroring librosa.filters.mel:
      - nMel triangular filters between fmin and fmax,
      - computed on an nfft/2+1 bin linear-frequency FFT grid,
      - area-normalised ('slaney' norm).
    Returns a matrix of size nMel x (nfft/2 + 1), row-major.
*/
std::vector<float> melFilterbank (int nMel, int nfft, double sampleRate,
                                  double fmin, double fmax);

/** The n mel band edge frequencies (n = nMel + 2), matching
    librosa.mel_frequencies(n_mels + 2, fmin, fmax). */
std::vector<double> melFrequencies (int n, double fmin, double fmax);

//==============================================================================
/** A dB spectrogram ready for rendering.

    For linear spectrograms, binCount = nfft/2 + 1 and the frequency edges are
    the FFT bin edges. For mel spectrograms, binCount = nMel and the frequency
    edges are the mel band edges in Hz. In both cases values are in dB relative
    to the global maximum and clipped to [max - topDb, max].
*/
struct SpectrogramResult
{
    int numBins = 0;
    int numFrames = 0;
    int nfft = 0;
    double sampleRate = 0.0;
    bool mel = false;

    std::vector<float> dbValues;   /**< frame-major, numFrames * numBins */
    std::vector<double> timeEdges; /**< numFrames + 1 */
    std::vector<double> freqEdges; /**< numBins + 1 (bin edges, ascending) */

    [[nodiscard]] const float* frame (int f) const noexcept
    {
        return dbValues.data() + static_cast<size_t> (f) * static_cast<size_t> (numBins);
    }
};

/** Linear-frequency spectrogram (librosa.stft + amplitude_to_db). */
SpectrogramResult spectrogramLinear (const Signal& signal, const StftParams& params,
                                     int winLengthSamples, int hopLengthSamples);

/** Mel spectrogram (librosa.melspectrogram + power_to_db), 128 mel bands. */
SpectrogramResult spectrogramMel (const Signal& signal, const StftParams& params,
                                  int winLengthSamples, int hopLengthSamples,
                                  int nMel = 128);
} // namespace sv
