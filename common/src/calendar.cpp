#include "animelogon/calendar.h"

#include <cwchar>
#include <vector>
#include <roapi.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace animelogon {

std::wstring LunarText(const std::wstring &name, const SYSTEMTIME &local) {
    struct Apartment {
        HRESULT status = RoInitialize(RO_INIT_MULTITHREADED);
        ~Apartment() { if (SUCCEEDED(status)) RoUninitialize(); }
    };
    // WinRT activation factories are cached; keep their apartment alive across date changes.
    thread_local Apartment apartment;
    struct Fields { unsigned date = 0; std::wstring lunar, year, zodiac; };
    thread_local Fields cached;
    const unsigned date = local.wYear * 10000u + local.wMonth * 100u + local.wDay;
    if (cached.date != date) {
        cached = {date, {}, {}, {}};
        if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE) return {};
        try {
            using namespace winrt::Windows::Globalization;
            Calendar calendar{std::vector<winrt::hstring>{L"zh-CN"}, CalendarIdentifiers::ChineseLunar(),
                              ClockIdentifiers::TwentyFourHour(), L"UTC"};
            // Treat the supplied civil date as UTC so conversion cannot cross a local midnight.
            SYSTEMTIME civil = local;
            civil.wHour = civil.wMinute = civil.wSecond = civil.wMilliseconds = 0;
            FILETIME ft{};
            if (SystemTimeToFileTime(&civil, &ft)) {
                calendar.SetDateTime(winrt::clock::from_FILETIME(ft));
                const std::wstring numeric = calendar.MonthAsNumericString().c_str();
                const int month = (int)wcstol(numeric.c_str(), nullptr, 10), day = calendar.Day();
                const int year = calendar.Year() - 1; // Chinese calendar years are a 60-year cycle.
                if (month >= 1 && month <= 12 && day >= 1 && day <= 30 && year >= 0 && year < 60) {
                    const wchar_t *months[] = {L"正月",L"二月",L"三月",L"四月",L"五月",L"六月",
                                               L"七月",L"八月",L"九月",L"十月",L"冬月",L"腊月"};
                    const wchar_t *days[] = {L"初一",L"初二",L"初三",L"初四",L"初五",L"初六",L"初七",L"初八",L"初九",L"初十",
                        L"十一",L"十二",L"十三",L"十四",L"十五",L"十六",L"十七",L"十八",L"十九",L"二十",
                        L"廿一",L"廿二",L"廿三",L"廿四",L"廿五",L"廿六",L"廿七",L"廿八",L"廿九",L"三十"};
                    cached.lunar = (numeric.find(L'*') != std::wstring::npos ? L"闰" : L"") +
                                   std::wstring(months[month - 1]) + days[day - 1];
                    cached.year = std::wstring(1, L"甲乙丙丁戊己庚辛壬癸"[year % 10]) + L"子丑寅卯辰巳午未申酉戌亥"[year % 12];
                    cached.zodiac = std::wstring(1, L"鼠牛虎兔龙蛇马羊猴鸡狗猪"[year % 12]) + L"年";
                }
            }
        } catch (const winrt::hresult_error &) {
            // An unavailable calendar gives no lunar field, never a guessed date.
        }
    }
    if (name == L"lunar.date") return cached.lunar;
    if (name == L"lunar.year") return cached.year;
    if (name == L"lunar.zodiac") return cached.zodiac;
    return {};
}

}
