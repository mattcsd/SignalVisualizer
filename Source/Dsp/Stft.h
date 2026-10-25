#pragma once

#include "Types.h"
#include "WindowFunctions.h"

#include <vector>

namespace sv
{
/** Result of an STFT computation, stored frame-major for cache efficiency:
    magnitude[frame * numBins + bin].

    Bins cover 0..nfft/2 (rfft-style, like librosa.stft).
*/
struct StftResult
{
    int numBins   = 0;   /**< nfft / 2 + 1 */
    int numFrames = 0;
    int nfft      = 0;
    int hopLength = 0;
    int winLength = 0;
    double sampleRate = 0.0;

    std::vector<float> magnitudes; /**< linear magnitudes, size numFrames * numBins */

    [[nodiscard]] int frameCount() const noexcept { return numFrames; }
    [[nodiscard]] int binCount() const noexcept { return numBins; }

    [[nodiscard]] const float* frame (int f) const noexcept
    {
        return magnitudes.data() + static_cast<size_t> (f) * static_cast<size_t> (numBins);
    }

    /** Time (s) of each frame centre: hopLength * frame / sampleRate (librosa frames_to_time). */
    [[nodiscard]] std::vector<double> frameTimes() const;

    /** Time edges used for spectrogram rendering: (numFrames + 1) edges at hop * i / fs. */
    [[nodiscard]] std::vector<double> timeEdges() const;

    /** Bin centre frequencies: k * fs / nfft for k in 0..numBins-1. */
    [[nodiscard]] std::vector<double> binFrequencies() const;
};

/** Computes a centred STFT like librosa.stft:
      - the signal is zero-padded by nfft/2 samples at both ends,
      - frames of winLength samples are extracted every hopLength,
      - each frame is multiplied by the requested window,
      - an nfft-point FFT is performed.

    When the signal is shorter than the window the frame is zero-padded to nfft.
*/
StftResult computeStft (const Signal& signal,
                        int winLengthSamples,
                        int hopLengthSamples,
                        int nfft,
                        WindowType windowType,
                        float kaiserBeta = 0.0f);

/** Same, but takes raw pointers (avoids copying when caller already has data). */
StftResult computeStft (const float* samples, int numSamples, double sampleRate,
                        int winLengthSamples, int hopLengthSamples, int nfft,
                        WindowType windowType, float kaiserBeta = 0.0f);
} // namespace sv
