#include "TestFramework.h"

#include "chain/MonitorChain.h"
#include "config/Settings.h"
#include "dsp/Eq.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <algorithm>
#include <cmath>
#include <vector>

using namespace sinefold;

namespace
{

EqSettings singleBand (EqFilterType type, double frequency, double gainDb, double q)
{
    EqSettings settings;
    settings.bands[0] = { type, frequency, gainDb, q };
    return settings;
}

// The profile from the Oratory1990 screenshot: ten bands, two shelving.
EqSettings oratoryExample()
{
    EqSettings settings;

    settings.bands[0] = { EqFilterType::peak, 40.0, -4.6, 0.60 };
    settings.bands[1] = { EqFilterType::lowShelf, 105.0, 5.5, 0.71 };
    settings.bands[2] = { EqFilterType::peak, 150.0, -4.3, 0.80 };
    settings.bands[3] = { EqFilterType::peak, 335.0, 5.7, 1.30 };
    settings.bands[4] = { EqFilterType::peak, 1600.0, 1.6, 1.20 };
    settings.bands[5] = { EqFilterType::peak, 2600.0, -1.1, 2.00 };
    settings.bands[6] = { EqFilterType::peak, 4300.0, -4.5, 4.00 };
    settings.bands[7] = { EqFilterType::peak, 5300.0, 5.5, 1.00 };
    settings.bands[8] = { EqFilterType::peak, 5700.0, -3.5, 4.00 };
    settings.bands[9] = { EqFilterType::highShelf, 10000.0, -1.0, 0.71 };

    return settings;
}

double sineRmsGain (const EqSettings& settings, double frequency, double sampleRate,
                    int numSamples)
{
    EqProcessor processor (settings);
    processor.prepare (sampleRate, numSamples);

    std::vector<float> left (static_cast<std::size_t> (numSamples));
    std::vector<float> right (static_cast<std::size_t> (numSamples));

    constexpr double inputAmplitude = 0.1;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto value = static_cast<float> (
            inputAmplitude * std::sin (2.0 * 3.141592653589793 * frequency
                                       * static_cast<double> (i) / sampleRate));
        left[static_cast<std::size_t> (i)] = value;
        right[static_cast<std::size_t> (i)] = value;
    }

    processor.process (left.data(), right.data(), numSamples);

    const auto skip = numSamples / 4;
    double inputPower = 0.0;
    double outputPower = 0.0;

    for (int i = skip; i < numSamples; ++i)
    {
        const auto input = inputAmplitude
                           * std::sin (2.0 * 3.141592653589793 * frequency
                                       * static_cast<double> (i) / sampleRate);
        const auto output = static_cast<double> (left[static_cast<std::size_t> (i)]);
        inputPower += input * input;
        outputPower += output * output;
    }

    if (inputPower <= 0.0)
        return 1.0;

    return std::sqrt (outputPower / inputPower);
}

} // namespace

TEST_CASE (eq_defaults_are_neutral)
{
    EqSettings settings;
    CHECK (settings.isNeutral());
    CHECK_EQ ((int) settings.bands.size(), kEqBandCount);

    for (const auto& band : settings.bands)
        CHECK (eqBandIsNeutral (band));
}

TEST_CASE (eq_peak_response_matches_the_requested_gain)
{
    const auto settings = singleBand (EqFilterType::peak, 1000.0, 6.0, 1.0);
    constexpr double sampleRate = 48000.0;

    CHECK_NEAR (eqBandResponseDb (settings.bands[0], sampleRate, 1000.0), 6.0, 0.01);
    CHECK_NEAR (eqBandResponseDb (settings.bands[0], sampleRate, 20.0), 0.0, 0.02);
    CHECK_NEAR (eqBandResponseDb (settings.bands[0], sampleRate, 20000.0), 0.0, 0.02);
    CHECK_NEAR (eqPeakDb (settings, sampleRate), 6.0, 0.02);
}

