#pragma once
#include "animelogon/settings.h"
#include "json.h"
namespace app::maintenance {
std::wstring ConfigJson(const animelogon::Settings &settings);
bool ParseConfig(const std::wstring &json, animelogon::Settings *settings);
bool SaveText(const std::wstring &path,const std::wstring &text);
std::wstring Backup(const animelogon::Settings &settings);
std::wstring BackupDir();
std::wstring Diagnostics(const animelogon::Settings &settings);
}
