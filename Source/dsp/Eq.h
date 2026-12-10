#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace sinefold
{

// A native, zero-latency parametric EQ that understands the parameters used by
// Oratory1990-style correction profiles: peaking and shelving filters with
// frequency, gain and Q. The coefficients follow the RBJ cookbook (the same
// formulas AutoEq, Equalizer APO and JUCE use), so a profile typed into the
// panel gives the intended response.
enum class EqFilterType
{
    lowShelf = 0,
    peak = 1,
    highShelf = 2
};

constexpr int kEqBandCount = 10;

constexpr double kEqMinFrequency = 10.0;
constexpr double kEqMaxFrequency = 30000.0;
constexpr double kEqMinGainDb = -30.0;
constexpr double kEqMaxGainDb = 30.0;
constexpr double kEqMinQ = 0.05;
constexpr double kEqMaxQ = 20.0;
constexpr double kEqMinPreampDb = -48.0;
constexpr double kEqMaxPreampDb = 24.0;
constexpr double kEqDisplayMinHz = 20.0;
constexpr double kEqDisplayMaxHz = 20000.0;

struct EqBand
{
    EqFilterType type = EqFilterType::peak;
    double frequency = 1000.0;
    double gainDb = 0.0;
    double q = 0.707;
};

// Ten neutral bands laid out so an Oratory-style profile can be entered by
// changing gains and, where the profile asks for it, the filter type.
std::array<EqBand, kEqBandCount> defaultEqBands();

struct EqSettings
{
    double preampDb = 0.0;
    std::array<EqBand, kEqBandCount> bands = defaultEqBands();

    // True when the EQ is mathematically transparent: no band has gain and the
    // preamp is 0 dB.
    bool isNeutral() const noexcept;
};

struct BiquadCoefficients
{
    double b0 = 1.0;
    double b1 = 0.0;
    double b2 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;

    // Squared magnitude response at frequencyHz. Squared to avoid a square root
    // in the graph and peak code.
    double magnitudeSquared (double frequencyHz, double sampleRate) const noexcept;
};

bool eqBandIsNeutral (const EqBand& band) noexcept;

BiquadCoefficients makeEqBandCoefficients (const EqBand& band, double sampleRate) noexcept;

// Response of one band in dB. Neutral bands return 0.
double eqBandResponseDb (const EqBand& band, double sampleRate, double frequencyHz) noexcept;

// Summed response of every band in dB, without the preamp.
double eqFilterResponseDb (const EqSettings& settings, double sampleRate,
                           double frequencyHz) noexcept;

// Summed response including the preamp.
double eqResponseDb (const EqSettings& settings, double sampleRate, double frequencyHz) noexcept;

// The highest point of the response (including the preamp) between 20 Hz and
// 20 kHz. Oratory-style corrections can exceed 0 dB even when every band is a
// cut, because overlapping bands add up.
double eqPeakDb (const EqSettings& settings, double sampleRate) noexcept;

// The preamp that puts eqPeakDb() at 0 dB, clamped to the supported preamp
// range. The UI floors this to 0.1 dB before storing it.
double eqNormalisePreampDb (const EqSettings& settings, double sampleRate) noexcept;

// Stereo in-place processor. setSettings() is message-thread only; process()
// is audio-thread only and never allocates, locks or logs. Changes are picked
// up at the next block, so the EQ can be edited while a stream is running.
// Zero latency by construction.
class EqProcessor
{
public:
    EqProcessor() = default;
    explicit EqProcessor (const EqSettings& settings);

    void prepare (double sampleRate, int maxBlockSize) noexcept;
    void setSettings (const EqSettings& settings) noexcept;
    void process (float* left, float* right, int numSamples) noexcept;

    bool isActive() const noexcept;
    double sampleRate() const noexcept;

private:
    struct BandParameters
    {
        std::atomic<int> type { static_cast<int> (EqFilterType::peak) };
        std::atomic<double> frequency { 1000.0 };
        std::atomic<double> gainDb { 0.0 };
        std::atomic<double> q { 0.707 };
    };

    struct BandState
    {
        double z1 = 0.0;
        double z2 = 0.0;
    };

    void rebuildCoefficients() noexcept;
    void clearStates() noexcept;

    std::array<BandParameters, kEqBandCount> parameters_;
    std::array<BiquadCoefficients, kEqBandCount> coefficients_ {};
    std::array<bool, kEqBandCount> bandActive_ {};
    std::array<std::array<BandState, 2>, kEqBandCount> states_ {};

    std::atomic<double> preampGain_ { 1.0 };
    std::atomic<double> sampleRate_ { 48000.0 };
    std::atomic<bool> active_ { false };
    std::atomic<bool> clearStateRequested_ { false };
    std::atomic<std::uint32_t> version_ { 0 };
    std::uint32_t lastVersion_ = 0;
    bool wasActive_ = false;
};

} // namespace sinefold
