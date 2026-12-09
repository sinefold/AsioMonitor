#pragma once

#include <string>

namespace sinefold
{

std::wstring modulePath();
bool registerDriver (const std::wstring& dllPath, std::wstring& error);
bool unregisterDriver (std::wstring& error);

} // namespace sinefold
