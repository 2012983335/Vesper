#pragma once

#include <windows.h>
#include <string>

namespace animelogon {
// Traditional Chinese calendar fields, calculated offline by Windows.
std::wstring LunarText(const std::wstring &name, const SYSTEMTIME &local);
}
