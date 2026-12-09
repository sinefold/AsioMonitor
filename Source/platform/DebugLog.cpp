#include "platform/DebugLog.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <string>

namespace sinefold
{
namespace
{

std::wstring logPath()
{
    wchar_t localAppData[32768] = {};
    const auto length = GetEnvironmentVariableW (L"LOCALAPPDATA", localAppData,
                                                 static_cast<DWORD> (std::size (localAppData)));

    if (length == 0)
        return {};

    std::wstring directory = std::wstring (localAppData) + L"\\SineFold";
    CreateDirectoryW (directory.c_str(), nullptr);
    directory += L"\\Monitor";
    CreateDirectoryW (directory.c_str(), nullptr);
    return directory + L"\\debug.log";
}

std::mutex& logMutex()
{
    static std::mutex mutex;
    return mutex;
}

} // namespace

void debugLog (const char* format, ...)
{
    char message[1024] = {};
    va_list args;
    va_start (args, format);
    std::vsnprintf (message, sizeof (message), format, args);
    va_end (args);

    const auto path = logPath();

    if (path.empty())
        return;

    SYSTEMTIME time {};
    GetLocalTime (&time);

    std::lock_guard<std::mutex> lock (logMutex());
    std::ofstream stream (path, std::ios::app);
    stream << '[' << time.wHour << ':' << time.wMinute << ':' << time.wSecond
           << '.' << time.wMilliseconds << "] tid=" << GetCurrentThreadId()
           << ' ' << message << '\n';
}

} // namespace sinefold
