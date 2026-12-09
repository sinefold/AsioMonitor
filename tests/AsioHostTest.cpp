// Hardware smoke test: loads the built shim DLL directly (no registration),
// opens the real ASIO driver from SINEFOLD_REAL_DRIVER or settings.json, creates
// buffers, and counts callbacks. Run it with the interface connected and no
// other ASIO host open.

#include "asio/DriverIds.h"

#include <windows.h>
#include <objbase.h>
#include <rpc.h>
#include <rpcndr.h>
#include <ole2.h>
#include "iasiodrv.h"

#include <atomic>
#include <cstdio>
#include <cwchar>

// Provided by the SDK loader when the driver is opened by its registered name.
IASIO* theAsioDriver = nullptr;
bool loadAsioDriver (char* name);

namespace
{

std::atomic<int> gCallbacks { 0 };

void bufferSwitch (long, ASIOBool)
{
    gCallbacks.fetch_add (1);
}

long asioMessage (long selector, long value, void*, double*)
{
    return selector == kAsioSelectorSupported ? 0 : value;
}

ASIOTime* bufferSwitchTimeInfo (ASIOTime* params, long index, ASIOBool direct)
{
    bufferSwitch (index, direct);
    return params;
}

} // namespace

int wmain (int argc, wchar_t** argv)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);

    if (argc < 2)
    {
        std::printf ("usage: sinefold_hosttest <path-to-SineFoldMonitorAsio.dll> [--panel]\n");
        std::printf ("       sinefold_hosttest --registered [--panel]\n");
        return 2;
    }

    const bool registered = std::wcscmp (argv[1], L"--registered") == 0;
    const bool showPanel = (registered && argc > 2 && std::wcscmp (argv[2], L"--panel") == 0)
                        || (! registered && argc > 2 && std::wcscmp (argv[2], L"--panel") == 0);

    HMODULE library = nullptr;
    IASIO* asio = nullptr;

    if (registered)
    {
        char name[] = "SineFold Monitor";

        if (! loadAsioDriver (name) || theAsioDriver == nullptr)
        {
            std::printf ("registered driver 'SineFold Monitor' was not found\n");
            return 2;
        }

        asio = theAsioDriver;
    }
    else
    {
        library = LoadLibraryW (argv[1]);

        if (library == nullptr)
        {
            std::printf ("LoadLibrary failed: %lu\n", GetLastError());
            return 2;
        }

        using GetClassObjectFn = HRESULT (STDAPICALLTYPE*) (REFCLSID, REFIID, LPVOID*);
        const auto getClassObject = reinterpret_cast<GetClassObjectFn> (
            GetProcAddress (library, "DllGetClassObject"));

        if (getClassObject == nullptr)
        {
            std::printf ("DllGetClassObject not found\n");
            FreeLibrary (library);
            return 2;
        }

        IClassFactory* factory = nullptr;

        if (FAILED (getClassObject (sinefold::kDriverClsid, IID_IClassFactory,
                                    reinterpret_cast<void**> (&factory))) || factory == nullptr)
        {
            std::printf ("DllGetClassObject failed\n");
            FreeLibrary (library);
            return 2;
        }

        const auto createResult = factory->CreateInstance (nullptr, sinefold::kDriverClsid,
                                                             reinterpret_cast<void**> (&asio));
        factory->Release();

        if (FAILED (createResult) || asio == nullptr)
        {
            std::printf ("CreateInstance failed\n");
            FreeLibrary (library);
            return 2;
        }
    }

    if (! asio->init (GetConsoleWindow()))
    {
        char message[128] = {};
        asio->getErrorMessage (message);
        std::printf ("init failed: %s\n", message);
        asio->Release();
        FreeLibrary (library);
        return 1;
    }

    long inputs = 0;
    long outputs = 0;
    long minSize = 0;
    long maxSize = 0;
    long preferred = 0;
    long granularity = 0;
    ASIOSampleRate sampleRate = 0.0;

    asio->getChannels (&inputs, &outputs);
    asio->getBufferSize (&minSize, &maxSize, &preferred, &granularity);
    asio->getSampleRate (&sampleRate);

    std::printf ("channels: %ld in %ld out\n", inputs, outputs);
    std::printf ("buffer: %ld..%ld preferred %ld granularity %ld\n",
                 minSize, maxSize, preferred, granularity);
    std::printf ("sample rate: %.0f\n", sampleRate);

    if (inputs < 2 || outputs < 2)
    {
        char message[128] = {};
        asio->getErrorMessage (message);
        std::printf ("not enough channels (degraded init?): %s\n", message);
        asio->Release();
        FreeLibrary (library);
        return 1;
    }

    ASIOBufferInfo infos[4] {};
    infos[0].isInput = ASIOTrue;
    infos[0].channelNum = 0;
    infos[1].isInput = ASIOTrue;
    infos[1].channelNum = 1;
    infos[2].isInput = ASIOFalse;
    infos[2].channelNum = 0;
    infos[3].isInput = ASIOFalse;
    infos[3].channelNum = 1;

    ASIOCallbacks callbacks {};
    callbacks.bufferSwitch = &bufferSwitch;
    callbacks.sampleRateDidChange = nullptr;
    callbacks.asioMessage = &asioMessage;
    callbacks.bufferSwitchTimeInfo = &bufferSwitchTimeInfo;

    auto result = asio->createBuffers (infos, 4, preferred, &callbacks);

    if (result != ASE_OK)
    {
        std::printf ("createBuffers failed: %d\n", static_cast<int> (result));
        asio->Release();
        FreeLibrary (library);
        return 1;
    }

    {
        char message[128] = {};
        asio->getErrorMessage (message);

        if (message[0] != 0)
            std::printf ("chain warning: %s\n", message);
    }

    long inputLatency = 0;
    long outputLatency = 0;
    asio->getLatencies (&inputLatency, &outputLatency);
    std::printf ("latency: %ld in, %ld out samples\n", inputLatency, outputLatency);

    result = asio->start();

    if (result != ASE_OK)
    {
        std::printf ("start failed: %d\n", static_cast<int> (result));
        asio->disposeBuffers();
        asio->Release();
        FreeLibrary (library);
        return 1;
    }

    if (showPanel)
    {
        asio->controlPanel();

        for (int i = 0; i < 1000; ++i)
        {
            MSG message {};

            while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage (&message);
                DispatchMessageW (&message);
            }

            Sleep (10);
        }
    }

    for (int i = 0; i < 3000 && gCallbacks.load() < 100; ++i)
        Sleep (1);

    std::printf ("stopping\n");
    asio->stop();
    std::printf ("disposing\n");
    asio->disposeBuffers();
    std::printf ("releasing\n");

    if (registered)
    {
        // The SDK's driver list owns this reference and releases it at exit.
    }
    else
    {
        asio->Release();
    }

    std::printf ("freeing\n");

    if (library != nullptr)
        FreeLibrary (library);

    std::printf ("callbacks: %d\n", gCallbacks.load());
    return gCallbacks.load() > 0 ? 0 : 1;
}
