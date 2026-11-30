#pragma once
#include "animelogon/settings.h"
#include <windows.h>
namespace animelogon::playlist {
bool Valid(const Playlist &p);
bool Read(std::wstring_view key, std::wstring_view value, Settings *settings);
std::wstring Write(const Settings &settings);
struct State { std::wstring id, mode, theme; long long index = -1, since = 0; };
// All calendar rules use Beijing time. now is UTC seconds since 1601; random is supplied by the caller.
std::wstring Choose(const Playlist &p, const SYSTEMTIME &beijing, long long now, unsigned random, State *state);
std::wstring LastSelection(const Settings &settings);
std::wstring NextLock(const Settings &settings);
}
