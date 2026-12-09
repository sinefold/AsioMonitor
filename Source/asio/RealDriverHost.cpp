#include "asio/RealDriverHost.h"

#include <cstring>

#include "asiolist.h"

namespace sinefold
{

std::unique_ptr<AsioBackend> makeRealAsioBackend()
{
    return std::make_unique<RealDriverHost>();
}

struct RealDriverHost::Impl
{
    AsioDriverList list;
};

RealDriverHost::RealDriverHost()
    : impl_ (std::make_unique<Impl>())
{
}

RealDriverHost::~RealDriverHost()
{
    close();
}

std::vector<std::string> RealDriverHost::listDrivers()
{
    std::vector<std::string> names;

    if (impl_ == nullptr)
        return names;

    const auto count = impl_->list.asioGetNumDev();

    for (int i = 0; i < count; ++i)
    {
        char name[256] = {};

        if (impl_->list.asioGetDriverName (i, name, static_cast<int> (sizeof (name))) == 0)
            names.emplace_back (name);
    }

    return names;
}

bool RealDriverHost::open (const std::string& driverName, std::string& error)
{
    close();

    if (impl_ == nullptr)
    {
        error = "ASIO driver list is not available";
        return false;
    }

    const auto count = impl_->list.asioGetNumDev();

    for (int i = 0; i < count; ++i)
    {
        char name[256] = {};

        if (impl_->list.asioGetDriverName (i, name, static_cast<int> (sizeof (name))) != 0)
            continue;

        if (driverName != name)
            continue;

        void* instance = nullptr;
        const auto result = impl_->list.asioOpenDriver (i, &instance);

        if (result != 0 || instance == nullptr)
        {
            error = "could not open ASIO driver '" + driverName + "' (error "
                  + std::to_string (result) + ")";
            return false;
        }

        driver_ = static_cast<IASIO*> (instance);
        index_ = i;
        error.clear();
        return true;
    }

    error = "ASIO driver '" + driverName + "' was not found; available:";

    for (const auto& name : listDrivers())
        error += " [" + name + "]";

    return false;
}

void RealDriverHost::close() noexcept
{
    if (impl_ != nullptr && index_ >= 0)
        impl_->list.asioCloseDriver (index_);

    index_ = -1;
    driver_ = nullptr;
}

} // namespace sinefold