TEST_CASE (eq_shelf_responses_follow_oratory_q)
{
    constexpr double sampleRate = 48000.0;

    const auto lowShelf = singleBand (EqFilterType::lowShelf, 105.0, 5.5, 0.71);
    CHECK_NEAR (eqBandResponseDb (lowShelf.bands[0], sampleRate, 20.0), 5.5, 0.1);
    CHECK_NEAR (eqBandResponseDb (lowShelf.bands[0], sampleRate, 10000.0), 0.0, 0.05);

    const auto highShelf = singleBand (EqFilterType::highShelf, 10000.0, -1.0, 0.71);
    CHECK_NEAR (eqBandResponseDb (highShelf.bands[0], sampleRate, 20000.0), -1.0, 0.1);
    CHECK_NEAR (eqBandResponseDb (highShelf.bands[0], sampleRate, 100.0), 0.0, 0.05);
}

TEST_CASE (eq_oratory_profile_normalises_to_zero_db)
{
    auto settings = oratoryExample();
    constexpr double sampleRate = 48000.0;

    CHECK (eqPeakDb (settings, sampleRate) > 0.0);

    settings.preampDb = eqNormalisePreampDb (settings, sampleRate);
    CHECK_NEAR (eqPeakDb (settings, sampleRate), 0.0, 0.05);
}

TEST_CASE (eq_oratory_profile_keeps_the_signal_audible)
{
    auto settings = oratoryExample();
    settings.preampDb = -4.3;

    const auto gain = sineRmsGain (settings, 1000.0, 48000.0, 48000);
    CHECK (std::isfinite (gain));
    CHECK (gain > 0.05);
    CHECK (gain < 20.0);
}

TEST_CASE (eq_processor_is_bit_exact_when_neutral)
{
    EqProcessor processor (EqSettings {});
    processor.prepare (48000.0, 128);

    std::vector<float> left { 0.2f, -0.7f, 1.5f, -0.0001f };
    std::vector<float> right { -0.2f, 0.7f, -1.5f, 0.0001f };
    const auto leftCopy = left;
    const auto rightCopy = right;

    CHECK (! processor.isActive());
    processor.process (left.data(), right.data(), (int) left.size());

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        CHECK_EQ (left[i], leftCopy[i]);
        CHECK_EQ (right[i], rightCopy[i]);
    }
}

TEST_CASE (eq_processor_applies_the_preamp)
{
    auto settings = EqSettings {};
    settings.preampDb = -6.0;

    EqProcessor processor (settings);
    processor.prepare (48000.0, 128);

    std::vector<float> left (128, 0.5f);
    std::vector<float> right (128, -0.5f);

    CHECK (processor.isActive());
    processor.process (left.data(), right.data(), (int) left.size());

    const auto expected = 0.5f * std::pow (10.0f, -6.0f / 20.0f);
    CHECK_NEAR (left[0], expected, 1e-6);
    CHECK_NEAR (right[0], -expected, 1e-6);
}

TEST_CASE (eq_processor_boosts_a_sine_by_the_band_gain)
{
    const auto settings = singleBand (EqFilterType::peak, 1000.0, 6.0, 1.0);
    const auto gain = sineRmsGain (settings, 1000.0, 48000.0, 48000);

    CHECK_NEAR (gain, 2.0, 0.05);
}

TEST_CASE (eq_processor_picks_up_settings_changes_while_running)
{
    EqProcessor processor (singleBand (EqFilterType::peak, 1000.0, 6.0, 1.0));
    processor.prepare (48000.0, 4096);

    std::vector<float> left (4096);
    std::vector<float> right (4096);

    for (int i = 0; i < 4096; ++i)
    {
        const auto value = static_cast<float> (
            0.1 * std::sin (2.0 * 3.141592653589793 * 1000.0 * i / 48000.0));
        left[static_cast<std::size_t> (i)] = value;
        right[static_cast<std::size_t> (i)] = value;
    }

    processor.process (left.data(), right.data(), 4096);
    CHECK (std::abs (left[4000]) > 0.15f);

    processor.setSettings (EqSettings {});
    CHECK (! processor.isActive());

    std::fill (left.begin(), left.end(), 0.25f);
    std::fill (right.begin(), right.end(), 0.25f);
    processor.process (left.data(), right.data(), 4096);
    CHECK_NEAR (left[0], 0.25f, 1e-6);
}

