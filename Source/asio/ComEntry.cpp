#include "asio/DriverIds.h"
#include "asio/Registration.h"
#include "asio/ShimDriver.h"

#include <windows.h>
#include <atomic>
#include <mutex>

namespace
{

class ClassFactory final : public IClassFactory
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID riid, void** ppvObject) override
    {
        if (ppvObject == nullptr)
            return E_POINTER;

        if (riid == IID_IUnknown || riid == IID_IClassFactory)
        {
            *ppvObject = static_cast<IClassFactory*> (this);
            AddRef();
            return S_OK;
        }

        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return refCount_.fetch_add (1) + 1;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const auto previous = refCount_.fetch_sub (1);

        if (previous == 1)
        {
            delete this;
            return 0;
        }

        return previous - 1;
    }

    HRESULT STDMETHODCALLTYPE CreateInstance (IUnknown* outer, REFIID riid, void** ppvObject) override
    {
        if (ppvObject == nullptr)
            return E_POINTER;

        if (outer != nullptr)
            return CLASS_E_NOAGGREGATION;

        // REAPER (and possibly other hosts) create a temporary driver instance
        // only for ASIOControlPanel(), then release it immediately. The panel
        // and the audio engine must therefore share one process-wide object,
        // otherwise the panel is destroyed with the temporary instance.
        static std::once_flag once;
        static sinefold::ShimDriver* driver = nullptr;
        std::call_once (once, [] { driver = new sinefold::ShimDriver(); });

        return driver->QueryInterface (riid, ppvObject);
    }

    HRESULT STDMETHODCALLTYPE LockServer (BOOL lock) override
    {
        locked_.store (lock != FALSE);
        return S_OK;
    }

private:
    std::atomic<ULONG> refCount_ { 1 };
    std::atomic<bool> locked_ { false };
};

} // namespace

STDAPI DllGetClassObject (REFCLSID rclsid, REFIID riid, LPVOID* ppvObject)
{
    if (ppvObject == nullptr)
        return E_POINTER;

    if (! IsEqualGUID (sinefold::kDriverClsid, rclsid))
        return CLASS_E_CLASSNOTAVAILABLE;

    auto* factory = new ClassFactory();
    const auto result = factory->QueryInterface (riid, ppvObject);
    factory->Release();
    return result;
}

STDAPI DllCanUnloadNow()
{
    return S_FALSE;
}

STDAPI DllRegisterServer()
{
    std::wstring error;

    if (! sinefold::registerDriver (sinefold::modulePath(), error))
        return E_FAIL;

    return S_OK;
}

STDAPI DllUnregisterServer()
{
    std::wstring error;

    if (! sinefold::unregisterDriver (error))
        return E_FAIL;

    return S_OK;
}
