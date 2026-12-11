#include "TestFramework.h"

#include "chain/MonitorChain.h"
#include "config/Settings.h"
#include "dsp/Convolution.h"
#include "dsp/Eq.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace sinefold;

namespace
{

juce::File writeImpulseWav (const juce::AudioBuffer<float>& samples, double sampleRate)
{
    auto file = juce::File::createTempFile (".wav");
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate (sampleRate)
                  .withNumChannels (samples.getNumChannels())
                  .withBitsPerSample (32);

    auto writer = format.createWriterFor (stream, options);

    if (writer == nullptr)
        return {};

    writer->writeFromFloatArrays (samples.getArrayOfReadPointers(),
                                  samples.getNumChannels(),
                                  samples.getNumSamples());
    writer->flush();
    return file;
}

ImpulseResponseFile delta () 
{
    ImpulseResponseFile ir;
    ir.samples.setSize (1, 128);
    ir.samples.clear();
    ir.samples.setSample (0, 0, 1.0f);
    ir.sampleRate = 48000.0;
    ir.channelCount = 1;
    ir.name = "delta";
    return ir;
}

void processConstant (ConvolutionProcessor& processor, float input, float expected,
                      int blocks, int blockSize)
{
    std::vector<float> left (static_cast<std::size_t> (blockSize));
    std::vector<float> right (static_cast<std::size_t> (blockSize));

    for (int block = 0; block < blocks; ++block)
    {
        std::fill (left.begin(), left.end(), input);
        std::fill (right.begin(), right.end(), input);
        processor.process (left.data(), right.data(), blockSize);
    }

    CHECK_NEAR (left.back(), expected, 1.0e-4);
}

} // namespace

TEST_CASE (convolution_delta_response_is_flat_and_zero_db)
{
    const auto ir = delta();
    const auto response = analyseImpulseResponse (ir.samples, ir.sampleRate);

    CHECK (response.valid);
    CHECK_EQ (response.sampleCount, 128);
    CHECK_NEAR (response.peakDb, 0.0, 0.02);

    for (int i = 0; i < kConvolutionResponsePoints; i += 17)
        CHECK_NEAR (response.db[static_cast<std::size_t> (i)], 0.0, 0.05);
}

TEST_CASE (convolution_peak_tracks_a_scaled_delta)
{
    auto ir = delta();
    ir.samples.setSample (0, 0, 2.0f);

    const auto response = analyseImpulseResponse (ir.samples, ir.sampleRate);
    CHECK (response.valid);
    CHECK_NEAR (response.peakDb, 6.0206, 0.02);
}

TEST_CASE (convolution_normalise_puts_the_peak_at_zero_db)
{
    auto ir = delta();
    ir.samples.setSample (0, 0, 2.0f);

    const auto response = analyseImpulseResponse (ir.samples, ir.sampleRate);
    const auto gainDb = convolutionNormaliseGainDb (response);

    CHECK_NEAR (gainDb, -6.1, 0.001);

    juce::AudioBuffer<float> scaled;
    std::string error;
    CHECK (prepareImpulseResponse (ir, 48000.0, gainDb, scaled, error));
    CHECK (error.empty());

    const auto normalised = analyseImpulseResponse (scaled, 48000.0);
    CHECK (normalised.valid);
    CHECK_NEAR (normalised.peakDb, 0.0, 0.1);
}

TEST_CASE (convolution_file_round_trips_through_wav)
{
    auto source = delta();
    source.samples.setSample (0, 0, 0.5f);

    const auto file = writeImpulseWav (source.samples, 48000.0);

    CHECK (file.existsAsFile());

    ImpulseResponseFile loaded;
    std::string error;
    CHECK (loadImpulseResponseFile (file, loaded, error));
    CHECK (error.empty());
    CHECK_EQ (loaded.channelCount, 1);
    CHECK_EQ (loaded.samples.getNumSamples(), 128);
    CHECK_NEAR (loaded.sampleRate, 48000.0, 1.0e-9);
    CHECK_NEAR (loaded.samples.getSample (0, 0), 0.5f, 1.0e-6);

    file.deleteFile();
}

TEST_CASE (convolution_resamples_an_impulse_response)
{
    auto ir = delta();
    ir.sampleRate = 44100.0;

    juce::AudioBuffer<float> resampled;
    std::string error;
    CHECK (prepareImpulseResponse (ir, 48000.0, 0.0, resampled, error));
    CHECK (error.empty());
    CHECK (resampled.getNumSamples() > ir.samples.getNumSamples());

    const auto response = analyseImpulseResponse (resampled, 48000.0);
    CHECK (response.valid);
    CHECK (std::abs (response.peakDb) < 1.0);
}

TEST_CASE (convolution_processor_is_bit_exact_when_inactive)
{
    ConvolutionProcessor processor;
    processor.prepare (48000.0, 128);

    std::vector<float> left { 0.2f, -0.7f, 1.5f, -0.0001f };
    std::vector<float> right { -0.2f, 0.7f, -1.5f, 0.0001f };
    const auto leftCopy = left;
    const auto rightCopy = right;

    CHECK (! processor.isActive());
    processor.process (left.data(), right.data(), static_cast<int> (left.size()));

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        CHECK_EQ (left[i], leftCopy[i]);
        CHECK_EQ (right[i], rightCopy[i]);
    }
}

