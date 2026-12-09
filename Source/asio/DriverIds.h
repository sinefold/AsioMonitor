#pragma once

#include <windows.h>

namespace sinefold
{

// Registered COM class and ASIO driver identity. Keep these values stable:
// existing installations refer to them.
inline constexpr GUID kDriverClsid =
    { 0xa3e7b2c4, 0x5d19, 0x4f8a, { 0x9c, 0x61, 0x2e, 0x4b, 0x7d, 0x0f, 0x8a, 0x35 } };

inline constexpr wchar_t kDriverName[] = L"SineFold Monitor";
inline constexpr wchar_t kDriverDescription[] = L"SineFold Monitor";
inline constexpr wchar_t kDriverDllName[] = L"SineFoldMonitorAsio.dll";

} // namespace sinefold
