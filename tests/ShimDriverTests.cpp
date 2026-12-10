#include "TestFramework.h"

#include "asio/SampleConvert.h"
#include "asio/ShimDriver.h"
#include "chain/OutputChain.h"
#include "chain/ChainBank.h"
#include "chain/MonitorChain.h"
#include "chain/VstChain.h"
#include "config/Settings.h"
#include "dsp/Eq.h"
#include "FakeAsioDriver.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace sinefold;

namespace
{

struct TestState
{
    bool bufferSwitchCalled = false;
    bool timeInfoCalled = false;
    bool messageCalled = false;
    long lastIndex = -1;
    long lastMessageSelector = -1;
    double timeInfoSampleRate = 0.0;

    bool readInputs = false;
    float inputLeft = 0.0f;
    float inputRight = 0.0f;

    bool writeOutputs = true;
    bool writeRawInt32 = false;
    float outputLeft = 0.25f;
    float outputRight = -0.5f;
    std::int32_t rawLeft = 0x12345678;
    std::int32_t rawRight = -0x12345678;
    SampleFormat format = SampleFormat::Float32;
};

TestState* gState = nullptr;
ASIOBufferInfo* gInfos = nullptr;
long gNumInfos = 0;

void* findBuffer (bool input, long channel, long index)
{
    for (long i = 0; i < gNumInfos; ++i)
    {
        auto& info = gInfos[i];

        if ((info.isInput == ASIOTrue) == input && info.channelNum == channel)
            return info.buffers[index];
    }

    return nullptr;
}

void testBufferSwitch (long index, ASIOBool)
{
    if (gState == nullptr)
        return;

    gState->bufferSwitchCalled = true;
    gState->lastIndex = index;

    if (gState->readInputs)
    {
        float left = 0.0f;
        float right = 0.0f;
        asioToFloat (findBuffer (true, 0, index), &left, 1, gState->format);
        asioToFloat (findBuffer (true, 1, index), &right, 1, gState->format);
        gState->inputLeft = left;
        gState->inputRight = right;
    }

    if (gState->writeRawInt32)
    {
        std::memcpy (findBuffer (false, 0, index), &gState->rawLeft, sizeof (std::int32_t));
        std::memcpy (findBuffer (false, 1, index), &gState->rawRight, sizeof (std::int32_t));
    }
    else if (gState->writeOutputs)
    {
        floatToAsio (&gState->outputLeft, findBuffer (false, 0, index), 1, gState->format);
        floatToAsio (&gState->outputRight, findBuffer (false, 1, index), 1, gState->format);
    }
}

ASIOTime* testTimeInfo (ASIOTime* params, long index, ASIOBool directProcess)
{
    if (gState != nullptr)
    {
        gState->timeInfoCalled = true;
        gState->timeInfoSampleRate = params->timeInfo.sampleRate;
    }

    testBufferSwitch (index, directProcess);
    return params;
}

long testAsioMessage (long selector, long value, void*, double*)
{
    if (gState != nullptr)
    {
        gState->messageCalled = true;
        gState->lastMessageSelector = selector;
    }

    return value;
}

class BusyBackend final : public AsioBackend
{
public:
    std::vector<std::string> listDrivers() override { return { "Busy ASIO" }; }

    bool open (const std::string&, std::string& error) override
    {
        error = "Busy ASIO is in use by another application.";
        return false;
    }

    IASIO* driver() const noexcept override { return nullptr; }
    void close() noexcept override {}
};

class TestChain final : public OutputChain
{
public:
    void prepare (double rate, int block) override
    {
        preparedRate = rate;
        preparedBlock = block;
    }

    void process (float* left, float* right, int numSamples) noexcept override
    {
        ++calls;

        for (int i = 0; i < numSamples; ++i)
        {
            left[i] *= leftGain;
            right[i] *= rightGain;
        }
    }

    int latencySamples() const noexcept override { return latency; }
    bool isActive() const noexcept override { return active; }

