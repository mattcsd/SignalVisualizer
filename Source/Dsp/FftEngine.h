#pragma once

#include <vector>

namespace sv
{
/** One-sided magnitude spectrum of a real signal.

    Mirrors numpy semantics used in the original code:
      np.abs(np.fft.rfft(x))        -> linear magnitudes, bins 0..N/2
      np.abs(np.fft.fft(x)[:N//2])  -> linear magnitudes, bins 0..N/2-1
    The caller may optionally apply a 1/N normalisation to match
    `np.fft.fft(x) / N`.
*/
struct RealSpectrum
{
    std::vector<float> magnitudes; /**< bins 0 .. fftSize/2 (inclusive) */
    int fftSize = 0;               /**< the FFT length used */
};

/** FFT of numSamples real values zero-padded to fftSize (fftSize >= numSamples,
    power of two). Returns bins 0..fftSize/2 (rfft-compatible). */
RealSpectrum realSpectrum (const float* data, int numSamples, int fftSize, float scale = 1.0f);

/** One-sided FFT of exactly fftSize samples (np.fft.fft style), bins 0..fftSize/2-1. */
RealSpectrum oneSidedSpectrum (const float* data, int fftSize, float scale = 1.0f);

/** Bin centre frequencies for bins 0..fftSize/2: k * fs / fftSize. */
std::vector<double> fftFrequencies (int fftSize, double sampleRate);

/** Next power of two >= n (returns n itself when n is already a power of two). */
int nextPowerOfTwo (int n);

/** Maximum usable FFT order (exponent) for the given number of samples. */
int maxFftOrderForSize (int numSamples);
} // namespace sv
