#pragma once

#include "chain/VstChain.h"
#include "dsp/Eq.h"

#include <string>
#include <vector>

namespace sinefold
{

// One monitoring chain: the ordered VST3 slots followed by the native,
// zero-latency EQ. The EQ is always part of the chain (it has no bypass); a
// neutral EQ is skipped so an empty chain stays bit-exact. Its parameters can
// change under a running stream, unlike the VST slot list.
class MonitorChain final : public OutputChain
{
public:
    MonitorChain (std::vector<PluginSlotSettings> slots, EqSettings eq);
    ~MonitorChain() override;

    void prepare (double sampleRate, int maxBlockSize) override;
    void process (float* left, float* right, int numSamples) noexcept override;
    int latencySamples() const noexcept override;
    bool isActive() const noexcept override;
    std::string lastError() const override;

    VstChain& vstChain() noexcept { return vst_; }
    const VstChain& vstChain() const noexcept { return vst_; }
    EqProcessor& eq() noexcept { return eq_; }

private:
    VstChain vst_;
    EqProcessor eq_;
};

} // namespace sinefold
