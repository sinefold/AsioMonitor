#include "asio/Registration.h"

#include "asio/DriverIds.h"

#include <windows.h>
#include <objbase.h>
#include <iterator>
#include <vector>

namespace sinefold
{
namespace
{

std::wstring lastErrorText (LSTATUS status)
{
    wchar_t* buffer = nullptr;
    const auto flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
                     | FORMAT_MESSAGE_IGNORE_INSERTS;
    FormatMessageW (flags, nullptr, static_cast<DWORD> (status), 0,
                    reinterpret_cast<wchar_t*> (&buffer), 0, nullptr);

    std::wstring text = buffer != nullptr ? buffer : L"unknown error";

    if (buffer != nullptr)
        LocalFree (buffer);

    return text;
}

bool writeString (HKEY key, const wchar_t* name, const std::wstring& value, std::wstring& error)
{
    const auto status = RegSetValueExW (key, name, 0, REG_SZ,
                                        reinterpret_cast<const BYTE*> (value.c_str()),
                                        static_cast<DWORD> ((value.size() + 1) * sizeof (wchar_t)));

    if (status != ERROR_SUCCESS)
    {
        error = L"Registry write failed: " + lastErrorText (status);
        return false;
    }

    return true;
}

bool createKey (HKEY root, const std::wstring& path, HKEY& key, std::wstring& error)
{
    const auto status = RegCreateKeyExW (root, path.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);

    if (status != ERROR_SUCCESS)
    {
        error = L"Could not create registry key " + path + L": " + lastErrorText (status);
        return false;
    }

    return true;
}

} // namespace

std::wstring driverClsidString()
{
    wchar_t buffer[64] = {};
    StringFromGUID2 (kDriverClsid, buffer, static_cast<int> (std::size (buffer)));
    return buffer;
}

RegistrationRoots defaultRegistrationRoots()
{
    RegistrationRoots roots;
    roots.asioRoot = HKEY_LOCAL_MACHINE;
    roots.asioKeyPath = L"SOFTWARE\\ASIO\\" + std::wstring (kDriverName);
    roots.classRoot = HKEY_CLASSES_ROOT;
    roots.classKeyPath = L"CLSID\\" + driverClsidString();
    return roots;
}

bool registerDriverAt (const std::wstring& dllPath, const RegistrationRoots& roots,
                       std::wstring& error)
{
    if (dllPath.empty())
    {
        error = L"The driver DLL path is empty.";
        return false;
    }

    HKEY classKey = nullptr;

    if (! createKey (roots.classRoot, roots.classKeyPath, classKey, error))
        return false;

    const bool wroteDescription = writeString (classKey, nullptr, kDriverDescription, error);
    RegCloseKey (classKey);

    if (! wroteDescription)
        return false;

    HKEY inprocKey = nullptr;

    if (! createKey (roots.classRoot, roots.classKeyPath + L"\\InprocServer32", inprocKey, error))
        return false;

    const bool wrotePath = writeString (inprocKey, nullptr, dllPath, error);
    const bool wroteThreading = wrotePath && writeString (inprocKey, L"ThreadingModel", L"Both", error);
    RegCloseKey (inprocKey);

    if (! wroteThreading)
        return false;

    HKEY asioKey = nullptr;

    if (! createKey (roots.asioRoot, roots.asioKeyPath, asioKey, error))
        return false;

    const bool wroteClsid = writeString (asioKey, L"CLSID", driverClsidString(), error);
    const bool wroteName = wroteClsid && writeString (asioKey, L"Description", kDriverDescription, error);
    RegCloseKey (asioKey);

    if (! wroteName)
        return false;

    error.clear();
    return true;
}

bool unregisterDriverAt (const RegistrationRoots& roots, std::wstring& error)
{
    const auto asioStatus = RegDeleteTreeW (roots.asioRoot, roots.asioKeyPath.c_str());
    const auto classStatus = RegDeleteTreeW (roots.classRoot, roots.classKeyPath.c_str());

    if (asioStatus != ERROR_SUCCESS && asioStatus != ERROR_FILE_NOT_FOUND)
    {
        error = L"Could not remove ASIO registration: " + lastErrorText (asioStatus);
        return false;
    }

    if (classStatus != ERROR_SUCCESS && classStatus != ERROR_FILE_NOT_FOUND)
    {
        error = L"Could not remove COM registration: " + lastErrorText (classStatus);
        return false;
    }

    error.clear();
    return true;
}

std::wstring modulePath()
{    HMODULE module = nullptr;

    if (! GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                  | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR> (&modulePath),
                              &module))
        return {};

    std::vector<wchar_t> buffer (32768);
    const auto length = GetModuleFileNameW (module, buffer.data(), static_cast<DWORD> (buffer.size()));

    if (length == 0)
        return {};

    return std::wstring (buffer.data(), length);
}

bool registerDriver (const std::wstring& dllPath, std::wstring& error)
{
    return registerDriverAt (dllPath, defaultRegistrationRoots(), error);
}

bool unregisterDriver (std::wstring& error)
{
    return unregisterDriverAt (defaultRegistrationRoots(), error);
}

} // namespace sinefold