TEST_CASE (eq_settings_round_trip_json)
{
    const auto file = juce::File::createTempFile (".json");
    Settings settings;

    auto& eq = settings.chains[0].eq;
    eq.preampDb = -3.4;
    eq.bands[0] = { EqFilterType::lowShelf, 55.0, 4.2, 0.9 };
    eq.bands[9] = { EqFilterType::highShelf, 9500.0, -2.1, 0.6 };

    std::string error;
    CHECK (settings.saveToFile (file, error));
    CHECK (error.empty());

    const auto loaded = Settings::loadFromFile (file, error);
    CHECK (error.empty());
    CHECK_NEAR (loaded.chains[0].eq.preampDb, -3.4, 1e-9);
    CHECK (loaded.chains[0].eq.bands[0].type == EqFilterType::lowShelf);
    CHECK_NEAR (loaded.chains[0].eq.bands[0].frequency, 55.0, 1e-9);
    CHECK_NEAR (loaded.chains[0].eq.bands[0].gainDb, 4.2, 1e-9);
    CHECK_NEAR (loaded.chains[0].eq.bands[0].q, 0.9, 1e-9);
    CHECK (loaded.chains[0].eq.bands[9].type == EqFilterType::highShelf);

    file.deleteFile();
}

TEST_CASE (eq_profile_round_trips_json)
{
    const auto file = juce::File::createTempFile (".json");

    EqSettings eq = oratoryExample();
    eq.preampDb = -4.3;

    std::string error;
    CHECK (saveEqProfileToFile (eq, "Oratory test", file, error));
    CHECK (error.empty());

    EqSettings loaded;
    std::string name;
    CHECK (loadEqProfileFromFile (file, loaded, name, error));
    CHECK (error.empty());
    CHECK_EQ (name, std::string ("Oratory test"));
    CHECK_NEAR (loaded.preampDb, -4.3, 1e-9);
    CHECK (loaded.bands[1].type == EqFilterType::lowShelf);
    CHECK (loaded.bands[9].type == EqFilterType::highShelf);
    CHECK_NEAR (loaded.bands[6].gainDb, -4.5, 1e-9);
    CHECK_NEAR (loaded.bands[6].q, 4.0, 1e-9);

    file.deleteFile();
}

TEST_CASE (eq_profile_accepts_bare_and_oratory_style_fields)
{
    const auto file = juce::File::createTempFile (".json");
    CHECK (file.replaceWithText (
        "{\"preampDb\":-2.0,\"bands\":["
        "{\"type\":\"LOW_SHELF\",\"frequency\":105,\"gain\":5.5,\"q\":0.71},"
        "{\"type\":\"PEAK\",\"frequency\":1600,\"gainDb\":1.6,\"q\":1.2}]}"));

    EqSettings eq;
    std::string name;
    std::string error;
    CHECK (loadEqProfileFromFile (file, eq, name, error));
    CHECK (error.empty());
    CHECK_NEAR (eq.preampDb, -2.0, 1e-9);
    CHECK (eq.bands[0].type == EqFilterType::lowShelf);
    CHECK_NEAR (eq.bands[0].gainDb, 5.5, 1e-9);
    CHECK (eq.bands[1].type == EqFilterType::peak);
    CHECK_NEAR (eq.bands[1].frequency, 1600.0, 1e-9);

    file.deleteFile();
}