TEST_CASE (convolution_processor_passes_a_delta_ir)
{
    auto ir = delta();
    const auto file = writeImpulseWav (ir.samples, 48000.0);
    CHECK (file.existsAsFile());

    ConvolutionSettings settings;
    settings.path = file.getFullPathName().toStdString();

    ConvolutionProcessor processor (settings);
    processor.prepare (48000.0, 512);

    CHECK (processor.isActive());
    CHECK_EQ (processor.latencySamples(), 0);
    CHECK_EQ (processor.impulseResponseSize(), 128);
    CHECK (processor.lastError().empty());

    processConstant (processor, 0.25f, 0.25f, 200, 512);

    file.deleteFile();
}

TEST_CASE (convolution_processor_applies_the_normalised_gain)
{
    auto ir = delta();
    ir.samples.setSample (0, 0, 2.0f);
    const auto response = analyseImpulseResponse (ir.samples, ir.sampleRate);
    const auto gainDb = convolutionNormaliseGainDb (response);

    const auto file = writeImpulseWav (ir.samples, 48000.0);

    ConvolutionSettings settings;
    settings.path = file.getFullPathName().toStdString();
    settings.gainDb = gainDb;

    ConvolutionProcessor processor (settings);
    processor.prepare (48000.0, 512);

    CHECK (processor.isActive());

    const auto expected = 0.5f * static_cast<float> (std::pow (10.0, gainDb / 20.0));
    processConstant (processor, 0.25f, expected, 200, 512);

    file.deleteFile();
}

TEST_CASE (convolution_processor_applies_a_live_gain_change)
{
    auto ir = delta();
    ir.samples.setSample (0, 0, 0.5f);

    const auto file = writeImpulseWav (ir.samples, 48000.0);

    ConvolutionSettings settings;
    settings.path = file.getFullPathName().toStdString();

    ConvolutionProcessor processor (settings);
    processor.prepare (48000.0, 512);
    processConstant (processor, 0.25f, 0.125f, 200, 512);

    settings.gainDb = -6.0;
    processor.setSettings (settings);
    CHECK (processor.isActive());

    const auto expected = 0.125f * static_cast<float> (std::pow (10.0, -6.0 / 20.0));
    processConstant (processor, 0.25f, expected, 200, 512);

    file.deleteFile();
}

TEST_CASE (convolution_processor_reports_a_missing_file)
{
    const auto missing = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("sinefold-missing-impulse-response.wav");

    ConvolutionSettings settings;
    settings.path = missing.getFullPathName().toStdString();

    ConvolutionProcessor processor (settings);
    CHECK (! processor.isActive());
    CHECK (! processor.lastError().empty());

    processor.prepare (48000.0, 128);
    CHECK (! processor.isActive());
}

TEST_CASE (monitor_chain_runs_a_convolution_after_the_eq_with_zero_latency)
{
    auto ir = delta();
    const auto file = writeImpulseWav (ir.samples, 48000.0);

    ConvolutionSettings convolution;
    convolution.path = file.getFullPathName().toStdString();

    EqSettings eq;
    eq.bands[0] = { EqFilterType::peak, 1000.0, 6.0, 1.0 };

    MonitorChain chain ({}, eq, convolution);
    chain.prepare (48000.0, 512);

    CHECK (chain.isActive());
    CHECK_EQ (chain.latencySamples(), 0);
    CHECK (chain.lastError().empty());

    std::vector<float> left (512, 0.25f);
    std::vector<float> right (512, 0.25f);

    for (int block = 0; block < 200; ++block)
    {
        std::fill (left.begin(), left.end(), 0.25f);
        std::fill (right.begin(), right.end(), 0.25f);
        chain.process (left.data(), right.data(), 512);
    }

    CHECK (std::isfinite (left.back()));
    CHECK (std::abs (left.back()) > 0.01f);

    file.deleteFile();
}

TEST_CASE (convolution_settings_round_trip_json)
{
    const auto file = juce::File::createTempFile (".json");

    Settings settings;
    settings.chains[0].convolution.path = "C:/Impulse Responses/harman.wav";
    settings.chains[0].convolution.gainDb = -3.4;

    std::string error;
    CHECK (settings.saveToFile (file, error));
    CHECK (error.empty());

    const auto loaded = Settings::loadFromFile (file, error);
    CHECK (error.empty());
    CHECK_EQ (loaded.chains[0].convolution.path,
              std::string ("C:/Impulse Responses/harman.wav"));
    CHECK_NEAR (loaded.chains[0].convolution.gainDb, -3.4, 1.0e-9);

    file.deleteFile();
}

TEST_CASE (convolution_round_trips_in_a_chain_file)
{
    const auto file = juce::File::createTempFile (".json");

    ChainSettings chain;
    chain.name = "HD 600 convolution";
    chain.convolution.path = "C:/Impulse Responses/hd600.wav";
    chain.convolution.gainDb = -5.5;

    std::string error;
    CHECK (saveChainToFile (chain, file, error));
    CHECK (error.empty());

    ChainSettings loaded;
    CHECK (loadChainFromFile (file, loaded, error));
    CHECK (error.empty());
    CHECK_EQ (loaded.convolution.path,
              std::string ("C:/Impulse Responses/hd600.wav"));
    CHECK_NEAR (loaded.convolution.gainDb, -5.5, 1.0e-9);

    file.deleteFile();
}
