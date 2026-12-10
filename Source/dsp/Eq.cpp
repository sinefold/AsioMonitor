#include "dsp/Eq.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace sinefold
{
namespace
{

static_assert (std::atomic<double>::is_always_lock_free,
               "the EQ publishes parameters through lock-free atomics");
static_assert (std::atomic<std::uint32_t>::is_always_lock_free,
               "the EQ version counter must be lock-free on the audio thread");

constexpr double pi = 3.14159265358979323846;
constexpr int peakGridPoints = 1024;

double clampedFrequency (double frequency, double sampleRate) noexcept
{
    const auto nyquist = sampleRate > 0.0 ? sampleRate * 0.49 : 23520.0;
    return std::clamp (frequency, kEqMinFrequency, std::min (kEqMaxFrequency, nyquist));
}

double clampedGain (double gainDb) noexcept
{
    return std::clamp (gainDb, kEqMinGainDb, kEqMaxGainDb);
}

double clampedQ (double q) noexcept
{
    return std::clamp (q, kEqMinQ, kEqMaxQ);
}

double magnitudeDb (const BiquadCoefficients& coefficients, double frequencyHz,
                    double sampleRate) noexcept
{
    if (sampleRate <= 0.0)
        return 0.0;

    const auto frequency = std::clamp (frequencyHz, 0.0, sampleRate * 0.5);
    const auto w = 2.0 * pi * frequency / sampleRate;
    const auto cosW = std::cos (w);
    const auto sinW = std::sin (w);
    const auto cos2W = 2.0 * cosW * cosW - 1.0;
    const auto sin2W = 2.0 * sinW * cosW;

    const auto numReal = coefficients.b0 + coefficients.b1 * cosW + coefficients.b2 * cos2W;
    const auto numImag = -(coefficients.b1 * sinW + coefficients.b2 * sin2W);
    const auto denReal = 1.0 + coefficients.a1 * cosW + coefficients.a2 * cos2W;
    const auto denImag = -(coefficients.a1 * sinW + coefficients.a2 * sin2W);

    const auto numPower = numReal * numReal + numImag * numImag;
    const auto denPower = denReal * denReal + denImag * denImag;

    return 10.0 * std::log10 (std::max (numPower / std::max (denPower, 1.0e-30), 1.0e-24));
}

struct PreparedBand
{
    BiquadCoefficients coefficients;
    bool active = false;
};

std::array<PreparedBand, kEqBandCount> prepareBands (const EqSettings& settings,
                                                    double sampleRate) noexcept
{
    std::array<PreparedBand, kEqBandCount> prepared {};

    for (int i = 0; i < kEqBandCount; ++i)
    {
        const auto& band = settings.bands[static_cast<std::size_t> (i)];

        if (eqBandIsNeutral (band))
            continue;

        prepared[static_cast<std::size_t> (i)].active = true;
        prepared[static_cast<std::size_t> (i)].coefficients =
            makeEqBandCoefficients (band, sampleRate);
    }

    return prepared;
}

double preparedResponseDb (const std::array<PreparedBand, kEqBandCount>& prepared,
                           double sampleRate, double frequencyHz) noexcept
{
    double result = 0.0;

    for (const auto& band : prepared)
    {
        if (band.active)
            result += magnitudeDb (band.coefficients, frequencyHz, sampleRate);
    }

    return result;
}

} // namespace

std::array<EqBand, kEqBandCount> defaultEqBands()
{
    return { {
        { EqFilterType::lowShelf, 40.0, 0.0, 0.707 },
        { EqFilterType::peak, 80.0, 0.0, 1.0 },
        { EqFilterType::peak, 160.0, 0.0, 1.0 },
        { EqFilterType::peak, 320.0, 0.0, 1.0 },
        { EqFilterType::peak, 640.0, 0.0, 1.0 },
        { EqFilterType::peak, 1250.0, 0.0, 1.0 },
        { EqFilterType::peak, 2500.0, 0.0, 1.0 },
        { EqFilterType::peak, 5000.0, 0.0, 1.0 },
        { EqFilterType::peak, 8000.0, 0.0, 1.0 },
        { EqFilterType::highShelf, 10000.0, 0.0, 0.707 }
    } };
}

bool EqSettings::isNeutral() const noexcept
{
    if (std::abs (preampDb) > 1.0e-6)
        return false;

    for (const auto& band : bands)
    {
        if (! eqBandIsNeutral (band))
            return false;
    }

    return true;
}

bool eqBandIsNeutral (const EqBand& band) noexcept
{
    return std::abs (band.gainDb) < 1.0e-4;
}

BiquadCoefficients makeEqBandCoefficients (const EqBand& band, double sampleRate) noexcept
{
    BiquadCoefficients result;

    if (eqBandIsNeutral (band))
        return result;

    if (sampleRate <= 0.0)
        sampleRate = 48000.0;

    const auto frequency = clampedFrequency (band.frequency, sampleRate);
    const auto q = clampedQ (band.q);
    const auto gainDb = clampedGain (band.gainDb);
    const auto amplitude = std::pow (10.0, gainDb / 40.0);

    const auto w0 = 2.0 * pi * frequency / sampleRate;
    const auto cosW0 = std::cos (w0);
    const auto alpha = std::sin (w0) / (2.0 * q);

    double b0 = 1.0;
    double b1 = 0.0;
    double b2 = 0.0;
    double a0 = 1.0;
    double a1 = 0.0;
    double a2 = 0.0;

    switch (band.type)
    {
        case EqFilterType::lowShelf:
        {
            const auto sqrtA = std::sqrt (amplitude);
            b0 = amplitude * ((amplitude + 1.0) - (amplitude - 1.0) * cosW0
                              + 2.0 * sqrtA * alpha);
            b1 = 2.0 * amplitude * ((amplitude - 1.0) - (amplitude + 1.0) * cosW0);
            b2 = amplitude * ((amplitude + 1.0) - (amplitude - 1.0) * cosW0
                              - 2.0 * sqrtA * alpha);
            a0 = (amplitude + 1.0) + (amplitude - 1.0) * cosW0 + 2.0 * sqrtA * alpha;
            a1 = -2.0 * ((amplitude - 1.0) + (amplitude + 1.0) * cosW0);
            a2 = (amplitude + 1.0) + (amplitude - 1.0) * cosW0 - 2.0 * sqrtA * alpha;
            break;
        }

        case EqFilterType::highShelf:
        {
            const auto sqrtA = std::sqrt (amplitude);
            b0 = amplitude * ((amplitude + 1.0) + (amplitude - 1.0) * cosW0
                              + 2.0 * sqrtA * alpha);
            b1 = -2.0 * amplitude * ((amplitude - 1.0) + (amplitude + 1.0) * cosW0);
            b2 = amplitude * ((amplitude + 1.0) + (amplitude - 1.0) * cosW0
                              - 2.0 * sqrtA * alpha);
            a0 = (amplitude + 1.0) - (amplitude - 1.0) * cosW0 + 2.0 * sqrtA * alpha;
            a1 = 2.0 * ((amplitude - 1.0) - (amplitude + 1.0) * cosW0);
            a2 = (amplitude + 1.0) - (amplitude - 1.0) * cosW0 - 2.0 * sqrtA * alpha;
            break;
        }

        case EqFilterType::peak:
        default:
            b0 = 1.0 + alpha * amplitude;
            b1 = -2.0 * cosW0;
            b2 = 1.0 - alpha * amplitude;
            a0 = 1.0 + alpha / amplitude;
            a1 = -2.0 * cosW0;
            a2 = 1.0 - alpha / amplitude;
            break;
    }

    if (std::abs (a0) < 1.0e-12)
        return result;

    result.b0 = b0 / a0;
    result.b1 = b1 / a0;
    result.b2 = b2 / a0;
    result.a1 = a1 / a0;
    result.a2 = a2 / a0;
    return result;
}

double BiquadCoefficients::magnitudeSquared (double frequencyHz, double sampleRate) const noexcept
{
    if (sampleRate <= 0.0)
        return 1.0;

    const auto frequency = std::clamp (frequencyHz, 0.0, sampleRate * 0.5);
    const auto w = 2.0 * pi * frequency / sampleRate;
    const auto cosW = std::cos (w);
    const auto sinW = std::sin (w);
    const auto cos2W = 2.0 * cosW * cosW - 1.0;
    const auto sin2W = 2.0 * sinW * cosW;

    const auto numReal = b0 + b1 * cosW + b2 * cos2W;
    const auto numImag = -(b1 * sinW + b2 * sin2W);
    const auto denReal = 1.0 + a1 * cosW + a2 * cos2W;
    const auto denImag = -(a1 * sinW + a2 * sin2W);

    const auto numPower = numReal * numReal + numImag * numImag;
    const auto denPower = denReal * denReal + denImag * denImag;
    return numPower / std::max (denPower, 1.0e-30);
}

double eqBandResponseDb (const EqBand& band, double sampleRate, double frequencyHz) noexcept
{
    if (eqBandIsNeutral (band))
        return 0.0;

    const auto coefficients = makeEqBandCoefficients (band, sampleRate);
    return magnitudeDb (coefficients, frequencyHz, sampleRate);
}

double eqFilterResponseDb (const EqSettings& settings, double sampleRate,
                           double frequencyHz) noexcept
{
    double result = 0.0;

    for (const auto& band : settings.bands)
    {
        if (! eqBandIsNeutral (band))
            result += magnitudeDb (makeEqBandCoefficients (band, sampleRate),
                                   frequencyHz, sampleRate);
    }

    return result;
}

double eqResponseDb (const EqSettings& settings, double sampleRate, double frequencyHz) noexcept
{
    return eqFilterResponseDb (settings, sampleRate, frequencyHz)
           + std::clamp (settings.preampDb, kEqMinPreampDb, kEqMaxPreampDb);
}

double eqPeakDb (const EqSettings& settings, double sampleRate) noexcept
{
    const auto prepared = prepareBands (settings, sampleRate);
    const auto nyquist = sampleRate > 0.0 ? sampleRate * 0.5 : 24000.0;
    const auto upper = std::min (kEqDisplayMaxHz, nyquist * 0.999);

    double peak = -std::numeric_limits<double>::infinity();

    for (int i = 0; i < peakGridPoints; ++i)
    {
        const auto t = static_cast<double> (i) / static_cast<double> (peakGridPoints - 1);
        const auto frequency = kEqDisplayMinHz
                               * std::pow (upper / kEqDisplayMinHz, t);
        peak = std::max (peak, preparedResponseDb (prepared, sampleRate, frequency));
    }

    // A high-Q peak can fall between two log-spaced points.
    for (const auto& band : settings.bands)
    {
        if (eqBandIsNeutral (band))
            continue;

        const auto frequency = std::clamp (band.frequency, kEqDisplayMinHz, upper);
        peak = std::max (peak, preparedResponseDb (prepared, sampleRate, frequency));
    }

    if (! std::isfinite (peak))
        peak = 0.0;

    return peak + std::clamp (settings.preampDb, kEqMinPreampDb, kEqMaxPreampDb);
}

double eqNormalisePreampDb (const EqSettings& settings, double sampleRate) noexcept
{
    auto flat = settings;
    flat.preampDb = 0.0;

    const auto peak = eqPeakDb (flat, sampleRate);
    return std::clamp (-peak, kEqMinPreampDb, kEqMaxPreampDb);
}

EqProcessor::EqProcessor (const EqSettings& settings)
{
    setSettings (settings);
}

void EqProcessor::prepare (double sampleRate, int) noexcept
{
    sampleRate_.store (sampleRate > 0.0 ? sampleRate : 48000.0,
                       std::memory_order_relaxed);
    clearStateRequested_.store (true, std::memory_order_release);
    version_.fetch_add (1, std::memory_order_release);
}

void EqProcessor::setSettings (const EqSettings& settings) noexcept
{
    for (int i = 0; i < kEqBandCount; ++i)
    {
        const auto& band = settings.bands[static_cast<std::size_t> (i)];
        auto& parameters = parameters_[static_cast<std::size_t> (i)];
        const auto type = std::clamp (static_cast<int> (band.type), 0, 2);

        parameters.type.store (type, std::memory_order_relaxed);
        parameters.frequency.store (std::clamp (band.frequency, kEqMinFrequency,
                                               kEqMaxFrequency),
                                    std::memory_order_relaxed);
        parameters.gainDb.store (clampedGain (band.gainDb), std::memory_order_relaxed);
        parameters.q.store (clampedQ (band.q), std::memory_order_relaxed);
    }

    const auto preamp = std::clamp (settings.preampDb, kEqMinPreampDb, kEqMaxPreampDb);
    preampGain_.store (std::pow (10.0, preamp / 20.0), std::memory_order_relaxed);
    active_.store (! settings.isNeutral(), std::memory_order_relaxed);

    // Release after every parameter write so the audio thread that observes the
    // new version also observes consistent parameter values.
    version_.fetch_add (1, std::memory_order_release);
}

void EqProcessor::process (float* left, float* right, int numSamples) noexcept
{
    if (left == nullptr || right == nullptr || numSamples <= 0
        || ! active_.load (std::memory_order_acquire))
    {
        wasActive_ = false;
        return;
    }

    const juce::ScopedNoDenormals noDenormals;

    const auto version = version_.load (std::memory_order_acquire);

    if (version != lastVersion_)
    {
        rebuildCoefficients();
        lastVersion_ = version;
    }

    if (clearStateRequested_.exchange (false, std::memory_order_acq_rel) || ! wasActive_)
        clearStates();

    wasActive_ = true;

    const auto preampGain = preampGain_.load (std::memory_order_relaxed);

    for (int n = 0; n < numSamples; ++n)
    {
        double sampleLeft = static_cast<double> (left[n]) * preampGain;
        double sampleRight = static_cast<double> (right[n]) * preampGain;

        for (int band = 0; band < kEqBandCount; ++band)
        {
            if (! bandActive_[static_cast<std::size_t> (band)])
                continue;

            const auto& c = coefficients_[static_cast<std::size_t> (band)];
            auto& state = states_[static_cast<std::size_t> (band)];

            {
                const auto output = c.b0 * sampleLeft + state[0].z1;
                state[0].z1 = c.b1 * sampleLeft - c.a1 * output + state[0].z2;
                state[0].z2 = c.b2 * sampleLeft - c.a2 * output;
                sampleLeft = output;
            }

            {
                const auto output = c.b0 * sampleRight + state[1].z1;
                state[1].z1 = c.b1 * sampleRight - c.a1 * output + state[1].z2;
                state[1].z2 = c.b2 * sampleRight - c.a2 * output;
                sampleRight = output;
            }
        }

        left[n] = static_cast<float> (sampleLeft);
        right[n] = static_cast<float> (sampleRight);
    }
}

bool EqProcessor::isActive() const noexcept
{
    return active_.load (std::memory_order_acquire);
}

double EqProcessor::sampleRate() const noexcept
{
    return sampleRate_.load (std::memory_order_relaxed);
}

void EqProcessor::rebuildCoefficients() noexcept
{
    const auto sampleRate = sampleRate_.load (std::memory_order_relaxed);

    for (int i = 0; i < kEqBandCount; ++i)
    {
        const auto& parameters = parameters_[static_cast<std::size_t> (i)];
        EqBand band;
        band.type = static_cast<EqFilterType> (
            std::clamp (parameters.type.load (std::memory_order_relaxed), 0, 2));
        band.frequency = parameters.frequency.load (std::memory_order_relaxed);
        band.gainDb = parameters.gainDb.load (std::memory_order_relaxed);
        band.q = parameters.q.load (std::memory_order_relaxed);

        auto& active = bandActive_[static_cast<std::size_t> (i)];

        if (eqBandIsNeutral (band))
        {
            active = false;
            coefficients_[static_cast<std::size_t> (i)] = BiquadCoefficients {};
            states_[static_cast<std::size_t> (i)] = {};
            continue;
        }

        active = true;
        coefficients_[static_cast<std::size_t> (i)] =
            makeEqBandCoefficients (band, sampleRate);
    }
}

void EqProcessor::clearStates() noexcept
{
    for (auto& state : states_)
        state = {};
}

} // namespace sinefold
