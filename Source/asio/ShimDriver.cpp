#include "asio/ShimDriver.h"

#include "asio/DriverIds.h"
#include "chain/ChainBank.h"
#include "chain/MonitorChain.h"
#include "chain/VstChain.h"
#include "config/Settings.h"
#include "asio/RealDriverHost.h"
#include "platform/DebugLog.h"
#include "ui/ControlPanel.h"
#include "ui/TrayIcon.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <exception>

namespace sinefold
{

std::atomic<ShimDriver*> ShimDriver::activeInstance_ { nullptr };

ShimDriver::ShimDriver()
    : chain_ (std::make_unique<NullChain>())
{
}

ShimDriver::ShimDriver (std::unique_ptr<AsioBackend> backend)
    : backend_ (std::move (backend))
    , chain_ (std::make_unique<NullChain>())
{
    enableUi_ = false;
}

ShimDriver::ShimDriver (std::unique_ptr<AsioBackend> backend, std::string realDriverName)
    : backend_ (std::move (backend))
    , realDriverName_ (std::move (realDriverName))
    , chain_ (std::make_unique<NullChain>())
{
    enableUi_ = false;
}

ShimDriver::~ShimDriver()
{
    debugLog ("ShimDriver::~ShimDriver panel=%p chain=%p", static_cast<void*> (panel_.get()),
              static_cast<void*> (chain_.get()));

    tray_.reset();
    panel_.reset();

    if (real_ != nullptr)
    {
        if (buffersCreated_)
            real_->disposeBuffers();

        real_->stop();
    }

    if (backend_ != nullptr)
        backend_->close();

    if (activeInstance_.load() == this)
        activeInstance_.store (nullptr);
}

void ShimDriver::setChain (std::unique_ptr<OutputChain> chain)
{
    chain_ = chain != nullptr ? std::move (chain) : std::make_unique<NullChain>();

    if (buffersCreated_)
    {
        chain_->prepare (sampleRate_, bufferSize_);
        chainPrepared_ = true;
    }
}

HRESULT STDMETHODCALLTYPE ShimDriver::QueryInterface (REFIID riid, void** ppvObject)
{
    if (ppvObject == nullptr)
        return E_POINTER;

    if (riid == IID_IUnknown || IsEqualGUID (kDriverClsid, riid))
    {
        *ppvObject = static_cast<IASIO*> (this);
        AddRef();
        return S_OK;
    }

    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE ShimDriver::AddRef()
{
    return refCount_.fetch_add (1) + 1;
}

ULONG STDMETHODCALLTYPE ShimDriver::Release()
{
    const auto previous = refCount_.fetch_sub (1);
    debugLog ("ShimDriver::Release previous=%lu", static_cast<unsigned long> (previous));

    if (previous == 1)
    {
        delete this;
        return 0;
    }

    return previous - 1;
}

ASIOBool ShimDriver::init (void* sysHandle)
{
    debugLog ("ShimDriver::init enter initialized=%d", initialized_ ? 1 : 0);

    if (initialized_)
        return ASIOTrue;

    if (backend_ == nullptr)
        backend_ = makeRealAsioBackend();

    if (realDriverName_.empty())
    {
        std::string settingsError;
        settings_ = Settings::load (settingsError);
        settingsLoaded_ = true;
        realDriverName_ = settings_.realDriverName;
    }

    if (realDriverName_.empty())
    {
        if (const auto* environment = std::getenv ("SINEFOLD_REAL_DRIVER");
            environment != nullptr && *environment != 0)
            realDriverName_ = environment;
    }

    if (settingsLoaded_)
        buildChainFromSettings();

    if (realDriverName_.empty())
        realDriverName_ = detectedDriverName();

    if (realDriverName_.empty())
    {
        std::string message = "No real ASIO driver selected. Set realDriverName in settings.json. Available:";
        for (const auto& name : backend_->listDrivers())
            if (name != "SineFold Monitor")
                message += " [" + name + "]";

        setError (message);
        initialized_ = true;
        startUi();
        return ASIOTrue;
    }

    std::string openError;

    if (! backend_->open (realDriverName_, openError))
    {
        setError (openError);
        initialized_ = true;
        startUi();
        return ASIOTrue;
    }

    real_ = backend_->driver();

    if (real_ == nullptr)
    {
        setError ("The real ASIO driver did not return an interface.");
        backend_->close();
        real_ = nullptr;
        initialized_ = true;
        startUi();
        return ASIOTrue;
    }

    if (! real_->init (sysHandle))
    {
        char message[128] = {};
        real_->getErrorMessage (message);
        setError (std::string ("Real ASIO driver init failed: ") + message);
        backend_->close();
        real_ = nullptr;
        initialized_ = true;
        startUi();
        return ASIOTrue;
    }

    real_->getChannels (&inputChannels_, &outputChannels_);
    real_->getSampleRate (&sampleRate_);

    initialized_ = true;
    error_.clear();
    startUi();
    debugLog ("ShimDriver::init exit ok driver='%s' channels=%ld/%ld", realDriverName_.c_str(),
              inputChannels_, outputChannels_);
    return ASIOTrue;
}

void ShimDriver::getDriverName (char* name)
{
    if (name == nullptr)
        return;

    std::strncpy (name, "SineFold Monitor", 31);
    name[31] = 0;
}

long ShimDriver::getDriverVersion()
{
    return 0x00010000L;
}

void ShimDriver::getErrorMessage (char* string)
{
    if (string == nullptr)
        return;

    std::strncpy (string, error_.c_str(), 127);
    string[127] = 0;
}

ASIOError ShimDriver::start()
{
    if (real_ == nullptr)
        return ASE_NotPresent;

    return real_->start();
}

ASIOError ShimDriver::stop()
{
    debugLog ("ShimDriver::stop");

    if (real_ == nullptr)
        return ASE_NotPresent;

    return real_->stop();
}

ASIOError ShimDriver::getChannels (long* numInputChannels, long* numOutputChannels)
{
    if (! initialized_)
        return ASE_NotPresent;

    if (real_ == nullptr)
    {
        if (numInputChannels != nullptr)
            *numInputChannels = 0;

        if (numOutputChannels != nullptr)
            *numOutputChannels = 0;

        return ASE_OK;
    }

    return real_->getChannels (numInputChannels, numOutputChannels);
}

ASIOError ShimDriver::getLatencies (long* inputLatency, long* outputLatency)
{
    if (! initialized_)
        return ASE_NotPresent;

    if (real_ == nullptr)
    {
        if (inputLatency != nullptr)
            *inputLatency = 0;

        if (outputLatency != nullptr)
            *outputLatency = 0;

        return ASE_OK;
    }

    long input = 0;
    long output = 0;
    const auto result = real_->getLatencies (&input, &output);

    if (result != ASE_OK)
        return result;

    if (inputLatency != nullptr)
        *inputLatency = input;

    if (outputLatency != nullptr)
        *outputLatency = output + (chain_ != nullptr ? chain_->latencySamples() : 0);

    return ASE_OK;
}

ASIOError ShimDriver::getBufferSize (long* minSize, long* maxSize, long* preferredSize, long* granularity)
{
    if (! initialized_)
        return ASE_NotPresent;

    if (real_ == nullptr)
    {
        if (minSize != nullptr)
            *minSize = 32;

        if (maxSize != nullptr)
            *maxSize = 2048;

        if (preferredSize != nullptr)
            *preferredSize = 128;

        if (granularity != nullptr)
            *granularity = 1;

        return ASE_OK;
    }

    return real_->getBufferSize (minSize, maxSize, preferredSize, granularity);
}

ASIOError ShimDriver::canSampleRate (ASIOSampleRate sampleRate)
{
    if (real_ == nullptr)
        return initialized_ ? ASE_NoClock : ASE_NotPresent;

    return real_->canSampleRate (sampleRate);
}

ASIOError ShimDriver::getSampleRate (ASIOSampleRate* sampleRate)
{
    if (! initialized_)
        return ASE_NotPresent;

    if (real_ == nullptr)
    {
        if (sampleRate != nullptr)
            *sampleRate = 48000.0;

        return ASE_OK;
    }

    return real_->getSampleRate (sampleRate);
}

ASIOError ShimDriver::setSampleRate (ASIOSampleRate sampleRate)
{
    if (real_ == nullptr)
        return ASE_NotPresent;

    const auto result = real_->setSampleRate (sampleRate);

    if (result == ASE_OK)
    {
        sampleRate_ = sampleRate;

        if (buffersCreated_ && chain_ != nullptr)
        {
            chain_->prepare (sampleRate_, bufferSize_);
            chainPrepared_ = true;
        }
    }

    return result;
}

ASIOError ShimDriver::getClockSources (ASIOClockSource* clocks, long* numSources)
{
    if (! initialized_)
        return ASE_NotPresent;

    if (real_ == nullptr)
    {
        if (numSources != nullptr)
            *numSources = 0;

        return ASE_OK;
    }

    return real_->getClockSources (clocks, numSources);
}

ASIOError ShimDriver::setClockSource (long reference)
{
    if (real_ == nullptr)
        return ASE_NotPresent;

    return real_->setClockSource (reference);
}

ASIOError ShimDriver::getSamplePosition (ASIOSamples* sPos, ASIOTimeStamp* tStamp)
{
    if (real_ == nullptr)
        return ASE_NotPresent;

    return real_->getSamplePosition (sPos, tStamp);
}

ASIOError ShimDriver::getChannelInfo (ASIOChannelInfo* info)
{
    if (real_ == nullptr)
        return ASE_NotPresent;

    return real_->getChannelInfo (info);
}

ASIOError ShimDriver::createBuffers (ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize,
                                     ASIOCallbacks* callbacks)
{
    debugLog ("ShimDriver::createBuffers enter channels=%ld size=%ld", numChannels, bufferSize);

    if (real_ == nullptr)
        return ASE_NotPresent;

    if (bufferInfos == nullptr || callbacks == nullptr || numChannels <= 0 || bufferSize <= 0)
        return ASE_InvalidParameter;

    if (buffersCreated_)
        return ASE_InvalidMode;

    hostCallbacks_ = *callbacks;
    channels_.assign (bufferInfos, bufferInfos + numChannels);
    realInfos_ = channels_;

    for (auto& info : realInfos_)
    {
        info.buffers[0] = nullptr;
        info.buffers[1] = nullptr;
    }

    realCallbacks_.bufferSwitch = &ShimDriver::bufferSwitchThunk;
    realCallbacks_.sampleRateDidChange = &ShimDriver::sampleRateThunk;
    realCallbacks_.asioMessage = &ShimDriver::asioMessageThunk;
    realCallbacks_.bufferSwitchTimeInfo = &ShimDriver::bufferSwitchTimeInfoThunk;

    activeInstance_.store (this);

    const auto result = real_->createBuffers (realInfos_.data(), numChannels, bufferSize, &realCallbacks_);

    if (result != ASE_OK)
    {
        activeInstance_.store (nullptr);
        channels_.clear();
        realInfos_.clear();
        setError ("The real ASIO driver rejected createBuffers.");
        return result;
    }

    for (std::size_t i = 0; i < channels_.size(); ++i)
    {
        if (realInfos_[i].buffers[0] == nullptr || realInfos_[i].buffers[1] == nullptr)
        {
            real_->disposeBuffers();
            activeInstance_.store (nullptr);
            channels_.clear();
            realInfos_.clear();
            setError ("The real ASIO driver returned null buffers.");
            return ASE_HWMalfunction;
        }

        bufferInfos[i].buffers[0] = realInfos_[i].buffers[0];
        bufferInfos[i].buffers[1] = realInfos_[i].buffers[1];
        channels_[i].buffers[0] = realInfos_[i].buffers[0];
        channels_[i].buffers[1] = realInfos_[i].buffers[1];
    }

    bufferSize_ = bufferSize;
    cacheOutputFormats();

    if (chain_ != nullptr)
    {
        chain_->prepare (sampleRate_, bufferSize_);
        chainPrepared_ = true;
    }

    scratchLeft_.assign (static_cast<std::size_t> (bufferSize), 0.0f);
    scratchRight_.assign (static_cast<std::size_t> (bufferSize), 0.0f);
    buffersCreated_ = true;

    if (chain_ != nullptr)
        error_ = chain_->lastError();
    else
        error_.clear();

    if (chain_ != nullptr && chain_->latencySamples() > 0
        && hostCallbacks_.asioMessage != nullptr)
        hostCallbacks_.asioMessage (kAsioLatenciesChanged, 0, nullptr, nullptr);

    debugLog ("ShimDriver::createBuffers exit ok chain=%p latency=%d error='%s'",
              static_cast<void*> (chain_.get()),
              chain_ != nullptr ? chain_->latencySamples() : 0, error_.c_str());
    return ASE_OK;
}

ASIOError ShimDriver::disposeBuffers()
{
    debugLog ("ShimDriver::disposeBuffers");

    if (real_ == nullptr)
        return ASE_NotPresent;

    if (! buffersCreated_)
        return ASE_OK;

    const auto result = real_->disposeBuffers();

    if (activeInstance_.load() == this)
        activeInstance_.store (nullptr);

    buffersCreated_ = false;
    chainPrepared_ = false;
    channels_.clear();
    realInfos_.clear();
    hostCallbacks_ = {};
    scratchLeft_.clear();
    scratchRight_.clear();
    return result;
}

ASIOError ShimDriver::controlPanel()
{
    auto* existingManager = juce::MessageManager::getInstanceWithoutCreating();
    debugLog ("ShimDriver::controlPanel enter enableUi=%d manager=%p isMessageThread=%d",
              enableUi_ ? 1 : 0, static_cast<void*> (existingManager),
              existingManager != nullptr && existingManager->isThisTheMessageThread() ? 1 : 0);

    if (! enableUi_)
        return ASE_OK;

    juce::MessageManager::getInstance();
    showControlPanel();
    return ASE_OK;
}

void ShimDriver::showControlPanel()
{
    debugLog ("ShimDriver::showControlPanel enter panel=%p", static_cast<void*> (panel_.get()));

    startUi();

    if (panel_ == nullptr)
        panel_ = std::make_unique<ControlPanel> (*this);

    panel_->show();
    refreshTray();
    debugLog ("ShimDriver::showControlPanel exit panel=%p", static_cast<void*> (panel_.get()));
}

void ShimDriver::startUi()
{
    if (! enableUi_)
        return;

    auto* manager = juce::MessageManager::getInstanceWithoutCreating();

    if (manager == nullptr)
        manager = juce::MessageManager::getInstance();

    if (manager == nullptr || ! manager->isThisTheMessageThread())
    {
        debugLog ("ShimDriver::startUi skipped: not on the message thread");
        return;
    }

    createUiObjects();
}

void ShimDriver::createUiObjects()
{
    if (settings_.trayEnabled && tray_ == nullptr)
        tray_ = std::make_unique<TrayIcon> (*this, [this] { showControlPanel(); });
}

void ShimDriver::setTrayEnabled (bool enabled)
{
    settings_.trayEnabled = enabled;
    std::string error;
    settings_.save (error);

    if (! enabled)
    {
        tray_.reset();
        return;
    }

    startUi();
    refreshTray();
}

void ShimDriver::refreshTray()
{
    if (tray_ != nullptr)
        tray_->refresh();
}

DriverStatus ShimDriver::status() const
{
    DriverStatus result;
    result.initialized = initialized_;
    result.realDriverOpen = real_ != nullptr;
    result.chainActive = chain_ != nullptr && chain_->isActive();
    result.chainBypassed = chain_ != nullptr && chain_->isBypassed();
    result.realDriverName = realDriverName_;
    result.error = error_;
    result.inputChannels = inputChannels_;
    result.outputChannels = outputChannels_;
    result.bufferSize = bufferSize_;
    result.sampleRate = sampleRate_;

    if (real_ != nullptr)
        real_->getLatencies (&result.inputLatency, &result.outputLatency);

    if (chain_ != nullptr)
        result.outputLatency += chain_->latencySamples();

    return result;
}

std::vector<std::string> ShimDriver::availableDrivers()
{
    RealDriverHost host;
    auto drivers = host.listDrivers();

    // Never offer the shim itself as the hardware driver to monitor.
    drivers.erase (std::remove (drivers.begin(), drivers.end(), std::string ("SineFold Monitor")),
                   drivers.end());
    return drivers;
}

bool ShimDriver::updateRealDriverName (const std::string& name, std::string& error)
{
    settings_.realDriverName = name;
    return settings_.save (error);
}

bool ShimDriver::saveSettings (std::string& error)
{
    return settings_.save (error);
}

void ShimDriver::setActiveChain (int index)
{
    if (settings_.chains.empty())
        return;

    index = std::clamp (index, 0, static_cast<int> (settings_.chains.size()) - 1);
    settings_.activeChain = index;

    // When a structural edit is waiting for the next reconnect, the live bank
    // can hold fewer chains than the settings. Persist the choice and leave the
    // audio on the chain that is currently loaded.
    if (auto* bank = dynamic_cast<ChainBank*> (chain_.get()))
    {
        if (index < bank->numChains())
            bank->setActiveChain (index);
    }

    std::string error;
    settings_.save (error);
    refreshTray();
}

void ShimDriver::setChainBypassed (bool bypassed)
{
    if (auto* bank = dynamic_cast<ChainBank*> (chain_.get()))
        bank->setBypassed (bypassed);
}

void ShimDriver::setFadeMs (int fadeMs)
{
    fadeMs = std::clamp (fadeMs, 0, 1000);
    settings_.fadeMs = fadeMs;

    if (auto* bank = dynamic_cast<ChainBank*> (chain_.get()))
        bank->setFadeMs (fadeMs);

    std::string error;
    settings_.save (error);
}

void ShimDriver::setOutputTrimDb (double decibels)
{
    settings_.outputTrimDb = std::clamp (decibels, -24.0, 12.0);
    outputGain_.store (static_cast<float> (std::pow (10.0, settings_.outputTrimDb / 20.0)),
                       std::memory_order_relaxed);

    std::string error;
    settings_.save (error);
}

VstChain* ShimDriver::getVstChain (int index) const
{
    if (auto* bank = dynamic_cast<ChainBank*> (chain_.get()))
    {
        auto* chain = bank->getChain (index);

        if (auto* monitor = dynamic_cast<MonitorChain*> (chain))
            return &monitor->vstChain();

        return dynamic_cast<VstChain*> (chain);
    }

    return nullptr;
}

EqProcessor* ShimDriver::getEqProcessor (int index) const
{
    if (auto* bank = dynamic_cast<ChainBank*> (chain_.get()))
    {
        if (auto* monitor = dynamic_cast<MonitorChain*> (bank->getChain (index)))
            return &monitor->eq();
    }

    return nullptr;
}

ConvolutionProcessor* ShimDriver::getConvolutionProcessor (int index) const
{
    if (auto* bank = dynamic_cast<ChainBank*> (chain_.get()))
    {
        if (auto* monitor = dynamic_cast<MonitorChain*> (bank->getChain (index)))
            return &monitor->convolution();
    }

    return nullptr;
}

void ShimDriver::syncEqSettings (int index)
{
    if (index < 0 || index >= static_cast<int> (settings_.chains.size()))
        return;

    if (auto* eq = getEqProcessor (index))
        eq->setSettings (settings_.chains[static_cast<std::size_t> (index)].eq);
}

void ShimDriver::syncConvolutionSettings (int index)
{
    if (index < 0 || index >= static_cast<int> (settings_.chains.size()))
        return;

    if (auto* convolution = getConvolutionProcessor (index))
        convolution->setSettings (
            settings_.chains[static_cast<std::size_t> (index)].convolution);
}

ASIOError ShimDriver::openRealDriverPanel()
{
    if (real_ == nullptr)
        return ASE_NotPresent;

    return real_->controlPanel();
}

ASIOError ShimDriver::future (long selector, void* opt)
{
    if (real_ == nullptr)
        return ASE_NotPresent;

    return real_->future (selector, opt);
}

ASIOError ShimDriver::outputReady()
{
    return ASE_OK;
}

void ShimDriver::bufferSwitchThunk (long doubleBufferIndex, ASIOBool directProcess)
{
    if (auto* instance = activeInstance_.load())
        instance->onBufferSwitch (doubleBufferIndex, directProcess);
}

void ShimDriver::sampleRateThunk (ASIOSampleRate sampleRate)
{
    if (auto* instance = activeInstance_.load())
        instance->onSampleRateChanged (sampleRate);
}

long ShimDriver::asioMessageThunk (long selector, long value, void* message, double* opt)
{
    if (auto* instance = activeInstance_.load())
        return instance->onAsioMessage (selector, value, message, opt);

    return 0;
}

ASIOTime* ShimDriver::bufferSwitchTimeInfoThunk (ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess)
{
    if (auto* instance = activeInstance_.load())
        return instance->onBufferSwitchTimeInfo (params, doubleBufferIndex, directProcess);

    return params;
}

void ShimDriver::onBufferSwitch (long doubleBufferIndex, ASIOBool directProcess)
{
    if (hostCallbacks_.bufferSwitch != nullptr)
        hostCallbacks_.bufferSwitch (doubleBufferIndex, directProcess);

    processOutput (doubleBufferIndex);
}

ASIOTime* ShimDriver::onBufferSwitchTimeInfo (ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess)
{
    ASIOTime* result = params;

    if (hostCallbacks_.bufferSwitchTimeInfo != nullptr)
        result = hostCallbacks_.bufferSwitchTimeInfo (params, doubleBufferIndex, directProcess);
    else if (hostCallbacks_.bufferSwitch != nullptr)
        hostCallbacks_.bufferSwitch (doubleBufferIndex, directProcess);

    processOutput (doubleBufferIndex);
    return result;
}

void ShimDriver::onSampleRateChanged (ASIOSampleRate sampleRate)
{
    sampleRate_ = sampleRate;

    // Do not prepare on the audio thread. The chain runs dry at the new rate
    // until the host or real driver resets and createBuffers prepares it.
    chainPrepared_ = false;

    if (hostCallbacks_.sampleRateDidChange != nullptr)
        hostCallbacks_.sampleRateDidChange (sampleRate);
}

long ShimDriver::onAsioMessage (long selector, long value, void* message, double* opt)
{
    if (hostCallbacks_.asioMessage == nullptr)
        return 0;

    return hostCallbacks_.asioMessage (selector, value, message, opt);
}

void ShimDriver::processOutput (long doubleBufferIndex) noexcept
{
    if (! buffersCreated_ || ! chainPrepared_ || chain_ == nullptr || ! chain_->isActive())
        return;

    void* left = findOutputBuffer (0, doubleBufferIndex);
    void* right = findOutputBuffer (1, doubleBufferIndex);

    if (left == nullptr || right == nullptr)
        return;

    const auto leftFormat = outputFormats_[0];
    const auto rightFormat = outputFormats_[1];

    if (leftFormat == SampleFormat::Unsupported || rightFormat == SampleFormat::Unsupported)
        return;

    try
    {
        const auto gain = outputGain_.load (std::memory_order_relaxed);

        if (leftFormat == SampleFormat::Float32 && rightFormat == SampleFormat::Float32)
        {
            auto* leftFloat = static_cast<float*> (left);
            auto* rightFloat = static_cast<float*> (right);
            chain_->process (leftFloat, rightFloat, static_cast<int> (bufferSize_));

            if (gain != 1.0f)
            {
                for (long i = 0; i < bufferSize_; ++i)
                {
                    leftFloat[i] *= gain;
                    rightFloat[i] *= gain;
                }
            }

            return;
        }

        asioToFloat (left, scratchLeft_.data(), static_cast<int> (bufferSize_), leftFormat);
        asioToFloat (right, scratchRight_.data(), static_cast<int> (bufferSize_), rightFormat);
        chain_->process (scratchLeft_.data(), scratchRight_.data(), static_cast<int> (bufferSize_));

        if (gain != 1.0f)
        {
            for (long i = 0; i < bufferSize_; ++i)
            {
                scratchLeft_[static_cast<std::size_t> (i)] *= gain;
                scratchRight_[static_cast<std::size_t> (i)] *= gain;
            }
        }

        floatToAsio (scratchLeft_.data(), left, static_cast<int> (bufferSize_), leftFormat);
        floatToAsio (scratchRight_.data(), right, static_cast<int> (bufferSize_), rightFormat);
    }
    catch (...)
    {
        // A processing failure must never silence the host. Buffers keep the
        // host's dry signal when this happens.
    }
}

void* ShimDriver::findOutputBuffer (long channel, long doubleBufferIndex) const noexcept
{
    for (const auto& info : channels_)
    {
        if (info.isInput == ASIOFalse && info.channelNum == channel)
            return info.buffers[doubleBufferIndex == 0 ? 0 : 1];
    }

    return nullptr;
}

void ShimDriver::cacheOutputFormats() noexcept
{
    outputFormats_[0] = SampleFormat::Unsupported;
    outputFormats_[1] = SampleFormat::Unsupported;

    for (long channel = 0; channel < 2; ++channel)
    {
        ASIOChannelInfo info {};
        info.channel = channel;
        info.isInput = ASIOFalse;

        if (real_->getChannelInfo (&info) == ASE_OK)
            outputFormats_[channel] = sampleFormatFromAsio (info.type);
    }
}

std::string ShimDriver::detectedDriverName()
{
    if (backend_ == nullptr)
        return {};

    std::vector<std::string> candidates;

    for (const auto& name : backend_->listDrivers())
    {
        if (name != "SineFold Monitor")
            candidates.push_back (name);
    }

    if (candidates.size() == 1)
        return candidates.front();

    return {};
}

void ShimDriver::buildChainFromSettings()
{
    outputGain_.store (static_cast<float> (std::pow (10.0, settings_.outputTrimDb / 20.0)),
                       std::memory_order_relaxed);

    std::vector<std::unique_ptr<OutputChain>> chains;

    if (settings_.chains.empty())
    {
        chains.push_back (std::make_unique<NullChain>());
    }
    else
    {
        chains.reserve (settings_.chains.size());

        for (const auto& chain : settings_.chains)
            chains.push_back (std::make_unique<MonitorChain> (chain.slots, chain.eq,
                                                             chain.convolution));
    }

    auto bank = std::make_unique<ChainBank> (std::move (chains));
    bank->setFadeMs (settings_.fadeMs);
    bank->setActiveChain (settings_.activeChain);

    setChain (std::move (bank));

    chainGeneration_.fetch_add (1, std::memory_order_acq_rel);
}

bool ShimDriver::reloadChainIfIdle()
{
    if (buffersCreated_)
        return false;

    buildChainFromSettings();

    if (chain_ != nullptr)
    {
        // Load the plugins now so their editors can be opened before the host
        // starts a stream; createBuffers prepares them again with the real
        // sample rate and block size.
        chain_->prepare (sampleRate_, bufferSize_ > 0 ? bufferSize_ : 512);
        chainPrepared_ = false;
        error_ = chain_->lastError();
    }
    else
    {
        error_.clear();
    }

    debugLog ("ShimDriver::reloadChainIfIdle ok slots=%d latency=%d error='%s'",
              getVstChain (0) != nullptr ? getVstChain (0)->getNumSlots() : 0,
              chain_ != nullptr ? chain_->latencySamples() : 0,
              error_.c_str());

    return true;
}

void ShimDriver::setError (const std::string& error)
{
    error_ = error;
}

} // namespace sinefold
