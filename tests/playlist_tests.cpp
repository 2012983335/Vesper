#include "check.h"
#include "animelogon/playlist.h"
#include "animelogon/settings.h"
#include "animelogon/text.h"
#include "animelogon/secure.h"
#include "animelogon/paths.h"
#include "maintenance.h"
#include "json.h"
using namespace animelogon;
namespace {
const std::wstring A=L"aaaaaaaaaaaaaaaa", B=L"bbbbbbbbbbbbbbbb", C=L"cccccccccccccccc";
Playlist Sample(){Playlist p;p.name=L"测试播放列表";p.items={{A,360,62,0},{B,720,65,1},{C,960,127,2},{L"default",1200,127,3}};return p;}
SYSTEMTIME Time(int hour,int minute=0,int day=1){SYSTEMTIME t{};t.wYear=2026;t.wMonth=11;t.wDay=30;t.wDayOfWeek=(WORD)day;t.wHour=(WORD)hour;t.wMinute=(WORD)minute;return t;}
}
TEST(PlaylistRulesRespectBoundariesAndBeijingPeriods){
 auto p=Sample();playlist::State s; s.since=1000;
 p.mode=L"daylight";
 CHECK(playlist::Choose(p,Time(5,59),1000,0,&s)==L"default");
 CHECK(playlist::Choose(p,Time(6),1000,0,&s)==A);
 CHECK(playlist::Choose(p,Time(11,59),1000,0,&s)==A);
 CHECK(playlist::Choose(p,Time(12),1000,0,&s)==B);
 CHECK(playlist::Choose(p,Time(16),1000,0,&s)==C);
 CHECK(playlist::Choose(p,Time(20),1000,0,&s)==L"default");
 p.mode=L"time";
 CHECK(playlist::Choose(p,Time(0),1000,0,&s)==L"default");
 CHECK(playlist::Choose(p,Time(6),1000,0,&s)==A);
 CHECK(playlist::Choose(p,Time(19,59),1000,0,&s)==C);
 p.items.resize(2);p.mode=L"week";
 CHECK(playlist::Choose(p,Time(10,0,1),1000,0,&s)==A);
 CHECK(playlist::Choose(p,Time(10,0,5),1000,0,&s)==A);
 CHECK(playlist::Choose(p,Time(10,0,6),1000,0,&s)==B);
 CHECK(playlist::Choose(p,Time(10,0,0),1000,0,&s)==B);
 p.mode=L"interval";p.minutes=60;
 CHECK(playlist::Choose(p,Time(10),1000,0,&s)==A);
 CHECK(playlist::Choose(p,Time(10),4599,0,&s)==A);
 CHECK(playlist::Choose(p,Time(10),4600,0,&s)==B);
 CHECK(playlist::Choose(p,Time(10),8200,0,&s)==A);
}
TEST(PlaylistLockOrderAndRandomAvoidImmediateRepeats){
 auto p=Sample();p.items.resize(2);playlist::State s;
 CHECK(playlist::Choose(p,Time(0),1000,0,&s)==A);
 CHECK(playlist::Choose(p,Time(0),1000,0,&s)==B);
 CHECK(playlist::Choose(p,Time(0),1000,0,&s)==A);
 p.mode=L"lock-random";
 CHECK(playlist::Choose(p,Time(0),1000,123,&s)==B);
 CHECK(playlist::Choose(p,Time(0),1000,123,&s)==A);
 p.items.resize(1);CHECK(playlist::Choose(p,Time(0),1000,0,&s)==A);
 p.items.clear();CHECK(playlist::Choose(p,Time(0),1000,0,&s).empty());
}
TEST(PlaylistAndJsonConfigurationRoundTripAndRejectInvalidInput){
 Settings original;original.playlists[A]=Sample();original.activePlaylist=A;original.autoUpdates=false;
 original.themeOverrides[A].instances[L"clock"].values[L"color"]=L"#FFCC00";
 const auto text=SerializeSettings(original);std::vector<std::wstring> problems;const auto parsed=ParseSettings(text,&problems);
 CHECK(problems.empty());CHECK(parsed.activePlaylist==A&&parsed.playlists.at(A).items.size()==4&&!parsed.autoUpdates);
 CHECK(SerializeSettings(parsed)==text);
 const auto json=app::maintenance::ConfigJson(original);Settings restored;
 CHECK(app::maintenance::ParseConfig(json,&restored));CHECK(SerializeSettings(restored)==text);
 CHECK(!app::maintenance::ParseConfig(L"{}",&restored));
 CHECK(!app::maintenance::ParseConfig(L"{\"app\":\"Vesper\",\"format\":99,\"settings\":{}}",&restored));
 CHECK(!app::maintenance::ParseConfig(L"{\"app\":\"Vesper\",\"format\":1,\"settings\":{\"theme\":\"default\",\"tray\":\"invalid\"}}",&restored));
 auto bad=Sample();bad.minutes=0;CHECK(!playlist::Valid(bad));bad=Sample();bad.name=L"a\nb";CHECK(!playlist::Valid(bad));
 json::Value diagnostics;CHECK(json::Parse(app::maintenance::Diagnostics(original),&diagnostics));CHECK(diagnostics[L"logs"].IsObject()&&diagnostics[L"configuration"][L"settings"].IsObject());
 CHECK(!diagnostics[L"windowsBuild"].Str().empty());
}

