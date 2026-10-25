#pragma once

#include "Types.h"

#include <vector>

namespace sv
{
/** Per-frame pitch (fundamental frequency) estimate.

    f0Hz contains NaN-like values (we use 0.0f) for unvoiced frames,
    mirroring how the original code plotted NaN holes for unvoiced frames.
    voiced[i] is true when frame i had a valid estimate.
*/
struct PitchResult
{
    std::vector<float> f0Hz;
    std::vector<char> voiced;
    std::vector<double> times;
    int frameLength = 2048;
    int hopLength = 512;
    double sampleRate = 44100.0;
};

/** YIN pitch estimation, following librosa.yin:
      - centred frames (zero padding of frameLength/2 both ends),
      - no windowing,
      - difference function via sum of squared differences,
      - cumulative-mean normalised difference,
      - parabolic interpolation of local minima,
      - first trough below `troughThreshold` (default 0.1).

    With `checkSubharmonics`, an octave-down candidate is rejected when the
    half-period lag is also a trough below threshold (subharmonic suppression).
*/
PitchResult yin (const Signal& signal, double fmin, double fmax,
                 int frameLength = 2048, int hopLength = 512,
                 float troughThreshold = 0.1f, bool checkSubharmonics = false);

/** Autocorrelation-based pitch: normalised autocorrelation peaks. */
PitchResult autocorrelationPitch (const Signal& signal, double fmin, double fmax,
                                  int frameLength = 2048, int hopLength = 512);

/** Cepstral pitch estimation: peak of the real cepstrum in the quefrency
    range corresponding to [fmin, fmax]. */
PitchResult cepstrumPitch (const Signal& signal, double fmin, double fmax,
                           int frameLength = 2048, int hopLength = 512);

/** Dispatch helper for the UI (PitchMethod).

    Applies the same 5-point median smoothing the original Python code used on
    its YIN output (ControlMenu::calculate_pitch, scipy.ndimage.median_filter
    with size=5), except that unvoiced frames are skipped instead of spreading
    NaNs into neighbouring voiced frames. */
PitchResult estimatePitch (const Signal& signal, PitchMethod method,
                           double fmin, double fmax,
                           int frameLength = 2048, int hopLength = 512);
} // namespace sv
