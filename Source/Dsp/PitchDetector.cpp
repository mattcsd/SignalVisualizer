#include "PitchDetector.h"

#include "FftEngine.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>

namespace sv
{
namespace
{
struct FrameInfo
{
    int numFrames = 0;
    int frameLength = 0;
    int hopLength = 0;
    double sampleRate = 44100.0;

    std::vector<double> times;
    std::vector<double> frameStartSample; // sample index in the (unpadded) signal where frame 0 begins
};

FrameInfo makeFrameInfo (const Signal& signal, int frameLength, int hopLength)
{
    FrameInfo info;
    info.frameLength = frameLength;
    info.hopLength = hopLength;
    info.sampleRate = signal.sampleRate;

    const int numSamples = static_cast<int> (signal.samples.size());
    const int pad = frameLength / 2;
    const int padded = numSamples + 2 * pad;

    info.numFrames = padded >= frameLength ? 1 + (padded - frameLength) / hopLength : 1;

    info.frameStartSample.reserve (static_cast<size_t> (info.numFrames));
    for (int f = 0; f < info.numFrames; ++f)
        info.frameStartSample.push_back (static_cast<double> (f) * hopLength - pad);

    info.times.reserve (static_cast<size_t> (info.numFrames));
    for (int f = 0; f < info.numFrames; ++f)
        info.times.push_back (static_cast<double> (f) * hopLength / signal.sampleRate);

    return info;
}

/** Copies frame f of the centred framing into a zero-padded buffer. */
void extractFrame (const Signal& signal, const FrameInfo& info, int f, std::vector<float>& frame)
{
    std::fill (frame.begin(), frame.end(), 0.0f);
    const int start = static_cast<int> (info.frameStartSample[static_cast<size_t> (f)]);
    const int numSamples = static_cast<int> (signal.samples.size());
    const float* src = signal.samples.data();

    for (int i = 0; i < info.frameLength; ++i)
    {
        const int s = start + i;
        if (s >= 0 && s < numSamples)
            frame[static_cast<size_t> (i)] = src[s];
    }
}

/** Squared difference function d(tau) = sum (x_j - x_{j+tau})^2 for tau in [1, maxTau]. */
void differenceFunction (const float* x, int n, int maxTau, std::vector<double>& d)
{
    d.assign (static_cast<size_t> (maxTau) + 1, 0.0);
    for (int tau = 1; tau <= maxTau; ++tau)
    {
        double acc = 0.0;
        for (int j = 0; j + tau < n; ++j)
        {
            const double diff = static_cast<double> (x[j]) - static_cast<double> (x[j + tau]);
            acc += diff * diff;
        }
        d[static_cast<size_t> (tau)] = acc;
    }
}

/** Cumulative mean normalised difference (librosa._cumulative_mean_normalized_difference)
    computed for tau in [minPeriod, maxPeriod].

    cmnd[tau] = d[tau] * tau / sum_{j=1..tau} d[j]
*/
std::vector<double> cumulativeMeanNormalizedDifference (const std::vector<double>& d, int minPeriod, int maxPeriod)
{
    std::vector<double> cmnd (static_cast<size_t> (maxPeriod - minPeriod + 1));
    std::vector<double> cumsum (static_cast<size_t> (maxPeriod) + 1, 0.0);
    double acc = 0.0;
    for (int tau = 1; tau <= maxPeriod; ++tau)
    {
        acc += d[static_cast<size_t> (tau)];
        cumsum[static_cast<size_t> (tau)] = acc;
    }

    for (int tau = minPeriod; tau <= maxPeriod; ++tau)
    {
        const int j = tau - minPeriod;
        const double denominator = cumsum[static_cast<size_t> (tau)];
        cmnd[static_cast<size_t> (j)] = denominator > 0.0
                                            ? d[static_cast<size_t> (tau)] * static_cast<double> (tau) / denominator
                                            : 0.0;
    }
    return cmnd;
}

/** Parabolic interpolation of the trough at index j of cmnd.
    Returns the fractional shift in lag units. */
double parabolicShift (const std::vector<double>& cmnd, int j)
{
    if (j <= 0 || j + 1 >= static_cast<int> (cmnd.size()))
        return 0.0;

    const double y0 = cmnd[static_cast<size_t> (j - 1)];
    const double y1 = cmnd[static_cast<size_t> (j)];
    const double y2 = cmnd[static_cast<size_t> (j + 1)];

    const double denom = 2.0 * y1 - y2 - y0;
    if (std::abs (denom) < 1e-12)
        return 0.0;
    return 0.5 * (y2 - y0) / denom;
}

PitchResult makeResult (const FrameInfo& info)
{
    PitchResult r;
    r.frameLength = info.frameLength;
    r.hopLength = info.hopLength;
    r.sampleRate = info.sampleRate;
    r.times = info.times;
    r.f0Hz.assign (info.times.size(), 0.0f);
    r.voiced.assign (info.times.size(), 0);
    return r;
}
} // namespace

//==============================================================================
PitchResult yin (const Signal& signal, double fmin, double fmax,
                 int frameLength, int hopLength, float troughThreshold, bool checkSubharmonics)
{
    assert (fmin > 0.0 && fmax > fmin);

    const auto info = makeFrameInfo (signal, frameLength, hopLength);
    auto result = makeResult (info);

    const int numSamples = static_cast<int> (signal.samples.size());
    const int minPeriod = std::max (1, static_cast<int> (std::floor (signal.sampleRate / fmax)));
    const int maxPeriod = std::min (static_cast<int> (std::ceil (signal.sampleRate / fmin)),
                                    frameLength - 1);

    if (maxPeriod < minPeriod)
        return result;

    std::vector<float> frame (static_cast<size_t> (frameLength));
    std::vector<double> d;

    for (int f = 0; f < info.numFrames; ++f)
    {
        extractFrame (signal, info, f, frame);

        differenceFunction (frame.data(), frameLength, maxPeriod, d);
        const auto cmnd = cumulativeMeanNormalizedDifference (d, minPeriod, maxPeriod);

        // Find local minima of cmnd along the tau axis.
        const int len = static_cast<int> (cmnd.size());
        int firstTrough = -1;
        for (int j = 0; j < len; ++j)
        {
            const bool localMin =
                (j == 0) ? (cmnd[0] < cmnd[1])
                         : (j == len - 1) ? false
                                          : (cmnd[static_cast<size_t> (j)] < cmnd[static_cast<size_t> (j - 1)]
                                             && cmnd[static_cast<size_t> (j)] <= cmnd[static_cast<size_t> (j + 1)]);

            if (localMin && cmnd[static_cast<size_t> (j)] < static_cast<double> (troughThreshold))
            {
                firstTrough = j;
                break;
            }
        }

        if (firstTrough < 0)
            continue;

        // Subharmonic suppression: if the half-period candidate is also a valid
        // trough, prefer the higher fundamental (smaller tau).
        if (checkSubharmonics && firstTrough >= 2)
        {
            const int half = firstTrough / 2;
            if (cmnd[static_cast<size_t> (half)] < static_cast<double> (troughThreshold))
                firstTrough = half;
        }

        const double shift = parabolicShift (cmnd, firstTrough);
        const double tau = static_cast<double> (minPeriod + firstTrough) + shift;
        if (tau <= 0.0)
            continue;

        const double f0 = signal.sampleRate / tau;
        if (f0 >= fmin && f0 <= fmax)
        {
            result.f0Hz[static_cast<size_t> (f)] = static_cast<float> (f0);
            result.voiced[static_cast<size_t> (f)] = 1;
        }
    }

    return result;
}

//==============================================================================
PitchResult autocorrelationPitch (const Signal& signal, double fmin, double fmax,
                                  int frameLength, int hopLength)
{
    assert (fmin > 0.0 && fmax > fmin);

    const auto info = makeFrameInfo (signal, frameLength, hopLength);
    auto result = makeResult (info);

    const int minPeriod = std::max (1, static_cast<int> (std::floor (signal.sampleRate / fmax)));
    const int maxPeriod = std::min (static_cast<int> (std::ceil (signal.sampleRate / fmin)),
                                    frameLength - 1);

    if (maxPeriod < minPeriod)
        return result;

    std::vector<float> frame (static_cast<size_t> (frameLength));
    std::vector<double> r (static_cast<size_t> (maxPeriod) + 1);

    for (int f = 0; f < info.numFrames; ++f)
    {
        extractFrame (signal, info, f, frame);

        // Normalised autocorrelation r(tau) = sum x_j x_{j+tau} / sum x_j^2.
        double energy = 0.0;
        for (int j = 0; j < frameLength; ++j)
            energy += static_cast<double> (frame[static_cast<size_t> (j)]) * frame[static_cast<size_t> (j)];

        if (energy <= 1e-12)
            continue;

        std::fill (r.begin(), r.end(), 0.0);
        for (int tau = minPeriod; tau <= maxPeriod; ++tau)
        {
            double acc = 0.0;
            for (int j = 0; j + tau < frameLength; ++j)
                acc += static_cast<double> (frame[static_cast<size_t> (j)]) * frame[static_cast<size_t> (j + tau)];
            r[static_cast<size_t> (tau)] = acc / energy;
        }

        // Largest correlation peak in the allowed range, with parabolic refinement.
        int best = minPeriod;
        for (int tau = minPeriod; tau <= maxPeriod; ++tau)
            if (r[static_cast<size_t> (tau)] > r[static_cast<size_t> (best)])
                best = tau;

        double shift = 0.0;
        if (best > minPeriod && best < maxPeriod)
        {
            const double y0 = r[static_cast<size_t> (best - 1)];
            const double y1 = r[static_cast<size_t> (best)];
            const double y2 = r[static_cast<size_t> (best + 1)];
            const double denom = 2.0 * y1 - y2 - y0;
            if (std::abs (denom) > 1e-12)
                shift = 0.5 * (y2 - y0) / denom;
        }

        const double tau = static_cast<double> (best) + shift;
        if (tau <= 0.0)
            continue;

        const double f0 = signal.sampleRate / tau;
        if (f0 >= fmin && f0 <= fmax)
        {
            result.f0Hz[static_cast<size_t> (f)] = static_cast<float> (f0);
            result.voiced[static_cast<size_t> (f)] = 1;
        }
    }

    return result;
}

//==============================================================================
PitchResult cepstrumPitch (const Signal& signal, double fmin, double fmax,
                           int frameLength, int hopLength)
{
    assert (fmin > 0.0 && fmax > fmin);

    const auto info = makeFrameInfo (signal, frameLength, hopLength);
    auto result = makeResult (info);

    const int fftSize = nextPowerOfTwo (frameLength);
    if (fftSize < 64)
        return result;

    const int minPeriod = std::max (2, static_cast<int> (std::floor (signal.sampleRate / fmax)));
    const int maxPeriod = std::min (static_cast<int> (std::ceil (signal.sampleRate / fmin)),
                                    fftSize / 2 - 1);

    if (maxPeriod < minPeriod)
        return result;

    std::vector<float> frame (static_cast<size_t> (frameLength));
    std::vector<double> cepstrum (static_cast<size_t> (fftSize) / 2 + 1);

    for (int f = 0; f < info.numFrames; ++f)
    {
        extractFrame (signal, info, f, frame);

        auto spectrum = realSpectrum (frame.data(), frameLength, fftSize);
        double energy = 0.0;
        for (int k = 1; k <= fftSize / 2; ++k)
            energy += static_cast<double> (spectrum.magnitudes[static_cast<size_t> (k)]);

        if (energy <= 1e-12)
            continue;

        // Real cepstrum = irfft(log(|X|)); for a periodic signal its peak is
        // at the fundamental period.
        std::fill (cepstrum.begin(), cepstrum.end(), 0.0);
        for (int k = 1; k <= fftSize / 2; ++k)
            cepstrum[static_cast<size_t> (k)] = std::log (std::max (1e-12,
                                                          static_cast<double> (spectrum.magnitudes[static_cast<size_t> (k)])));

        int best = minPeriod;
        for (int tau = minPeriod; tau <= maxPeriod; ++tau)
            if (cepstrum[static_cast<size_t> (tau)] > cepstrum[static_cast<size_t> (best)])
                best = tau;

        const double tau = static_cast<double> (best);
        const double f0 = signal.sampleRate / tau;
        if (f0 >= fmin && f0 <= fmax)
        {
            result.f0Hz[static_cast<size_t> (f)] = static_cast<float> (f0);
            result.voiced[static_cast<size_t> (f)] = 1;
        }
    }

    return result;
}

//==============================================================================
namespace
{
/** Median of a small window; mirrors the 5-point median smoothing the original
    applied to its YIN output (scipy.ndimage.median_filter, size=5), except that
    unvoiced frames are skipped rather than poisoning the median (in the
    original, NaNs propagated and silently carved gaps next to unvoiced frames).
    Voiced frames keep their estimate when the whole window is unvoiced. */
void medianSmoothPitch (PitchResult& result)
{
    const int n = static_cast<int> (result.f0Hz.size());
    if (n <= 1)
        return;

    std::vector<float> smoothed (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
    {
        if (! result.voiced[static_cast<size_t> (i)])
        {
            smoothed[static_cast<size_t> (i)] = result.f0Hz[static_cast<size_t> (i)];
            continue;
        }

        std::array<float, 5> window;
        int count = 0;
        for (int j = i - 2; j <= i + 2; ++j)
        {
            if (j < 0 || j >= n || ! result.voiced[static_cast<size_t> (j)])
                continue;
            window[static_cast<size_t> (count++)] = result.f0Hz[static_cast<size_t> (j)];
        }

        if (count == 0)
        {
            smoothed[static_cast<size_t> (i)] = result.f0Hz[static_cast<size_t> (i)];
            continue;
        }

        std::sort (window.begin(), window.begin() + count);
        smoothed[static_cast<size_t> (i)] = (count % 2 == 1)
                                                ? window[static_cast<size_t> (count / 2)]
                                                : 0.5f * (window[static_cast<size_t> (count / 2 - 1)]
                                                          + window[static_cast<size_t> (count / 2)]);
    }

    result.f0Hz = std::move (smoothed);
}
} // namespace

PitchResult estimatePitch (const Signal& signal, PitchMethod method,
                           double fmin, double fmax, int frameLength, int hopLength)
{
    PitchResult result;
    switch (method)
    {
        case PitchMethod::autocorrelation:
            result = autocorrelationPitch (signal, fmin, fmax, frameLength, hopLength);
            break;
        case PitchMethod::crossCorrelation:
            result = yin (signal, fmin, fmax, frameLength, hopLength, 0.1f, false);
            break;
        case PitchMethod::subharmonics:
            result = yin (signal, fmin, fmax, frameLength, hopLength, 0.1f, true);
            break;
        case PitchMethod::cepstrum:
            result = cepstrumPitch (signal, fmin, fmax, frameLength, hopLength);
            break;
    }

    medianSmoothPitch (result);
    return result;
}
} // namespace sv
