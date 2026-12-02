#include "WindowFunctions.h"

#include <cmath>
#include <numbers>

namespace sv
{
// M_PI is not defined by MSVC (a Unix/GCC extension), so use the C++20
// standard constant instead.
constexpr double kTwoPi = 2.0 * std::numbers::pi;

double besselI0 (double x)
{
    // Series expansion, sufficient for kaiser beta <= 50 like scipy's i0.
    double sum = 1.0, term = 1.0, x2 = x / 2.0;
    for (int k = 1; k < 64; ++k)
    {
        term *= x2 / static_cast<double> (k);
        const double inc = term * term;
        sum += inc;
        if (inc < 1e-15 * sum)
            break;
    }
    return sum;
}

std::vector<float> makeWindow (WindowType type, size_t size, float kaiserBeta)
{
    if (size == 0)
        return {};

    std::vector<float> w (size);

    if (size == 1)
    {
        w[0] = 1.0f;
        return w;
    }

    const double nMinus1 = static_cast<double> (size - 1);

    switch (type)
    {
        case WindowType::bartlett:
            for (size_t n = 0; n < size; ++n)
            {
                const double t = (static_cast<double> (n) / nMinus1) * 2.0 - 1.0; // in [-1, 1]
                w[n] = static_cast<float> (1.0 - std::abs (t));
            }
            break;

        case WindowType::blackman:
            for (size_t n = 0; n < size; ++n)
            {
                const double a = kTwoPi * static_cast<double> (n) / nMinus1;
                w[n] = static_cast<float> (0.42 - 0.5 * std::cos (a) + 0.08 * std::cos (2.0 * a));
            }
            break;

        case WindowType::hamming:
            for (size_t n = 0; n < size; ++n)
            {
                const double a = kTwoPi * static_cast<double> (n) / nMinus1;
                w[n] = static_cast<float> (0.54 - 0.46 * std::cos (a));
            }
            break;

        case WindowType::hanning:
            for (size_t n = 0; n < size; ++n)
            {
                const double a = kTwoPi * static_cast<double> (n) / nMinus1;
                w[n] = static_cast<float> (0.5 - 0.5 * std::cos (a));
            }
            break;

        case WindowType::kaiser:
        {
            const double beta = static_cast<double> (kaiserBeta);
            const double denom = besselI0 (beta);
            for (size_t n = 0; n < size; ++n)
            {
                const double t = 2.0 * static_cast<double> (n) / nMinus1 - 1.0; // in [-1, 1]
                w[n] = static_cast<float> (besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - t * t))) / denom);
            }
            break;
        }
    }

    return w;
}
std::vector<float> makeBlackmanHarris (size_t size)
{
    if (size == 0)
        return {};

    const double a0 = 0.35875, a1 = 0.48829, a2 = 0.14128, a3 = 0.01168;
    const double nMinus1 = static_cast<double> (size - 1);

    std::vector<float> w (size);
    for (size_t n = 0; n < size; ++n)
    {
        const double t = kTwoPi * static_cast<double> (n) / nMinus1;
        w[n] = static_cast<float> (a0 - a1 * std::cos (t) + a2 * std::cos (2.0 * t) - a3 * std::cos (3.0 * t));
    }
    return w;
}
} // namespace sv
