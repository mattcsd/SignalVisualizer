#include "Filter.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <complex>

namespace sv
{
namespace
{
using Complex = std::complex<double>;

constexpr double pi = 3.14159265358979323846264338327950288;

/** Analog lowpass prototype poles of a Butterworth filter of order n
    (left half plane poles of 1 / (1 + (-s^2)^n)). */
std::vector<Complex> butterworthPrototypePoles (int order)
{
    std::vector<Complex> poles;
    poles.reserve (static_cast<size_t> (order));
    for (int k = 0; k < order; ++k)
    {
        const double angle = pi * (2.0 * k + order + 1.0) / (2.0 * order);
        Complex p (std::cos (angle), std::sin (angle));
        poles.push_back (p.real() < 0.0 ? p : -p);
    }
    return poles;
}

/** Bilinear transform of a general biquad analog section:
      H(s) = (nb0 + nb1 s + nb2 s^2) / (da0 + da1 s + da2 s^2),  s = c (z-1)/(z+1)
    Coefficients are given in (constant, s, s^2) order. The digital result is
    returned unnormalised (a0 = z^2 denominator coefficient). */
BiquadSection bilinearSection (double nb0, double nb1, double nb2,
                               double da0, double da1, double da2, double c)
{
    const double c2 = c * c;

    // Numerator: nb0(z+1)^2 + nb1 c (z-1)(z+1) + nb2 c^2 (z-1)^2
    const double n2 = nb0 + nb1 * c + nb2 * c2;
    const double n1 = 2.0 * nb0 - 2.0 * nb2 * c2;
    const double n0 = nb0 - nb1 * c + nb2 * c2;

    // Denominator: same substitution with da.
    const double d2 = da0 + da1 * c + da2 * c2;
    const double d1 = 2.0 * da0 - 2.0 * da2 * c2;
    const double d0 = da0 - da1 * c + da2 * c2;

    BiquadSection s;
    s.b0 = n2;
    s.b1 = n1;
    s.b2 = n0;
    s.a0 = d2;
    s.a1 = d1;
    s.a2 = d0;
    return s;
}

/** Second-order denominator for pole pair (p, q):
    (s - p)(s - q) = s^2 - (p + q) s + p q.
    For conjugate pairs and real pairs this yields real coefficients. */
std::pair<double, double> pairDenominator (Complex p, Complex q)
{
    const Complex sum = p + q;
    const Complex prod = p * q;
    return { -sum.real(), prod.real() };
}

/** First-order denominator (s - p) for a real pole. */
double firstOrderDenominator (Complex p)
{
    return -p.real();
}

enum class BandTransform { lowpass, highpass, bandpass, bandstop };

std::vector<BiquadSection> designFromPrototype (const std::vector<Complex>& poles,
                                                BandTransform transform,
                                                double wc,       // prewarped cutoff (LP/HP)
                                                double w0,       // centre (BP/BS)
                                                double bw,       // bandwidth (BP/BS)
                                                double sampleRate)
{
    const double c = 2.0 * sampleRate;
    const int prototypeOrder = static_cast<int> (poles.size());

    // 1. Transform each prototype pole to the target band.
    std::vector<Complex> transformed;
    for (const auto& p : poles)
    {
        switch (transform)
        {
            case BandTransform::lowpass:
                transformed.push_back (wc * p);
                break;

            case BandTransform::highpass:
                transformed.push_back (std::abs (p) > 1e-15 ? wc / p : Complex (0.0, 0.0));
                break;

            case BandTransform::bandpass:
            {
                const Complex disc = std::sqrt (p * p * bw * bw - 4.0 * w0 * w0);
                transformed.push_back (0.5 * (p * bw + disc));
                transformed.push_back (0.5 * (p * bw - disc));
                break;
            }

            case BandTransform::bandstop:
            {
                const Complex disc = std::sqrt (bw * bw - 4.0 * p * p * w0 * w0);
                transformed.push_back ((bw + disc) / (2.0 * p));
                transformed.push_back ((bw - disc) / (2.0 * p));
                break;
            }
        }
    }

    // 2. Group poles into real-coefficient sections. Conjugate pairs become
    //    one biquad; real poles are grouped two per biquad (or a single
    //    first-order section). Pairing must match each pole with its own
    //    conjugate - sorting by imaginary part is NOT sufficient once there
    //    is more than one conjugate pair (it would cross pairs and produce
    //    complex-valued biquads).
    const double pairTolerance = 1e-9;

    struct SectionPole
    {
        bool isPair = false;
        Complex p, q;
    };
    std::vector<SectionPole> poleGroups;

    std::vector<bool> used (transformed.size(), false);
    std::vector<Complex> realLeft;

    for (size_t i = 0; i < transformed.size(); ++i)
    {
        if (used[i])
            continue;

        const Complex p = transformed[i];

        if (std::abs (p.imag()) <= 1e-12)
        {
            realLeft.push_back (p);
            used[i] = true;
            continue;
        }

        // Find this pole's conjugate among the remaining poles.
        const Complex q = std::conj (p);
        bool found = false;
        for (size_t k = i + 1; k < transformed.size(); ++k)
        {
            if (used[k])
                continue;

            const Complex d = transformed[k] - q;
            if (std::abs (d) <= pairTolerance * std::max (1.0, std::abs (q)))
            {
                used[k] = true;
                found = true;
                break;
            }
        }

        SectionPole g;
        g.isPair = true;
        g.p = p;
        g.q = q;
        poleGroups.push_back (g);
        (void) found;
    }

    // Real poles: two per biquad, one first-order section for an odd count.
    for (size_t i = 0; i + 1 < realLeft.size(); i += 2)
    {
        SectionPole g;
        g.isPair = true;
        g.p = realLeft[i];
        g.q = realLeft[i + 1];
        poleGroups.push_back (g);
    }
    if (realLeft.size() % 2 == 1)
    {
        SectionPole g;
        g.isPair = false;
        g.p = realLeft.back();
        poleGroups.push_back (g);
    }

    // 3. Assign numerators based on the band transform:
    //      LP: numerator 1
    //      HP: numerator s^N  (zeros at 0)
    //      BP: numerator s^N  (zeros at 0)
    //      BS: numerator (s^2 + w0^2)^N
    //    Each 2-pole section can hold up to two zeros.
    int zerosRemaining = (transform == BandTransform::highpass || transform == BandTransform::bandpass)
                             ? prototypeOrder
                             : 0;

    std::vector<BiquadSection> sections;

    for (const auto& g : poleGroups)
    {
        if (g.isPair)
        {
            // Analog section: (s - p)(s - q) = s^2 + a1 s + a2.
            // Passed to the bilinear helper in (constant, s, s^2) order.
            const auto [a1, a2] = pairDenominator (g.p, g.q);

            double nb0 = 1.0, nb1 = 0.0, nb2 = 0.0;

            if (transform == BandTransform::highpass || transform == BandTransform::bandpass)
            {
                const int zerosHere = std::min (2, zerosRemaining);
                zerosRemaining -= zerosHere;
                if (zerosHere == 2)      { nb0 = 0.0; nb1 = 0.0; nb2 = 1.0; }
                else if (zerosHere == 1) { nb0 = 0.0; nb1 = 1.0; nb2 = 0.0; }
            }
            else if (transform == BandTransform::bandstop)
            {
                nb0 = w0 * w0; nb1 = 0.0; nb2 = 1.0;
            }

            sections.push_back (bilinearSection (nb0, nb1, nb2, a2, a1, 1.0, c));
        }
        else
        {
            // Analog section: (s - p) = s + a1, a1 = -p.real().
            const double a1 = firstOrderDenominator (g.p);

            double nb0 = 1.0, nb1 = 0.0, nb2 = 0.0;

            if (transform == BandTransform::highpass || transform == BandTransform::bandpass)
            {
                const int zerosHere = std::min (1, zerosRemaining);
                zerosRemaining -= zerosHere;
                if (zerosHere == 1) { nb0 = 0.0; nb1 = 1.0; }
            }
            else if (transform == BandTransform::bandstop)
            {
                nb0 = w0 * w0; nb1 = 0.0; nb2 = 1.0;
            }

            sections.push_back (bilinearSection (nb0, nb1, nb2, a1, 1.0, 0.0, c));
        }
    }

    return sections;
}

/** Cascade frequency response at digital frequency w. */
Complex cascadeResponse (const std::vector<BiquadSection>& sections, double w)
{
    const Complex z (std::cos (w), -std::sin (w));
    Complex h (1.0, 0.0);

    for (const auto& s : sections)
    {
        const Complex num = s.b0 + s.b1 * z + s.b2 * z * z;
        const Complex den = s.a0 + s.a1 * z + s.a2 * z * z;
        h *= num / den;
    }
    return h;
}

/** Scales the cascade so the magnitude at digital frequency wNorm is unity.
    The band transformations drop constant gain factors (wc^2, B^N, ...) which
    are recovered here.

    IMPORTANT: the total gain must be applied ONCE to the whole cascade -
    scaling every section by 1/G would divide the overall response by G^N.
    We therefore fold the correction into the first section only. Evaluation
    is numerically safe: the coefficients are ~O(c^2) and the passband is
    evaluated where cancellation is mild. */
void normaliseGain (std::vector<BiquadSection>& sections, double wNorm)
{
    if (sections.empty())
        return;

    const double gain = std::abs (cascadeResponse (sections, wNorm));
    if (! (gain > 1e-300))
        return;

    sections.front().b0 /= gain;
    sections.front().b1 /= gain;
    sections.front().b2 /= gain;
}

double prewarp (double freqHz, double sampleRate)
{
    return 2.0 * sampleRate * std::tan (pi * freqHz / sampleRate);
}
} // namespace

//==============================================================================
int FilterDesign::butterworthOrder (double gpass, double gstop, double wpHz, double wsHz, double sampleRate)
{
    const double wp = prewarp (wpHz, sampleRate);
    const double ws = prewarp (wsHz, sampleRate);

    if (ws <= wp)
        return 1;

    const double stopBand = std::pow (10.0, gstop / 10.0) - 1.0;
    const double passBand = std::pow (10.0, gpass / 10.0) - 1.0;
    const double n = std::ceil (0.5 * std::log10 (stopBand / passBand) / std::log10 (ws / wp));
    return std::max (1, static_cast<int> (n));
}

std::vector<BiquadSection> FilterDesign::butterworthLowpass (int order, double freqHz, double sampleRate)
{
    auto poles = butterworthPrototypePoles (order);
    const double wc = prewarp (freqHz, sampleRate);
    auto sections = designFromPrototype (poles, BandTransform::lowpass, wc, 0.0, 0.0, sampleRate);
    normaliseGain (sections, 0.0); // unity gain at DC
    return sections;
}

std::vector<BiquadSection> FilterDesign::butterworthHighpass (int order, double freqHz, double sampleRate)
{
    auto poles = butterworthPrototypePoles (order);
    const double wc = prewarp (freqHz, sampleRate);
    auto sections = designFromPrototype (poles, BandTransform::highpass, wc, 0.0, 0.0, sampleRate);
    normaliseGain (sections, pi); // unity gain at Nyquist
    return sections;
}

std::vector<BiquadSection> FilterDesign::butterworthBandpass (int order, double f1Hz, double f2Hz, double sampleRate)
{
    auto poles = butterworthPrototypePoles (order);

    const double w1 = prewarp (f1Hz, sampleRate);
    const double w2 = prewarp (f2Hz, sampleRate);
    const double w0 = std::sqrt (w1 * w2);
    const double bw = w2 - w1;

    auto sections = designFromPrototype (poles, BandTransform::bandpass, 0.0, w0, bw, sampleRate);
    normaliseGain (sections, w0 / sampleRate); // unity gain at the geometric centre
    return sections;
}

std::vector<BiquadSection> FilterDesign::butterworthBandstop (int order, double f1Hz, double f2Hz, double sampleRate)
{
    auto poles = butterworthPrototypePoles (order);

    const double w1 = prewarp (f1Hz, sampleRate);
    const double w2 = prewarp (f2Hz, sampleRate);
    const double w0 = std::sqrt (w1 * w2);
    const double bw = w2 - w1;

    auto sections = designFromPrototype (poles, BandTransform::bandstop, 0.0, w0, bw, sampleRate);
    normaliseGain (sections, pi); // unity gain at Nyquist
    return sections;
}

//==============================================================================
std::vector<BiquadSection> designFilter (const FilterParams& params, double sampleRate)
{
    constexpr double gpass = 3.0;
    constexpr double gstop = 40.0;
    const double nyquist = sampleRate / 2.0;

    auto clampFreq = [nyquist] (double f) { return std::clamp (f, 0.01, nyquist * 0.999); };

    switch (params.type)
    {
        case FilterType::lowpass:
        case FilterType::highpass:
        {
            const double fcut = clampFreq (params.fcut);
            const double delta = fcut * (params.percentage / 100.0);

            double wp, ws;
            if (params.type == FilterType::lowpass)
            {
                wp = fcut - delta;
                ws = fcut + delta;
            }
            else
            {
                wp = fcut + delta;
                ws = fcut - delta;
            }

            wp = clampFreq (wp);
            ws = clampFreq (ws);

            const int order = FilterDesign::butterworthOrder (gpass, gstop, wp, ws, sampleRate);
            return params.type == FilterType::lowpass
                       ? FilterDesign::butterworthLowpass (order, wp, sampleRate)
                       : FilterDesign::butterworthHighpass (order, wp, sampleRate);
        }

        case FilterType::bandpass:
        case FilterType::bandstop:
        {
            const double f1 = clampFreq (params.fcut1);
            const double f2 = clampFreq (params.fcut2);
            const double d1 = f1 * (params.percentage / 100.0);
            const double d2 = f2 * (params.percentage / 100.0);

            double wp1, wp2, ws1, ws2;
            if (params.type == FilterType::bandpass)
            {
                wp1 = f1 + d1;
                wp2 = f2 - d2;
                ws1 = f1 - d1;
                ws2 = f2 + d2;
            }
            else
            {
                wp1 = f1 - d1;
                wp2 = f2 + d2;
                ws1 = f1 + d1;
                ws2 = f2 - d2;
            }

            wp1 = clampFreq (wp1);
            wp2 = clampFreq (wp2);
            ws1 = clampFreq (ws1);
            ws2 = clampFreq (ws2);

            if (wp2 <= wp1)
                wp2 = std::min (nyquist * 0.999, wp1 * 1.01);

            const int order = std::max (FilterDesign::butterworthOrder (gpass, gstop, wp1, ws1, sampleRate),
                                        FilterDesign::butterworthOrder (gpass, gstop, wp2, ws2, sampleRate));

            return params.type == FilterType::bandpass
                       ? FilterDesign::butterworthBandpass (order, wp1, wp2, sampleRate)
                       : FilterDesign::butterworthBandstop (order, wp1, wp2, sampleRate);
        }

        case FilterType::harmonic:
        {
            // fc = fundamentalMult * centerFrequency, bandwidth = centerFrequency.
            const double center = std::max (1.0, params.centerFrequency);
            const double fc = params.fundamentalMult * center;
            const double f1 = clampFreq (fc - center / 2.0);
            const double f2 = clampFreq (fc + center / 2.0);
            const double d1 = f1 * (params.percentage / 100.0);
            const double d2 = f2 * (params.percentage / 100.0);

            const double wp1 = clampFreq (f1 + d1);
            const double wp2 = clampFreq (f2 - d2);
            const double ws1 = clampFreq (f1 - d1);
            const double ws2 = clampFreq (f2 + d2);

            const int order = std::max (FilterDesign::butterworthOrder (gpass, gstop, wp1, ws1, sampleRate),
                                        FilterDesign::butterworthOrder (gpass, gstop, wp2, ws2, sampleRate));

            return FilterDesign::butterworthBandpass (order, wp1, wp2, sampleRate);
        }
    }

    return {};
}

//==============================================================================
SosFilter::SosFilter (std::vector<BiquadSection> s)
{
    setSections (std::move (s));
}

void SosFilter::updateStateSize()
{
    invA0.resize (sections.size());
    z1.assign (sections.size(), 0.0);
    z2.assign (sections.size(), 0.0);

    for (size_t i = 0; i < sections.size(); ++i)
        invA0[i] = 1.0 / sections[i].a0;
}

void SosFilter::setSections (std::vector<BiquadSection> s)
{
    sections = std::move (s);
    updateStateSize();
}

void SosFilter::reset()
{
    std::fill (z1.begin(), z1.end(), 0.0);
    std::fill (z2.begin(), z2.end(), 0.0);
}

float SosFilter::processSample (float x) noexcept
{
    // Direct Form II with explicit a0:
    //   w = (x - a1*w1 - a2*w2) / a0
    //   y = b0*w + b1*w1 + b2*w2
    // All coefficients and state are doubles; the unnormalised a0 keeps the
    // recursion well conditioned for poles close to the unit circle.
    double y = x;
    for (size_t i = 0; i < sections.size(); ++i)
    {
        const auto& s = sections[i];
        const double w = (y - s.a1 * z1[i] - s.a2 * z2[i]) * invA0[i];
        y = s.b0 * w + s.b1 * z1[i] + s.b2 * z2[i];
        z2[i] = z1[i];
        z1[i] = w;
    }
    return static_cast<float> (y);
}

void SosFilter::process (const float* in, float* out, int numSamples) noexcept
{
    for (int n = 0; n < numSamples; ++n)
        out[n] = processSample (in[n]);
}

void SosFilter::processInPlace (float* data, int numSamples) noexcept
{
    for (int n = 0; n < numSamples; ++n)
        data[n] = processSample (data[n]);
}

void SosFilter::response (double freqHz, double sampleRate, double& magnitudeDb, double& phase) const noexcept
{
    const double w = 2.0 * pi * freqHz / sampleRate;
    const auto h = cascadeResponse (sections, w);
    const double mag = std::abs (h);
    magnitudeDb = 20.0 * std::log10 (std::max (1e-12, mag));
    phase = std::arg (h);
}
} // namespace sv