    double preparedRate = 0.0;
    int preparedBlock = 0;
    int calls = 0;
    int latency = 42;
    float leftGain = 2.0f;
    float rightGain = 0.5f;
    bool active = true;
};

struct Fixture
{
    Fixture()
    {
        auto backend = std::make_unique<FakeBackend>();
        fake = backend->fake();
        shim = std::make_unique<ShimDriver> (std::move (backend), "Fake ASIO");
        gState = &state;
        gInfos = infos;
        gNumInfos = 4;

        infos[0] = {};
        infos[0].isInput = ASIOTrue;
        infos[0].channelNum = 0;
        infos[1] = {};
        infos[1].isInput = ASIOTrue;
        infos[1].channelNum = 1;
        infos[2] = {};
        infos[2].isInput = ASIOFalse;
        infos[2].channelNum = 0;
        infos[3] = {};
        infos[3].isInput = ASIOFalse;
        infos[3].channelNum = 1;

        callbacks.bufferSwitch = &testBufferSwitch;
        callbacks.sampleRateDidChange = nullptr;
        callbacks.asioMessage = &testAsioMessage;
        callbacks.bufferSwitchTimeInfo = &testTimeInfo;
    }

    ~Fixture()
    {
        gState = nullptr;
        gInfos = nullptr;
        gNumInfos = 0;
    }

    ASIOError create (long bufferSize = 128)
    {
        return shim->createBuffers (infos, 4, bufferSize, &callbacks);
    }

    TestState state;
    FakeAsioDriver* fake = nullptr;
    std::unique_ptr<ShimDriver> shim;
    ASIOBufferInfo infos[4] {};
    ASIOCallbacks callbacks {};
};

} // namespace

TEST_CASE (shim_passes_audio_and_processes_outputs)
{
    Fixture fixture;
    auto chain = std::make_unique<TestChain>();
    auto* chainPtr = chain.get();
    fixture.shim->setChain (std::move (chain));

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);
    CHECK_EQ (fixture.fake->bufferSize(), 128);

    CHECK (fixture.infos[2].buffers[0] == fixture.fake->outputBuffer (0, 0));
    CHECK (fixture.infos[3].buffers[1] == fixture.fake->outputBuffer (1, 1));

    fixture.fake->fillInput (0, 0, 0.1f);
    fixture.fake->fillInput (1, 0, -0.2f);
    fixture.state.readInputs = true;
    fixture.state.writeOutputs = true;
    fixture.state.outputLeft = 0.25f;
    fixture.state.outputRight = -0.5f;

    fixture.fake->fireBufferSwitch (0);

    CHECK (fixture.state.bufferSwitchCalled);
    CHECK_EQ (fixture.state.lastIndex, 0L);
    CHECK_NEAR (fixture.state.inputLeft, 0.1f, 1e-6);
    CHECK_NEAR (fixture.state.inputRight, -0.2f, 1e-6);
    CHECK_NEAR (chainPtr->preparedRate, 48000.0, 1e-9);
    CHECK_EQ (chainPtr->preparedBlock, 128);
    CHECK_EQ (chainPtr->calls, 1);

    float left = 0.0f;
    float right = 0.0f;
    asioToFloat (fixture.fake->outputBuffer (0, 0), &left, 1, SampleFormat::Float32);
    asioToFloat (fixture.fake->outputBuffer (1, 0), &right, 1, SampleFormat::Float32);

    CHECK_NEAR (left, 0.5f, 1e-6);
    CHECK_NEAR (right, -0.25f, 1e-6);

    float inputLeft = 0.0f;
    float inputRight = 0.0f;
    asioToFloat (fixture.fake->inputBuffer (0, 0), &inputLeft, 1, SampleFormat::Float32);
    asioToFloat (fixture.fake->inputBuffer (1, 0), &inputRight, 1, SampleFormat::Float32);
    CHECK_NEAR (inputLeft, 0.1f, 1e-6);
    CHECK_NEAR (inputRight, -0.2f, 1e-6);
}

