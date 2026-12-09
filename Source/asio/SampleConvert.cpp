#include "asio/SampleConvert.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace sinefold
{
namespace
{

template <typename T>
T loadAs (const void* source) noexcept
{
    T value;
    std::memcpy (&value, source, sizeof (T));
    return value;
}

template <typename T>
void storeAs (void* destination, T value) noexcept
{
    std::memcpy (destination, &value, sizeof (T));
}

float signed24ToFloat (const void* source) noexcept
{
    const auto* bytes = static_cast<const std::uint8_t*> (source);
    std::uint32_t value = static_cast<std::uint32_t> (bytes[0])
                        | (static_cast<std::uint32_t> (bytes[1]) << 8)
                        | (static_cast<std::uint32_t> (bytes[2]) << 16);

    if ((value & 0x800000u) != 0)
        value |= 0xff000000u;

    return static_cast<float> (static_cast<std::int32_t> (value)) / 8388608.0f;
}

void floatToSigned24 (void* destination, float value) noexcept
{
    const double scaled = std::clamp (static_cast<double> (value), -1.0, 1.0) * 8388607.0;
    const auto sample = static_cast<std::int32_t> (std::llround (scaled));
    auto* bytes = static_cast<std::uint8_t*> (destination);
    bytes[0] = static_cast<std::uint8_t> (sample & 0xff);
    bytes[1] = static_cast<std::uint8_t> ((sample >> 8) & 0xff);
    bytes[2] = static_cast<std::uint8_t> ((sample >> 16) & 0xff);
}

std::int32_t floatToInt32 (float value) noexcept
{
    const double scaled = std::clamp (static_cast<double> (value), -1.0, 1.0) * 2147483647.0;
    return static_cast<std::int32_t> (std::llround (scaled));
}

std::int16_t floatToInt16 (float value) noexcept
{
    const double scaled = std::clamp (static_cast<double> (value), -1.0, 1.0) * 32767.0;
    return static_cast<std::int16_t> (std::llround (scaled));
}

} // namespace

SampleFormat sampleFormatFromAsio (ASIOSampleType type) noexcept
{
    switch (type)
    {
        case ASIOSTInt16LSB:   return SampleFormat::Int16;
        case ASIOSTInt24LSB:   return SampleFormat::Int24;
        case ASIOSTInt32LSB:   return SampleFormat::Int32;
        case ASIOSTInt32LSB16: return SampleFormat::Int32_16;
        case ASIOSTInt32LSB18: return SampleFormat::Int32_18;
        case ASIOSTInt32LSB20: return SampleFormat::Int32_20;
        case ASIOSTInt32LSB24: return SampleFormat::Int32_24;
        case ASIOSTFloat32LSB: return SampleFormat::Float32;
        case ASIOSTFloat64LSB: return SampleFormat::Float64;
        default:               return SampleFormat::Unsupported;
    }
}

int sampleFormatBytes (SampleFormat format) noexcept
{
    switch (format)
    {
        case SampleFormat::Int16:    return 2;
        case SampleFormat::Int24:    return 3;
        case SampleFormat::Int32:    return 4;
        case SampleFormat::Int32_16: return 4;
        case SampleFormat::Int32_18: return 4;
        case SampleFormat::Int32_20: return 4;
        case SampleFormat::Int32_24: return 4;
        case SampleFormat::Float32:  return 4;
        case SampleFormat::Float64:  return 8;
        case SampleFormat::Unsupported: return 0;
    }

    return 0;
}

void asioToFloat (const void* source, float* destination, int numSamples, SampleFormat format) noexcept
{
    switch (format)
    {
        case SampleFormat::Int16:
            for (int i = 0; i < numSamples; ++i)
                destination[i] = static_cast<float> (loadAs<std::int16_t> (static_cast<const std::uint8_t*> (source) + i * 2)) / 32768.0f;
            break;

        case SampleFormat::Int24:
            for (int i = 0; i < numSamples; ++i)
                destination[i] = signed24ToFloat (static_cast<const std::uint8_t*> (source) + i * 3);
            break;

        case SampleFormat::Int32:
        case SampleFormat::Int32_16:
        case SampleFormat::Int32_18:
        case SampleFormat::Int32_20:
        case SampleFormat::Int32_24:
            for (int i = 0; i < numSamples; ++i)
                destination[i] = static_cast<float> (loadAs<std::int32_t> (static_cast<const std::uint8_t*> (source) + i * 4)) / 2147483648.0f;
            break;

        case SampleFormat::Float32:
            std::memcpy (destination, source, static_cast<std::size_t> (numSamples) * sizeof (float));
            break;

        case SampleFormat::Float64:
            for (int i = 0; i < numSamples; ++i)
                destination[i] = static_cast<float> (loadAs<double> (static_cast<const std::uint8_t*> (source) + i * 8));
            break;

        case SampleFormat::Unsupported:
            std::fill (destination, destination + numSamples, 0.0f);
            break;
    }
}

void floatToAsio (const float* source, void* destination, int numSamples, SampleFormat format) noexcept
{
    switch (format)
    {
        case SampleFormat::Int16:
            for (int i = 0; i < numSamples; ++i)
                storeAs<std::int16_t> (static_cast<std::uint8_t*> (destination) + i * 2, floatToInt16 (source[i]));
            break;

        case SampleFormat::Int24:
            for (int i = 0; i < numSamples; ++i)
                floatToSigned24 (static_cast<std::uint8_t*> (destination) + i * 3, source[i]);
            break;

        case SampleFormat::Int32:
        case SampleFormat::Int32_16:
        case SampleFormat::Int32_18:
        case SampleFormat::Int32_20:
        case SampleFormat::Int32_24:
            for (int i = 0; i < numSamples; ++i)
                storeAs<std::int32_t> (static_cast<std::uint8_t*> (destination) + i * 4, floatToInt32 (source[i]));
            break;

        case SampleFormat::Float32:
            std::memcpy (destination, source, static_cast<std::size_t> (numSamples) * sizeof (float));
            break;

        case SampleFormat::Float64:
            for (int i = 0; i < numSamples; ++i)
                storeAs<double> (static_cast<std::uint8_t*> (destination) + i * 8, static_cast<double> (source[i]));
            break;

        case SampleFormat::Unsupported:
            break;
    }
}

} // namespace sinefold