TEST_CASE (eq_profile_rejects_other_json_files)
{
    const auto file = juce::File::createTempFile (".json");

    Settings settings;
    std::string error;
    CHECK (settings.saveToFile (file, error));

    EqSettings eq;
    std::string name;
    error.clear();
    CHECK (! loadEqProfileFromFile (file, eq, name, error));
    CHECK (! error.empty());

    file.deleteFile();
}

TEST_CASE (eq_round_trips_in_a_chain_file)
{
    const auto file = juce::File::createTempFile (".json");

    ChainSettings chain;
    chain.name = "HD 600";
    chain.eq.preampDb = -6.0;
    chain.eq.bands[3] = { EqFilterType::peak, 335.0, 5.7, 1.3 };

    std::string error;
    CHECK (saveChainToFile (chain, file, error));
    CHECK (error.empty());

    ChainSettings loaded;
    CHECK (loadChainFromFile (file, loaded, error));
    CHECK (error.empty());
    CHECK_NEAR (loaded.eq.preampDb, -6.0, 1e-9);
    CHECK_NEAR (loaded.eq.bands[3].frequency, 335.0, 1e-9);
    CHECK_NEAR (loaded.eq.bands[3].gainDb, 5.7, 1e-9);

    file.deleteFile();
}

TEST_CASE (monitor_chain_picks_up_an_eq_edit_after_prepare)
{
    MonitorChain chain ({}, EqSettings {});
    chain.prepare (48000.0, 128);

    CHECK (! chain.isActive());

    chain.eq().setSettings (singleBand (EqFilterType::peak, 1000.0, 6.0, 1.0));
    CHECK (chain.isActive());

    std::vector<float> left (128, 0.0f);
    std::vector<float> right (128, 0.0f);
    left[0] = 0.5f;
    right[0] = -0.5f;

    chain.process (left.data(), right.data(), 128);
    CHECK (std::abs (left[0]) > 0.0f);
}

TEST_CASE (eq_profile_monitor_chain_renders_a_long_block)
{
    auto settings = oratoryExample();
    settings.preampDb = -4.3;

    MonitorChain chain ({}, settings);
    chain.prepare (48000.0, 512);

    constexpr int total = 48000;
    std::vector<float> left (total);
    std::vector<float> right (total);

    for (int i = 0; i < total; ++i)
    {
        const auto value = 0.25f * static_cast<float> (
            std::sin (2.0 * 3.141592653589793 * 1000.0 * i / 48000.0));
        left[static_cast<std::size_t> (i)] = value;
        right[static_cast<std::size_t> (i)] = -value;
    }

    for (int offset = 0; offset < total; offset += 512)
    {
        const auto count = std::min (512, total - offset);
        chain.process (left.data() + offset, right.data() + offset, count);
    }

    double sum = 0.0;

    for (int i = total / 2; i < total; ++i)
        sum += static_cast<double> (left[static_cast<std::size_t> (i)])
               * left[static_cast<std::size_t> (i)];

    CHECK (std::sqrt (sum / (total / 2.0)) > 0.05);
}

TEST_CASE (monitor_chain_applies_eq_with_zero_latency_and_no_slots)
{
    auto settings = singleBand (EqFilterType::peak, 1000.0, 6.0, 1.0);
    MonitorChain chain ({}, settings);

    chain.prepare (48000.0, 128);

    CHECK (chain.isActive());
    CHECK_EQ (chain.latencySamples(), 0);
    CHECK (chain.lastError().empty());

    std::vector<float> left (128, 0.0f);
    std::vector<float> right (128, 0.0f);
    left[0] = 0.5f;
    right[0] = -0.5f;

    chain.process (left.data(), right.data(), 128);

    bool changed = false;

    for (float value : left)
    {
        if (std::abs (value) > 1.0e-6f)
        {
            changed = true;
            break;
        }
    }

    CHECK (changed);
}
