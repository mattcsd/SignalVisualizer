#pragma once

#include "Types.h"

#include <vector>

namespace sv
{
/** Generates window functions matching NumPy/scipy definitions used in
    the original Python code (np.bartlett, np.blackman, np.hamming,
    np.hanning, np.kaiser).

    np.bartlett(N) == scipy.signal.windows.bartlett(N, sym=True):
        w[n] = 1 - |(n/(N-1))*2 - 1|
    np.hamming / np.hanning are the *symmetric* windows:
        hamming : 0.54 - 0.46 cos(2*pi*n/(N-1))
        hanning : 0.50 - 0.50 cos(2*pi*n/(N-1))
    np.blackman is the classic 3-term Blackman:
        0.42 - 0.5 cos(2*pi*n/(N-1)) + 0.08 cos(4*pi*n/(N-1))
    np.kaiser(N, beta) uses the modified Bessel function of the first kind.

    For N == 1 all functions return a single sample of value 1.
*/
std::vector<float> makeWindow (WindowType type, size_t size, float kaiserBeta = 0.0f);

/** Calculates the modified Bessel function of the first kind, order 0.
    Used only for Kaiser windows (matches np.kaiser's use of scipy's i0). */
double besselI0 (double x);

/** Four-term Blackman-Harris window (scipy.signal.windows.blackmanharris):
      a0 - a1 cos(2 pi n/(N-1)) + a2 cos(4 pi n/(N-1)) - a3 cos(6 pi n/(N-1))
    with a = {0.35875, 0.48829, 0.14128, 0.01168}. */
std::vector<float> makeBlackmanHarris (size_t size);
} // namespace sv