TEST_CASE (shim_forwards_state_and_latency)
{
    Fixture fixture;

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);

    long inputs = 0;
    long outputs = 0;
    CHECK_EQ (fixture.shim->getChannels (&inputs, &outputs), ASE_OK);
    CHECK_EQ (inputs, 2L);
    CHECK_EQ (outputs, 2L);

    ASIOSampleRate rate = 0.0;
    CHECK_EQ (fixture.shim->getSampleRate (&rate), ASE_OK);
    CHECK_NEAR (rate, 48000.0, 1e-9);

    long minSize = 0;
    long maxSize = 0;
    long preferred = 0;
    long granularity = 0;
    CHECK_EQ (fixture.shim->getBufferSize (&minSize, &maxSize, &preferred, &granularity), ASE_OK);
    CHECK_EQ (preferred, 128L);

    auto chain = std::make_unique<TestChain>();
    chain->latency = 42;
    fixture.shim->setChain (std::move (chain));

    long inputLatency = 0;
    long outputLatency = 0;
    CHECK_EQ (fixture.shim->getLatencies (&inputLatency, &outputLatency), ASE_OK);
    CHECK_EQ (inputLatency, 64L);
    CHECK_EQ (outputLatency, 170L);

    CHECK_EQ (fixture.shim->controlPanel(), ASE_OK);
    CHECK_EQ (fixture.fake->controlPanelCount(), 0);
    CHECK_EQ (fixture.shim->openRealDriverPanel(), ASE_OK);
    CHECK_EQ (fixture.fake->controlPanelCount(), 1);

    CHECK_EQ (fixture.shim->future (1234, nullptr), ASE_SUCCESS);
    CHECK_EQ (fixture.fake->lastFutureSelector(), 1234L);
}

TEST_CASE (shim_forwards_time_info_and_messages)
{
    Fixture fixture;

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);

    fixture.fake->fireTimeInfo (1);
    CHECK (fixture.state.timeInfoCalled);
    CHECK_EQ (fixture.state.lastIndex, 1L);
    CHECK_NEAR (fixture.state.timeInfoSampleRate, 48000.0, 1e-9);

    fixture.fake->fireMessage (kAsioResetRequest, 7, nullptr, nullptr);
    CHECK (fixture.state.messageCalled);
    CHECK_EQ (fixture.state.lastMessageSelector, static_cast<long> (kAsioResetRequest));
}

TEST_CASE (shim_converts_integer_output_buffers)
{
    Fixture fixture;
    fixture.fake->setSampleType (ASIOSTInt32LSB);
    fixture.state.format = SampleFormat::Int32;

    auto chain = std::make_unique<TestChain>();
    chain->leftGain = 0.5f;
    chain->rightGain = 0.5f;
    fixture.shim->setChain (std::move (chain));

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);

    fixture.state.writeOutputs = true;
    fixture.state.outputLeft = 0.5f;
    fixture.state.outputRight = -0.5f;
    fixture.fake->fireBufferSwitch (0);

    float left = 0.0f;
    float right = 0.0f;
    asioToFloat (fixture.fake->outputBuffer (0, 0), &left, 1, SampleFormat::Int32);
    asioToFloat (fixture.fake->outputBuffer (1, 0), &right, 1, SampleFormat::Int32);

    CHECK_NEAR (left, 0.25f, 1e-4);
    CHECK_NEAR (right, -0.25f, 1e-4);
}

TEST_CASE (eq_edit_after_buffers_takes_effect_without_reconnect)
{
    Fixture fixture;
    auto chain = std::make_unique<MonitorChain> (std::vector<PluginSlotSettings> {},
                                                EqSettings {});
    auto* monitor = chain.get();
    fixture.shim->setChain (std::move (chain));

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);

    fixture.state.writeOutputs = true;
    fixture.state.outputLeft = 0.25f;
    fixture.state.outputRight = -0.25f;

    // Neutral EQ: the driver's dry gate must leave the buffer untouched.
    fixture.fake->fireBufferSwitch (0);

    float left = 0.0f;
    float right = 0.0f;
    asioToFloat (fixture.fake->outputBuffer (0, 0), &left, 1, SampleFormat::Float32);
    asioToFloat (fixture.fake->outputBuffer (1, 0), &right, 1, SampleFormat::Float32);
    CHECK_NEAR (left, 0.25f, 1e-6);
    CHECK_NEAR (right, -0.25f, 1e-6);

    // Editing the native EQ while the stream runs must apply immediately; no
    // createBuffers/disposeBuffers cycle is involved.
    EqSettings preampOnly;
    preampOnly.preampDb = -6.0;
    monitor->eq().setSettings (preampOnly);
    CHECK (fixture.shim->status().chainActive);

    fixture.fake->fireBufferSwitch (0);
    asioToFloat (fixture.fake->outputBuffer (0, 0), &left, 1, SampleFormat::Float32);
    asioToFloat (fixture.fake->outputBuffer (1, 0), &right, 1, SampleFormat::Float32);

    const auto expected = 0.25f * std::pow (10.0f, -6.0f / 20.0f);
    CHECK_NEAR (left, expected, 1e-6);
    CHECK_NEAR (right, -expected, 1e-6);
}

