#pragma once

#include "asiosys.h"
#include "asio.h"

namespace sinefold
{

enum class SampleFormat
{
    Int16,
    Int24,
    Int32,
    Int32_16,
    Int32_18,
    Int32_20,
    Int32_24,
    Float32,
    Float64,
    Unsupported
};

SampleFormat sampleFormatFromAsio (ASIOSampleType type) noexcept;
int sampleFormatBytes (SampleFormat format) noexcept;

// Converts ASIO-native samples to float for the VST chain and back. Values
// outside [-1, 1] are clamped on the way out.
void asioToFloat (const void* source, float* destination, int numSamples, SampleFormat format) noexcept;
void floatToAsio (const float* source, void* destination, int numSamples, SampleFormat format) noexcept;

} // namespace sinefold
