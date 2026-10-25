#pragma once

#include "Types.h"
#include "WindowFunctions.h"

#include <vector>

namespace sv
{
/** Short-Time Energy curve (dB).

    Matches ControlMenu::plot_ste:
      - windowed segments of winLength samples, hop every hopLength samples,
      - energy = 10 * log10(mean(segment^2) + 1e-12),
      - one value per frame, time stamp at the frame centre.
*/
struct SteResult
{
    std::vector<float> energyDb;
    std::vector<double> times;
};

SteResult shortTimeEnergy (const Signal& signal, int winLengthSamples, int hopLengthSamples,
                           WindowType windowType, float kaiserBeta = 0.0f);

/** Spectral centroid of a single windowed segment (Hz):
      sc = sum(|X_k|^2 * f_k) / sum(|X_k|^2)
    where X is the one-sided real FFT of the segment. This matches
    ControlMenu::calculate_sc (which windows the segment first).
*/
double spectralCentroid (const float* segment, int numSamples, double sampleRate);

/** Spectral centroid curve, matching librosa.feature.spectral_centroid:
    centred framing, no windowing, hop of `hopLength` samples. */
std::vector<double> spectralCentroidCurve (const Signal& signal, int winLengthSamples, int hopLengthSamples);
} // namespace sv
