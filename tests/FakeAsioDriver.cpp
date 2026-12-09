#include "FakeAsioDriver.h"

#include "asio/SampleConvert.h"

#include <cstring>

namespace sinefold
{

FakeAsioDriver::FakeAsioDriver() = default;

FakeAsioDriver::~FakeAsioDriver()
{
    freeBuffers();
}

HRESULT STDMETHODCALLTYPE FakeAsioDriver::QueryInterface (REFIID riid, void** ppvObject)
{
    if (ppvObject == nullptr)
        return E_POINTER;

    if (riid == IID_IUnknown)
    {
        *ppvObject = static_cast<IASIO*> (this);
        AddRef();
        return S_OK;
    }

    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE FakeAsioDriver::AddRef()
{
    return refCount_.fetch_add (1) + 1;
}

ULONG STDMETHODCALLTYPE FakeAsioDriver::Release()
{
    const auto previous = refCount_.fetch_sub (1);

    if (previous == 1)
    {
        delete this;
        return 0;
    }

    return previous - 1;
}

ASIOBool FakeAsioDriver::init (void*)
{
    initialized_ = true;
    return ASIOTrue;
}

void FakeAsioDriver::getDriverName (char* name)
{
    std::strcpy (name, "Fake ASIO");
}

long FakeAsioDriver::getDriverVersion()
{
    return 1;
}

void FakeAsioDriver::getErrorMessage (char* string)
{
    std::strcpy (string, "");
}

ASIOError FakeAsioDriver::start()
{
    started_ = true;
    return ASE_OK;
}

ASIOError FakeAsioDriver::stop()
{
    started_ = false;
    return ASE_OK;
}

ASIOError FakeAsioDriver::getChannels (long* numInputChannels, long* numOutputChannels)
{
    *numInputChannels = 2;
    *numOutputChannels = 2;
    return ASE_OK;
}

ASIOError FakeAsioDriver::getLatencies (long* inputLatency, long* outputLatency)
{
    *inputLatency = inputLatency_;
    *outputLatency = outputLatency_;
    return ASE_OK;
}

ASIOError FakeAsioDriver::getBufferSize (long* minSize, long* maxSize, long* preferredSize, long* granularity)
{
    *minSize = 32;
    *maxSize = 2048;
    *preferredSize = preferredBufferSize_;
    *granularity = 1;
    return ASE_OK;
}

ASIOError FakeAsioDriver::canSampleRate (ASIOSampleRate sampleRate)
{
    return (sampleRate == 44100.0 || sampleRate == 48000.0 || sampleRate == 96000.0)
        ? ASE_OK : ASE_NoClock;
}

ASIOError FakeAsioDriver::getSampleRate (ASIOSampleRate* sampleRate)
{
    *sampleRate = sampleRate_;
    return ASE_OK;
}

ASIOError FakeAsioDriver::setSampleRate (ASIOSampleRate sampleRate)
{
    sampleRate_ = sampleRate;
    return ASE_OK;
}

ASIOError FakeAsioDriver::getClockSources (ASIOClockSource* clocks, long* numSources)
{
    if (clocks != nullptr)
    {
        clocks[0].index = 0;
        clocks[0].associatedChannel = -1;
        clocks[0].associatedGroup = -1;
        clocks[0].isCurrentSource = ASIOTrue;
        std::strcpy (clocks[0].name, "Internal");
    }

    *numSources = 1;
    return ASE_OK;
}

ASIOError FakeAsioDriver::setClockSource (long)
{
    return ASE_OK;
}

ASIOError FakeAsioDriver::getSamplePosition (ASIOSamples* sPos, ASIOTimeStamp* tStamp)
{
    const auto position = static_cast<long long> (samplePosition_);
    sPos->hi = static_cast<unsigned long> (position >> 32);
    sPos->lo = static_cast<unsigned long> (position & 0xffffffff);
    tStamp->hi = 0;
    tStamp->lo = 0;
    return ASE_OK;
}

ASIOError FakeAsioDriver::getChannelInfo (ASIOChannelInfo* info)
{
    if (info == nullptr)
        return ASE_InvalidParameter;

    if (info->channel < 0 || info->channel > 1)
        return ASE_InvalidParameter;

    info->isActive = ASIOTrue;
    info->channelGroup = 0;
    info->type = sampleType_;
    std::strcpy (info->name, info->isInput ? "Fake In" : "Fake Out");
    return ASE_OK;
}

ASIOError FakeAsioDriver::createBuffers (ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize,
                                         ASIOCallbacks* callbacks)
{
    if (bufferInfos == nullptr || callbacks == nullptr || numChannels <= 0 || bufferSize <= 0)
        return ASE_InvalidParameter;

    freeBuffers();

    const auto bytesPerSample = sampleFormatBytes (sampleFormatFromAsio (sampleType_));

    if (bytesPerSample <= 0)
        return ASE_InvalidParameter;

    callbacks_ = *callbacks;
    bufferSize_ = bufferSize;
    channels_.assign (bufferInfos, bufferInfos + numChannels);
    storage_.resize (static_cast<std::size_t> (numChannels) * 2);

    for (long i = 0; i < numChannels; ++i)
    {
        for (int half = 0; half < 2; ++half)
        {
            auto& block = storage_[static_cast<std::size_t> (i * 2 + half)];
            block.assign (static_cast<std::size_t> (bufferSize * bytesPerSample), std::byte {});
            channels_[static_cast<std::size_t> (i)].buffers[half] = block.data();
            bufferInfos[i].buffers[half] = block.data();
        }
    }

    return ASE_OK;
}

ASIOError FakeAsioDriver::disposeBuffers()
{
    freeBuffers();
    return ASE_OK;
}

ASIOError FakeAsioDriver::controlPanel()
{
    ++controlPanelCount_;
    return ASE_OK;
}

ASIOError FakeAsioDriver::future (long selector, void*)
{
    lastFutureSelector_ = selector;
    return ASE_SUCCESS;
}

ASIOError FakeAsioDriver::outputReady()
{
    return ASE_OK;
}

void FakeAsioDriver::fillInput (long channel, long half, float value)
{
    void* buffer = inputBuffer (channel, half);

    if (buffer == nullptr)
        return;

    floatToAsio (&value, buffer, 1, sampleFormatFromAsio (sampleType_));
}

void FakeAsioDriver::fillOutput (long channel, long half, float value)
{
    void* buffer = outputBuffer (channel, half);

    if (buffer == nullptr)
        return;

    floatToAsio (&value, buffer, 1, sampleFormatFromAsio (sampleType_));
}

void* FakeAsioDriver::outputBuffer (long channel, long half) const
{
    for (const auto& info : channels_)
        if (info.isInput == ASIOFalse && info.channelNum == channel)
            return info.buffers[half];

    return nullptr;
}

void* FakeAsioDriver::inputBuffer (long channel, long half) const
{
    for (const auto& info : channels_)
        if (info.isInput == ASIOTrue && info.channelNum == channel)
            return info.buffers[half];

    return nullptr;
}

void FakeAsioDriver::fireBufferSwitch (long index)
{
    if (callbacks_.bufferSwitch != nullptr)
        callbacks_.bufferSwitch (index, ASIOTrue);
}

void FakeAsioDriver::fireTimeInfo (long index)
{
    ASIOTime time {};
    const auto position = static_cast<long long> (samplePosition_);
    time.timeInfo.samplePosition.hi = static_cast<unsigned long> (position >> 32);
    time.timeInfo.samplePosition.lo = static_cast<unsigned long> (position & 0xffffffff);
    time.timeInfo.sampleRate = sampleRate_;
    time.timeInfo.systemTime.hi = 0;
    time.timeInfo.systemTime.lo = 0;
    time.timeInfo.flags = kSystemTimeValid | kSamplePositionValid | kSampleRateValid;

    if (callbacks_.bufferSwitchTimeInfo != nullptr)
        callbacks_.bufferSwitchTimeInfo (&time, index, ASIOTrue);
    else if (callbacks_.bufferSwitch != nullptr)
        callbacks_.bufferSwitch (index, ASIOTrue);
}

void FakeAsioDriver::fireMessage (long selector, long value, void* message, double* opt)
{
    if (callbacks_.asioMessage != nullptr)
        callbacks_.asioMessage (selector, value, message, opt);
}

void FakeAsioDriver::fireSampleRateChange (ASIOSampleRate rate)
{
    sampleRate_ = rate;

    if (callbacks_.sampleRateDidChange != nullptr)
        callbacks_.sampleRateDidChange (rate);
}

void FakeAsioDriver::freeBuffers()
{
    channels_.clear();
    storage_.clear();
    bufferSize_ = 0;
    callbacks_ = {};
}

FakeBackend::FakeBackend()
    : driver_ (std::make_unique<FakeAsioDriver>())
{
}

FakeBackend::~FakeBackend()
{
    close();
}

std::vector<std::string> FakeBackend::listDrivers()
{
    return { "Fake ASIO" };
}

bool FakeBackend::open (const std::string& driverName, std::string& error)
{
    if (driverName != "Fake ASIO")
    {
        error = "unknown fake driver: " + driverName;
        return false;
    }

    if (driver_ == nullptr)
        driver_ = std::make_unique<FakeAsioDriver>();

    error.clear();
    return true;
}

void FakeBackend::close() noexcept
{
    driver_.reset();
}

} // namespace sinefold
