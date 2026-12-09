#pragma once

#include <windows.h>

#include <string>

namespace sinefold
{

// Registry roots used by registration. Tests point these at a temporary HKCU
// tree so the real COM and ASIO registrations are never touched.
struct RegistrationRoots
{
    HKEY asioRoot = HKEY_LOCAL_MACHINE;
    std::wstring asioKeyPath;
    HKEY classRoot = HKEY_CLASSES_ROOT;
    std::wstring classKeyPath;
};

std::wstring driverClsidString();
RegistrationRoots defaultRegistrationRoots();

std::wstring modulePath();
bool registerDriver (const std::wstring& dllPath, std::wstring& error);
bool unregisterDriver (std::wstring& error);
bool registerDriverAt (const std::wstring& dllPath, const RegistrationRoots& roots, std::wstring& error);
bool unregisterDriverAt (const RegistrationRoots& roots, std::wstring& error);

} // namespace sinefold
