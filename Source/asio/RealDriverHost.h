#pragma once

#include "AsioBackend.h"

#include <memory>

namespace sinefold
{

// Enumerates and opens real ASIO drivers through the SDK's Windows COM loader.
class RealDriverHost final : public AsioBackend
{
public:
    RealDriverHost();
    ~RealDriverHost() override;

    std::vector<std::string> listDrivers() override;
    bool open (const std::string& driverName, std::string& error) override;
    IASIO* driver() const noexcept override { return driver_; }
    void close() noexcept override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    IASIO* driver_ = nullptr;
    int index_ = -1;
};

} // namespace sinefold