TEST_CASE (driver_reports_pinned_chain_latency)
{
    Fixture fixture;

    auto monitors = std::make_unique<TestChain>();
    monitors->latency = 100;
    auto headphones = std::make_unique<TestChain>();
    headphones->latency = 300;

    std::vector<std::unique_ptr<OutputChain>> chains;
    chains.push_back (std::move (monitors));
    chains.push_back (std::move (headphones));

    fixture.shim->setChain (std::make_unique<ChainBank> (std::move (chains)));

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);

    long inputLatency = 0;
    long outputLatency = 0;
    CHECK_EQ (fixture.shim->getLatencies (&inputLatency, &outputLatency), ASE_OK);
    CHECK_EQ (inputLatency, 64L);
    CHECK_EQ (outputLatency, 428L);

    CHECK (! fixture.shim->status().chainBypassed);
    fixture.shim->setChainBypassed (true);
    CHECK (fixture.shim->status().chainBypassed);

    CHECK_EQ (fixture.shim->getLatencies (&inputLatency, &outputLatency), ASE_OK);
    CHECK_EQ (outputLatency, 428L);
}

TEST_CASE (inactive_chain_leaves_output_untouched)
{
    Fixture fixture;
    auto chain = std::make_unique<TestChain>();
    chain->active = false;
    fixture.shim->setChain (std::move (chain));

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);

    fixture.state.outputLeft = 0.3f;
    fixture.state.outputRight = -0.4f;
    fixture.fake->fireBufferSwitch (0);

    float left = 0.0f;
    float right = 0.0f;
    asioToFloat (fixture.fake->outputBuffer (0, 0), &left, 1, SampleFormat::Float32);
    asioToFloat (fixture.fake->outputBuffer (1, 0), &right, 1, SampleFormat::Float32);

    CHECK_NEAR (left, 0.3f, 1e-6);
    CHECK_NEAR (right, -0.4f, 1e-6);
}

TEST_CASE (missing_real_driver_opens_in_degraded_mode)
{
    auto backend = std::make_unique<FakeBackend>();
    ShimDriver shim (std::move (backend), "Missing ASIO");

    CHECK (shim.init (nullptr) == ASIOTrue);
    CHECK (! shim.lastError().empty());

    char message[128] = {};
    shim.getErrorMessage (message);
    CHECK (std::string (message).find ("Missing ASIO") != std::string::npos);

    long inputs = 1;
    long outputs = 1;
    CHECK_EQ (shim.getChannels (&inputs, &outputs), ASE_OK);
    CHECK_EQ (inputs, 0L);
    CHECK_EQ (outputs, 0L);

    CHECK_EQ (shim.createBuffers (nullptr, 0, 128, nullptr), ASE_NotPresent);
}

TEST_CASE (chain_edits_apply_immediately_only_when_idle)
{
    Fixture fixture;
    CHECK (fixture.shim->init (nullptr) == ASIOTrue);

    fixture.shim->settings() = Settings{};
    fixture.shim->settings().chains[0].slots.push_back ({ "Z:/missing-plugin.vst3", "", false, 1.0f });

    // No buffers open: the edit is applied to the live chain at once.
    CHECK (fixture.shim->reloadChainIfIdle());
    CHECK (fixture.shim->getVstChain (0) != nullptr);
    CHECK_EQ (fixture.shim->getVstChain (0)->getNumSlots(), 1);

    // With buffers created the chain must not change under the host.
    CHECK (fixture.create() == ASE_OK);
    fixture.shim->settings().chains[0].slots.push_back ({ "Z:/another-missing-plugin.vst3", "", false, 1.0f });
    CHECK (! fixture.shim->reloadChainIfIdle());
    CHECK_EQ (fixture.shim->getVstChain (0)->getNumSlots(), 1);
}