TEST(CrashHandlerWritesExceptionRecordWithoutErrorDialog){
 wchar_t dir[32768]{},exe[32768]{};GetTempPathW((DWORD)std::size(dir),dir);GetModuleFileNameW(nullptr,exe,(DWORD)std::size(exe));
 const std::wstring path=std::wstring(dir)+L"Vesper-crash-probe-"+RandomHex(6)+L".log";
 std::wstring cmd=L"\""+std::wstring(exe)+L"\" --crash-probe \""+path+L"\"";
 STARTUPINFOW start{sizeof(start)};PROCESS_INFORMATION child{};
 const bool made=CreateProcessW(exe,cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&start,&child)!=FALSE;CHECK(made);if(!made)return;
 CloseHandle(child.hThread);const auto done=WaitForSingleObject(child.hProcess,10000);CHECK(done==WAIT_OBJECT_0);if(done!=WAIT_OBJECT_0)TerminateProcess(child.hProcess,1);
 DWORD code=0;GetExitCodeProcess(child.hProcess,&code);CloseHandle(child.hProcess);CHECK(code==0xE0000099);
 std::vector<uint8_t> bytes;CHECK(secure::ReadFileBytes(path,&bytes,8192));const std::string text(bytes.begin(),bytes.end());CHECK(text.find("CRASH: exception=0xE0000099")!=text.npos);DeleteFileW(path.c_str());
}

TEST(ConfigurationBackupUsesASeparateJsonFileAndRestoresItsValues){
 const auto oldRoot=paths::Sandbox();wchar_t temp[32768]{};GetTempPathW((DWORD)std::size(temp),temp);
 const std::wstring root=std::wstring(temp)+L"Vesper-backup-test-"+RandomHex(6), sep(1,(wchar_t)92);
 paths::UseSandbox(root);Settings original;original.playlists[A]=Sample();original.activePlaylist=A;
 const auto file=app::maintenance::Backup(original);const auto userDir=paths::UserDataDir(), backupDir=app::maintenance::BackupDir();
 CHECK(!file.empty());CHECK(file.rfind(userDir+sep+L"Backups"+sep,0)==0);
 std::vector<uint8_t> bytes;CHECK(secure::ReadFileBytes(file,&bytes,1024*1024));Settings restored;
 CHECK(app::maintenance::ParseConfig(FromUtf8(std::string_view((const char*)bytes.data(),bytes.size())),&restored));
 CHECK(restored.activePlaylist==A&&restored.playlists.at(A).name==original.playlists.at(A).name);
 DeleteFileW(file.c_str());RemoveDirectoryW(backupDir.c_str());RemoveDirectoryW(userDir.c_str());RemoveDirectoryW((root+sep+L"LocalAppData").c_str());RemoveDirectoryW(root.c_str());paths::UseSandbox(oldRoot);
}
