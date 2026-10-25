#include "Types.h"

#include <stdexcept>

namespace sv
{
void StftParams::validate (double sampleRate) const
{
    if (minFrequencyHz < 0.0)
        throw std::invalid_argument ("Frequency values cannot be negative");

    if (maxFrequencyHz > 0.0 && minFrequencyHz >= maxFrequencyHz)
        throw std::invalid_argument ("Minimum frequency must be less than maximum frequency");

    if (maxFrequencyHz > sampleRate / 2.0)
        throw std::invalid_argument ("Maximum frequency cannot exceed the Nyquist frequency");

    if (windowSizeSeconds <= 0.0)
        throw std::invalid_argument ("Window size must be positive");

    if (overlapSeconds < 0.0)
        throw std::invalid_argument ("Overlap cannot be negative");

    if (overlapSeconds >= windowSizeSeconds)
        throw std::invalid_argument ("Overlap must be smaller than window size");
}
} // namespace sv