TEST_CASE (sample_rate_change_gates_chain_dry_until_recreate)
{
    Fixture fixture;
    auto chain = std::make_unique<TestChain>();
    auto* chainPtr = chain.get();
    fixture.shim->setChain (std::move (chain));

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);

    fixture.fake->fireBufferSwitch (0);
    CHECK_EQ (chainPtr->calls, 1);

    fixture.fake->fireSampleRateChange (96000.0);
    fixture.state.outputLeft = 0.3f;
    fixture.state.outputRight = -0.3f;
    fixture.fake->fireBufferSwitch (0);

    CHECK_EQ (chainPtr->calls, 1);

    float left = 0.0f;
    asioToFloat (fixture.fake->outputBuffer (0, 0), &left, 1, SampleFormat::Float32);
    CHECK_NEAR (left, 0.3f, 1e-6);

    CHECK_EQ (fixture.shim->disposeBuffers(), ASE_OK);
    CHECK_EQ (fixture.create(), ASE_OK);
    fixture.fake->fireBufferSwitch (0);
    CHECK_EQ (chainPtr->calls, 2);
}

TEST_CASE (int32_dry_path_does_not_touch_buffers)
{
    Fixture fixture;
    fixture.fake->setSampleType (ASIOSTInt32LSB);
    fixture.state.format = SampleFormat::Int32;
    fixture.state.writeRawInt32 = true;

    auto chain = std::make_unique<TestChain>();
    chain->active = false;
    fixture.shim->setChain (std::move (chain));

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);
    fixture.fake->fireBufferSwitch (0);

    std::int32_t left = 0;
    std::int32_t right = 0;
    std::memcpy (&left, fixture.fake->outputBuffer (0, 0), sizeof (left));
    std::memcpy (&right, fixture.fake->outputBuffer (1, 0), sizeof (right));

    CHECK_EQ (left, fixture.state.rawLeft);
    CHECK_EQ (right, fixture.state.rawRight);
}

TEST_CASE (dispose_buffers_releases_the_real_driver)
{
    Fixture fixture;

    CHECK (fixture.shim->init (nullptr) == ASIOTrue);
    CHECK_EQ (fixture.create(), ASE_OK);
    CHECK_EQ (fixture.shim->disposeBuffers(), ASE_OK);
    CHECK_EQ (fixture.shim->disposeBuffers(), ASE_OK);
    CHECK (fixture.fake->outputBuffer (0, 0) == nullptr);
}

TEST_CASE (settings_round_trip_and_corrupt_recovery)
{
    const auto file = juce::File::createTempFile (".json");
    Settings settings;
    settings.realDriverName = "MOTU M2";

    std::string error;
    CHECK (settings.saveToFile (file, error));
    CHECK (error.empty());

    const auto loaded = Settings::loadFromFile (file, error);
    CHECK (error.empty());
    CHECK_EQ (loaded.realDriverName, std::string ("MOTU M2"));

    CHECK (file.replaceWithText ("not json"));
    error.clear();
    const auto corrupt = Settings::loadFromFile (file, error);
    CHECK (corrupt.realDriverName.empty());
    CHECK (! error.empty());

    file.deleteFile();
}

