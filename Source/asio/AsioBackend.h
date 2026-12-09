#pragma once

#include <memory>
#include <string>
#include <vector>

#include <windows.h>
#include <objbase.h>
#include <rpc.h>
#include <rpcndr.h>
#include <ole2.h>
#include "iasiodrv.h"

namespace sinefold
{

// Owns the real ASIO driver instance and exposes it to the shim. Abstracted
// so the tests can inject a fake driver without COM or hardware.
class AsioBackend
{
public:
    virtual ~AsioBackend() = default;

    virtual std::vector<std::string> listDrivers() = 0;
    virtual bool open (const std::string& driverName, std::string& error) = 0;
    virtual IASIO* driver() const noexcept = 0;
    virtual void close() noexcept = 0;
};

std::unique_ptr<AsioBackend> makeRealAsioBackend();

} // namespace sinefold
