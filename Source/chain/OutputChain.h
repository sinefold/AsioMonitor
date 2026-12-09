#pragma once

#include <string>

namespace sinefold
{

// The processing boundary between the ASIO router and the monitoring chain.
// The chain receives stereo float buffers in place and must not allocate on
// the audio thread.
class OutputChain
{
public:
    virtual ~OutputChain() = default;

    virtual void prepare (double sampleRate, int maxBlockSize) = 0;
    virtual void process (float* left, float* right, int numSamples) noexcept = 0;
    virtual int latencySamples() const noexcept = 0;
    virtual bool isActive() const noexcept = 0;
    virtual bool isBypassed() const noexcept { return false; }
    virtual std::string lastError() const { return {}; }
};

// Pass-through chain used by the driver until the VST host is wired in.
class NullChain final : public OutputChain
{
public:
    void prepare (double, int) override {}
    void process (float*, float*, int) noexcept override {}
    int latencySamples() const noexcept override { return 0; }
    bool isActive() const noexcept override { return false; }
};

} // namespace sinefold