TEST_CASE (settings_round_trips_chains_and_slots)
{
    const auto file = juce::File::createTempFile (".json");
    Settings settings;
    settings.realDriverName = "MOTU M Series";
    settings.activeChain = 1;
    settings.fadeMs = 35;
    settings.outputTrimDb = -2.5;
    settings.chains[0].name = "Monitors";
    settings.chains[0].slots.push_back ({ "C:/monitors.vst3", "AAAA", false, 0.8f });
    settings.chains[0].slots[0].name = "Corrective EQ";
    settings.chains[1].name = "HD 600";
    settings.chains[1].slots.push_back ({ "C:/headphones.vst3", "BBBB", true, 1.0f });
    settings.chains.push_back ({ "HD 800", {} });

    std::string error;
    CHECK (settings.saveToFile (file, error));
    CHECK (error.empty());

    const auto loaded = Settings::loadFromFile (file, error);
    CHECK (error.empty());
    CHECK_EQ (loaded.realDriverName, std::string ("MOTU M Series"));
    CHECK_EQ (loaded.activeChain, 1);
    CHECK_EQ (loaded.fadeMs, 35);
    CHECK_NEAR (loaded.outputTrimDb, -2.5, 1e-9);
    CHECK_EQ (loaded.chains.size(), static_cast<std::size_t> (3));
    CHECK_EQ (loaded.chains[1].name, std::string ("HD 600"));
    CHECK_EQ (loaded.chains[2].name, std::string ("HD 800"));
    CHECK_EQ (loaded.chains[0].slots.size(), static_cast<std::size_t> (1));
    CHECK_EQ (loaded.chains[1].slots.size(), static_cast<std::size_t> (1));
    CHECK_EQ (loaded.chains[0].slots[0].path, std::string ("C:/monitors.vst3"));
    CHECK_EQ (loaded.chains[0].slots[0].stateBase64, std::string ("AAAA"));
    CHECK_NEAR (loaded.chains[0].slots[0].wetDry, 0.8f, 1e-6);
    CHECK_EQ (loaded.chains[0].slots[0].name, std::string ("Corrective EQ"));
    CHECK (loaded.chains[1].slots[0].bypassed);

    file.deleteFile();
}

TEST_CASE (sample_conversion_round_trips)
{
    for (const auto format : { SampleFormat::Int16, SampleFormat::Int24, SampleFormat::Int32,
                               SampleFormat::Float32, SampleFormat::Float64 })
    {
        const float input[3] = { -1.0f, 0.0f, 1.0f };
        float output[3] = {};
        const auto bytes = sampleFormatBytes (format);
        std::vector<std::uint8_t> storage (static_cast<std::size_t> (bytes) * 3);

        floatToAsio (input, storage.data(), 3, format);
        asioToFloat (storage.data(), output, 3, format);

        CHECK_NEAR (output[0], -1.0f, 1e-4);
        CHECK_NEAR (output[1], 0.0f, 1e-6);
        CHECK_NEAR (output[2], 1.0f, 1e-4);
    }
}

TEST_CASE (real_driver_in_use_opens_degraded_with_clear_error)
{
    auto backend = std::make_unique<BusyBackend>();
    ShimDriver shim (std::move (backend), "Busy ASIO");

    CHECK (shim.init (nullptr) == ASIOTrue);
    CHECK (shim.lastError().find ("in use") != std::string::npos);

    char message[256] = {};
    shim.getErrorMessage (message);
    CHECK (std::string (message).find ("in use") != std::string::npos);

    long inputs = 1;
    long outputs = 1;
    CHECK_EQ (shim.getChannels (&inputs, &outputs), ASE_OK);
    CHECK_EQ (inputs, 0L);
    CHECK_EQ (outputs, 0L);
    CHECK_EQ (shim.createBuffers (nullptr, 0, 128, nullptr), ASE_NotPresent);
}

TEST_CASE (buffer_and_sample_rate_matrix_processes_audio)
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        for (const auto size : { 64L, 128L, 256L, 512L })
        {
            Fixture fixture;
            auto chain = std::make_unique<TestChain>();
            auto* chainPtr = chain.get();
            fixture.shim->setChain (std::move (chain));

            CHECK (fixture.shim->init (nullptr) == ASIOTrue);
            CHECK_EQ (fixture.shim->setSampleRate (rate), ASE_OK);
            CHECK_EQ (fixture.create (size), ASE_OK);

            CHECK_NEAR (chainPtr->preparedRate, rate, 1e-9);
            CHECK_EQ (chainPtr->preparedBlock, static_cast<int> (size));
            CHECK_EQ (fixture.fake->bufferSize(), size);

            fixture.state.outputLeft = 0.2f;
            fixture.state.outputRight = -0.4f;
            fixture.fake->fireBufferSwitch (0);

            float left = 0.0f;
            float right = 0.0f;
            asioToFloat (fixture.fake->outputBuffer (0, 0), &left, 1, SampleFormat::Float32);
            asioToFloat (fixture.fake->outputBuffer (1, 0), &right, 1, SampleFormat::Float32);

            CHECK_NEAR (left, 0.4f, 1e-6);
            CHECK_NEAR (right, -0.2f, 1e-6);
        }
    }
}
