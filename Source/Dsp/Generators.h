#pragma once

#include "Types.h"

#include <cstdint>
#include <vector>

namespace sv
{
//==============================================================================
// Deterministic signal generators (mirror the Python generator modules).

/** y = amplitude * cos(2*pi*f*t + phase) + offset */
Signal pureTone (double durationS, double amplitude, double frequencyHz,
                 double phaseRadians, double offset, double sampleRate);

/** y = sum_i amp_i * sin(2*pi*f_i*t) */
Signal freeAddition (double durationS, const std::vector<double>& frequenciesHz,
                     const std::vector<double>& amplitudes, double sampleRate);

/** scipy.signal.square(2*pi*f*t + phase, duty) * amplitude + offset.
    duty in (0, 1]: fraction of the period the signal is +1. */
Signal squareWave (double durationS, double amplitude, double frequencyHz,
                   double phaseRadians, double duty, double offset, double sampleRate);

/** scipy.signal.sawtooth(2*pi*f*t + phase, width) * amplitude + offset.
    width in (0, 1]: rises from -1 to 1 on [0, width*2*pi) then drops to -1. */
Signal sawtoothWave (double durationS, double amplitude, double frequencyHz,
                     double phaseRadians, double width, double offset, double sampleRate);

//==============================================================================
// Noise generation (mirrors colorednoise.powerlaw_psd_gaussian + normalisation
// applied by GenerateNoise.plot_noise).

enum class NoiseType
{
    white, // beta = 0
    pink,  // beta = 1
    brown  // beta = 2
};

/** Power-law (1/f^beta) Gaussian noise, normalised to unit standard deviation
    like colorednoise.powerlaw_psd_gaussian. */
std::vector<float> powerLawNoise (double beta, int numSamples, uint32_t seed);

/** Noise of the requested type, normalised to unit *peak* amplitude
    (matching plot_noise: amplitude * noise / max(|noise|)). */
Signal noise (NoiseType type, double durationS, double amplitude, double sampleRate, uint32_t seed);
} // namespace sv
