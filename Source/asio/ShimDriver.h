#pragma once

#include "AsioBackend.h"
#include "chain/OutputChain.h"
#include "asio/SampleConvert.h"
#include "config/Settings.h"

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace sinefold
{

class ControlPanel;
class VstChain;
class EqProcessor;
class ConvolutionProcessor;
class TrayIcon;

struct DriverStatus
{
    bool initialized = false;
    bool realDriverOpen = false;
    bool chainActive = false;
    bool chainBypassed = false;
    std::string realDriverName;
    std::string error;
    long inputChannels = 0;
    long outputChannels = 0;
    long bufferSize = 0;
    double sampleRate = 0.0;
    long inputLatency = 0;
    long outputLatency = 0;
};

// The virtual ASIO driver. It loads a real driver, exposes that driver's
// buffers to the host unchanged, and runs the monitoring chain on the output
// buffers after the host has filled them.
class ShimDriver final : public IASIO
{
public:
    ShimDriver();
    explicit ShimDriver (std::unique_ptr<AsioBackend> backend);
    ShimDriver (std::unique_ptr<AsioBackend> backend, std::string realDriverName);
    ~ShimDriver();

    void setChain (std::unique_ptr<OutputChain> chain);
    const std::string& lastError() const noexcept { return error_; }

    DriverStatus status() const;
    std::vector<std::string> availableDrivers();
    bool updateRealDriverName (const std::string& name, std::string& error);
    bool saveSettings (std::string& error);
    // Rebuilds the chain bank from the current settings and loads the plugins.
    // Only allowed while the host has no buffers open; returns false when the
    // chain is live and the edit must wait for the next reconnect.
    bool reloadChainIfIdle();
    bool isChainIdle() const noexcept { return ! buffersCreated_; }
    unsigned chainGeneration() const noexcept
    {
        return chainGeneration_.load (std::memory_order_acquire);
    }
    void setActiveChain (int index);
    void setChainBypassed (bool bypassed);
    void setTrayEnabled (bool enabled);
    void refreshTray();
    void setFadeMs (int fadeMs);
    void setOutputTrimDb (double decibels);
    VstChain* getVstChain (int index) const;
    EqProcessor* getEqProcessor (int index) const;
    ConvolutionProcessor* getConvolutionProcessor (int index) const;
    // Pushes the chain's stored EQ settings into the live processor. Safe under
    // a running stream because the EQ is zero latency and parameter-only.
    void syncEqSettings (int index);
    // Pushes the chain's stored convolution settings into the live processor.
    // The impulse response is read on the message thread and handed to the
    // audio thread through preallocated slots, so a running stream is safe.
    void syncConvolutionSettings (int index);
    ASIOError openRealDriverPanel();
    Settings& settings() noexcept { return settings_; }
    const Settings& settings() const noexcept { return settings_; }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID riid, void** ppvObject) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IASIO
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

private:
    static void bufferSwitchThunk (long doubleBufferIndex, ASIOBool directProcess);
    static void sampleRateThunk (ASIOSampleRate sampleRate);
    static long asioMessageThunk (long selector, long value, void* message, double* opt);
    static ASIOTime* bufferSwitchTimeInfoThunk (ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess);

    void onBufferSwitch (long doubleBufferIndex, ASIOBool directProcess);
    ASIOTime* onBufferSwitchTimeInfo (ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess);
    void onSampleRateChanged (ASIOSampleRate sampleRate);
    long onAsioMessage (long selector, long value, void* message, double* opt);
    void processOutput (long doubleBufferIndex) noexcept;
    void* findOutputBuffer (long channel, long doubleBufferIndex) const noexcept;
    void cacheOutputFormats() noexcept;
    std::string detectedDriverName();
    void buildChainFromSettings();
    void showControlPanel();
    void startUi();
    void createUiObjects();
    void setError (const std::string& error);

    std::atomic<ULONG> refCount_ { 1 };
    std::unique_ptr<AsioBackend> backend_;
    std::unique_ptr<OutputChain> chain_;
    std::unique_ptr<ControlPanel> panel_;
    std::unique_ptr<TrayIcon> tray_;
    IASIO* real_ = nullptr;
    std::string realDriverName_;
    std::string error_;
    Settings settings_;
    bool settingsLoaded_ = false;
    bool enableUi_ = true;

    ASIOCallbacks hostCallbacks_ {};
    ASIOCallbacks realCallbacks_ {};
    std::vector<ASIOBufferInfo> channels_;
    std::vector<ASIOBufferInfo> realInfos_;
    std::vector<float> scratchLeft_;
    std::vector<float> scratchRight_;
    SampleFormat outputFormats_[2] { SampleFormat::Unsupported, SampleFormat::Unsupported };
    long inputChannels_ = 0;
    long outputChannels_ = 0;
    long bufferSize_ = 0;
    double sampleRate_ = 48000.0;
    std::atomic<float> outputGain_ { 1.0f };
    std::atomic<unsigned> chainGeneration_ { 0 };
    bool initialized_ = false;
    bool buffersCreated_ = false;
    bool chainPrepared_ = false;

    static std::atomic<ShimDriver*> activeInstance_;
};

} // namespace sinefold
