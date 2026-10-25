#pragma once

#include "Types.h"

#include <vector>

namespace sv
{
/** A single second-order section (biquad):
      y[n] = (b0 x[n] + b1 x[n-1] + b2 x[n-2] - a1 y[n-1] - a2 y[n-2]) / a0

    a0 is deliberately NOT normalised to 1: the bilinear transform of a
    Butterworth section clusters its poles very close to z = 1 for low
    cutoffs, and the a0=1 form loses the denominator to catastrophic
    cancellation (1 + a1 + a2 evaluates to ~0 at DC). Keeping a0 as the
    z^2 denominator coefficient (and all coefficients as doubles) keeps the
    design exact over the whole supported frequency range.
*/
struct BiquadSection
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    double a0 = 1.0, a1 = 0.0, a2 = 0.0;
};

/** Butterworth filter design (bilinear transform, prewarped).

    The original Python code used elliptic filters (scipy.signal.ellip) with
    high order numerators/denominators processed by lfilter, which is
    numerically fragile. We use the equivalent *Butterworth* design expressed
    as stable cascaded biquads; the frequency behaviour (passband edges,
    transition widths) is preserved via the same wp/ws specification.
*/
namespace FilterDesign
{
/** Number of poles needed for a Butterworth filter meeting the spec
    (mirrors scipy.signal.buttord using prewarped frequencies):
      gpass = passband ripple (dB), gstop = stopband attenuation (dB),
      wpHz/wsHz = passband/stopband edge frequencies. */
int butterworthOrder (double gpass, double gstop, double wpHz, double wsHz, double sampleRate);

/** Designs a lowpass Butterworth filter with `order` poles at cutoff `freqHz`. */
std::vector<BiquadSection> butterworthLowpass (int order, double freqHz, double sampleRate);

/** Highpass Butterworth. */
std::vector<BiquadSection> butterworthHighpass (int order, double freqHz, double sampleRate);

/** Bandpass Butterworth between f1 and f2. */
std::vector<BiquadSection> butterworthBandpass (int order, double f1Hz, double f2Hz, double sampleRate);

/** Bandstop (notch) Butterworth between f1 and f2. */
std::vector<BiquadSection> butterworthBandstop (int order, double f1Hz, double f2Hz, double sampleRate);
} // namespace FilterDesign

/** Designs a filter from UI-level FilterParams, mirroring the wp/ws transition
    computation of the original ControlMenu (delta = f * percentage / 100):
      - lowpass/highpass: transition around fcut,
      - bandpass/bandstop: transitions around fcut1/fcut2,
      - harmonic: bandpass centred at fundamentalMult * centerFrequency with
        width centerFrequency.
    The passband edges are used as the Butterworth cutoffs, and the order is
    chosen to meet 3 dB passband / 40 dB stopband ripple, as the original did
    with ellipord. */
std::vector<BiquadSection> designFilter (const FilterParams& params, double sampleRate);

//==============================================================================
/** Cascaded SOS filter processor. Safe for real-time use:
    - no allocation inside process(),
    - state is owned by this object (not the audio thread's stack),
    - pure scalar arithmetic.
*/
class SosFilter
{
public:
    SosFilter() = default;
    explicit SosFilter (std::vector<BiquadSection> sections);

    void setSections (std::vector<BiquadSection> sections);
    const std::vector<BiquadSection>& getSections() const noexcept { return sections; }

    /** Resets internal state. Call when idle (not from the audio callback). */
    void reset();

    float processSample (float x) noexcept;
    void process (const float* in, float* out, int numSamples) noexcept;
    void processInPlace (float* data, int numSamples) noexcept;

    /** Magnitude (dB) and phase (radians, unwrapped) of the cascade at `freqHz`.
        Used for the filter-response plot. */
    void response (double freqHz, double sampleRate, double& magnitudeDb, double& phase) const noexcept;

private:
    std::vector<BiquadSection> sections;
    std::vector<double> invA0; // 1/a0 per section, precomputed (no division in the loop)
    std::vector<double> z1, z2; // one delay pair per section

    void updateStateSize();
};
} // namespace sv
