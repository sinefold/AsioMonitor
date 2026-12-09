#pragma once

#include "asio/AsioBackend.h"

#include <atomic>
#include <cstddef>
#include <memory>
#include <vector>

namespace sinefold
{

class FakeAsioDriver final : public IASIO
{
public:
    FakeAsioDriver();
    ~FakeAsioDriver();

    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID riid, void** ppvObject) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    ASIOBool init (void* sysHandle) override;
    void getDriverName (char* name) override;
    long getDriverVersion() override;
    void getErrorMessage (char* string) override;
    ASIOError start() override;
    ASIOError stop() override;
    ASIOError getChannels (long* numInputChannels, long* numOutputChannels) override;
    ASIOError getLatencies (long* inputLatency, long* outputLatency) override;
    ASIOError getBufferSize (long* minSize, long* maxSize, long* preferredSize, long* granularity) override;
    ASIOError canSampleRate (ASIOSampleRate sampleRate) override;
    ASIOError getSampleRate (ASIOSampleRate* sampleRate) override;
    ASIOError setSampleRate (ASIOSampleRate sampleRate) override;
    ASIOError getClockSources (ASIOClockSource* clocks, long* numSources) override;
    ASIOError setClockSource (long reference) override;
    ASIOError getSamplePosition (ASIOSamples* sPos, ASIOTimeStamp* tStamp) override;
    ASIOError getChannelInfo (ASIOChannelInfo* info) override;
    ASIOError createBuffers (ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize,
                             ASIOCallbacks* callbacks) override;
    ASIOError disposeBuffers() override;
    ASIOError controlPanel() override;
    ASIOError future (long selector, void* opt) override;
    ASIOError outputReady() override;

    void setSampleType (ASIOSampleType type) { sampleType_ = type; }
    void setLatencies (long input, long output) { inputLatency_ = input; outputLatency_ = output; }
    void setBufferSize (long size) { preferredBufferSize_ = size; }

    void fillInput (long channel, long half, float value);
    void fillOutput (long channel, long half, float value);
    void* outputBuffer (long channel, long half) const;
    void* inputBuffer (long channel, long half) const;

    void fireBufferSwitch (long index);
    void fireTimeInfo (long index);
    void fireMessage (long selector, long value, void* message, double* opt);
    void fireSampleRateChange (ASIOSampleRate rate);

    bool started() const { return started_; }
    int controlPanelCount() const { return controlPanelCount_; }
    long lastFutureSelector() const { return lastFutureSelector_; }
    long bufferSize() const { return bufferSize_; }

private:
    void freeBuffers();

    std::atomic<ULONG> refCount_ { 1 };
    ASIOCallbacks callbacks_ {};
    std::vector<ASIOBufferInfo> channels_;
    std::vector<std::vector<std::byte>> storage_;
    ASIOSampleType sampleType_ = ASIOSTFloat32LSB;
    ASIOSampleRate sampleRate_ = 48000.0;
    long preferredBufferSize_ = 128;
    long bufferSize_ = 0;
    long inputLatency_ = 64;
    long outputLatency_ = 128;
    bool initialized_ = false;
    bool started_ = false;
    int controlPanelCount_ = 0;
    long lastFutureSelector_ = 0;
    double samplePosition_ = 0.0;
};

class FakeBackend final : public AsioBackend
{
public:
    FakeBackend();
    ~FakeBackend() override;

    std::vector<std::string> listDrivers() override;
    bool open (const std::string& driverName, std::string& error) override;
    IASIO* driver() const noexcept override { return driver_.get(); }
    void close() noexcept override;

    FakeAsioDriver* fake() const noexcept { return driver_.get(); }

private:
    std::unique_ptr<FakeAsioDriver> driver_;
};

} // namespace sinefold
