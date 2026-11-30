#include "ts_time.h"

#include <wchar.h>
#include <stdio.h>
#include <regex>

namespace
{
const int64_t kSecondsFrom1601To1970 = 11644473600LL;

std::wstring Trim(const std::wstring& s)
{
    size_t b = s.find_first_not_of(L" \t\r\n");
    if (b == std::wstring::npos)
        return std::wstring();
    size_t e = s.find_last_not_of(L" \t\r\n");
    return s.substr(b, e - b + 1);
}

bool EndsWithNoCase(const std::wstring& s, const wchar_t* suffix)
{
    size_t n = wcslen(suffix);
    if (s.size() < n)
        return false;
    return _wcsicmp(s.c_str() + (s.size() - n), suffix) == 0;
}

int64_t Make100ns(const FILETIME& ft)
{
    return ((int64_t)ft.dwHighDateTime << 32) | (int64_t)ft.dwLowDateTime;
}

FILETIME From100ns(int64_t v)
{
    FILETIME ft;
    ft.dwLowDateTime  = (DWORD)((uint64_t)v & 0xFFFFFFFFull);
    ft.dwHighDateTime = (DWORD)((uint64_t)v >> 32);
    return ft;
}

bool Utc100nsToSystemTime(int64_t v, SYSTEMTIME& st)
{
    FILETIME ft = From100ns(v);
    return FileTimeToSystemTime(&ft, &st) != FALSE;
}

std::wstring FormatParts(const SYSTEMTIME& st, int64_t fraction100ns, int fracDigits)
{
    wchar_t buf[96];
    int n = swprintf_s(buf, L"%04u-%02u-%02u %02u:%02u:%02u",
                       st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    if (n < 0)
        return L"<invalid>";
    std::wstring out(buf, (size_t)n);

    if (fracDigits < 0)
        fracDigits = 0;
    if (fracDigits > 7)
        fracDigits = 7;
    if (fracDigits > 0)
    {
        wchar_t frac[16];
        swprintf_s(frac, L"%07lld", (long long)(fraction100ns % 10000000LL));
        out.push_back(L'.');
        out.append(frac, (size_t)fracDigits);
    }
    return out;
}

bool LocalizeSystemTime(const SYSTEMTIME& utc, SYSTEMTIME& local)
{
    DYNAMIC_TIME_ZONE_INFORMATION dtz = {};
    if (GetDynamicTimeZoneInformation(&dtz) != TIME_ZONE_ID_INVALID &&
        SystemTimeToTzSpecificLocalTimeEx(&dtz, &utc, &local))
        return true;
    if (SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
        return true;
    local = utc;
    return false;
}
} // namespace

bool TsParseTargetTime(const std::wstring& text, int64_t* utc100ns, std::wstring* error)
{
    if (!utc100ns)
        return false;

    std::wstring s = Trim(text);
    bool isUtc = false;

    if (!s.empty() && (s.back() == L'Z' || s.back() == L'z'))
    {
        isUtc = true;
        s.pop_back();
        s = Trim(s);
    }
    else if (EndsWithNoCase(s, L" UTC"))
    {
        isUtc = true;
        s = Trim(s.substr(0, s.size() - 4));
    }
    else if (EndsWithNoCase(s, L" LOCAL"))
    {
        s = Trim(s.substr(0, s.size() - 6));
    }

    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0, millis = 0;
    // Match the complete input: scanf accepted trailing garbage and partial times.
    static const std::wregex pattern(
        LR"(^([0-9]{4,5})-([0-9]{2})-([0-9]{2})(?:[ T]([0-9]{2}):([0-9]{2})(?::([0-9]{2})(?:\.([0-9]{1,3}))?)?)?$)");
    std::wsmatch match;
    if (!std::regex_match(s, match, pattern))
    {
        if (error)
            *error = L"时间格式不正确，应为 \"YYYY-MM-DD HH:MM:SS\"，例如 2020-01-01 10:00:00";
        return false;
    }
    year = std::stoi(match[1]);
    month = std::stoi(match[2]);
    day = std::stoi(match[3]);
    if (match[4].matched) hour = std::stoi(match[4]);
    if (match[5].matched) minute = std::stoi(match[5]);
    if (match[6].matched) second = std::stoi(match[6]);
    if (match[7].matched)
    {
        std::wstring fraction = match[7];
        fraction.append(3 - fraction.size(), L'0');
        millis = std::stoi(fraction);
    }

    if (year < 1601 || year > 30827 || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59 ||
        millis < 0 || millis > 999)
    {
        if (error)
            *error = L"时间数值超出范围";
        return false;
    }

    SYSTEMTIME st = {};
    st.wYear         = (WORD)year;
    st.wMonth        = (WORD)month;
    st.wDay          = (WORD)day;
    st.wHour         = (WORD)hour;
    st.wMinute       = (WORD)minute;
    st.wSecond       = (WORD)second;
    st.wMilliseconds = (WORD)millis;

    FILETIME validated = {};
    if (!SystemTimeToFileTime(&st, &validated))
    {
        if (error) *error = L"该日期无效";
        return false;
    }

    SYSTEMTIME utc = st;
    if (!isUtc)
    {
        DYNAMIC_TIME_ZONE_INFORMATION dtz = {};
        if (GetDynamicTimeZoneInformation(&dtz) == TIME_ZONE_ID_INVALID)
        {
            if (error)
                *error = L"读取本机时区失败";
            return false;
        }
        if (!TzSpecificLocalTimeToSystemTimeEx(&dtz, &st, &utc))
        {
            if (error)
                *error = L"该本地时间无法转换成 UTC（可能落在夏令时空档里）";
            return false;
        }
    }

    FILETIME ft = {};
    if (!SystemTimeToFileTime(&utc, &ft))
    {
        if (error)
            *error = L"该日期无效";
        return false;
    }

    *utc100ns = Make100ns(ft);
    return true;
}

bool TsLocalSystemTimeToUtc(const SYSTEMTIME& local, SYSTEMTIME& utc, std::wstring* error)
{
    DYNAMIC_TIME_ZONE_INFORMATION dtz = {};
    if (GetDynamicTimeZoneInformation(&dtz) == TIME_ZONE_ID_INVALID)
    {
        if (error)
            *error = L"读取本机时区失败";
        return false;
    }
    if (!TzSpecificLocalTimeToSystemTimeEx(&dtz, &local, &utc))
    {
        if (error)
            *error = L"该时间无法转换为 UTC（可能落在夏令时空档里）";
        return false;
    }
    return true;
}

bool TsLocalSystemTimeToUtc100ns(const SYSTEMTIME& local, int64_t* utc100ns, std::wstring* error)
{
    if (!utc100ns)
        return false;

    SYSTEMTIME utc = {};
    if (!TsLocalSystemTimeToUtc(local, utc, error))
        return false;

    FILETIME ft = {};
    if (!SystemTimeToFileTime(&utc, &ft))
    {
        if (error)
            *error = L"该日期无效";
        return false;
    }
    *utc100ns = Make100ns(ft);
    return true;
}

std::wstring TsFormatUtc(int64_t utc100ns, int fracDigits)
{
    SYSTEMTIME st = {};
    if (!Utc100nsToSystemTime(utc100ns, st))
        return L"<invalid>";
    return FormatParts(st, utc100ns, fracDigits);
}

bool TsUtcToLocalSystemTime(int64_t utc100ns, SYSTEMTIME& out)
{
    SYSTEMTIME utc = {};
    if (!Utc100nsToSystemTime(utc100ns, utc))
        return false;
    LocalizeSystemTime(utc, out);
    return true;
}

std::wstring TsFormatLocal(int64_t utc100ns, int fracDigits)
{
    SYSTEMTIME utc = {};
    if (!Utc100nsToSystemTime(utc100ns, utc))
        return L"<invalid>";

    SYSTEMTIME local = {};
    LocalizeSystemTime(utc, local);
    return FormatParts(local, utc100ns, fracDigits);
}

std::wstring TsFormatUtcIso(int64_t utc100ns)
{
    SYSTEMTIME st = {};
    if (!Utc100nsToSystemTime(utc100ns, st))
        return L"invalid";
    wchar_t buf[64];
    int n = swprintf_s(buf, L"%04u-%02u-%02uT%02u:%02u:%02u",
                       st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return std::wstring(buf, (size_t)(n < 0 ? 0 : n));
}

int64_t TsNowUtc100ns()
{
    FILETIME ft = {};

    using FnFileTime = void (WINAPI*)(LPFILETIME);
    // API availability is fixed for the process lifetime; avoid resolving it
    // on every timestamp and GUI clock refresh.
    static const FnFileTime fn = []() -> FnFileTime {
        HMODULE kb = GetModuleHandleW(L"kernelbase.dll");
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        FnFileTime precise = kb ? (FnFileTime)GetProcAddress(kb, "GetSystemTimePreciseAsFileTime") : nullptr;
        if (!precise && k32)
            precise = (FnFileTime)GetProcAddress(k32, "GetSystemTimePreciseAsFileTime");
        return precise;
    }();

    if (fn)
        fn(&ft);
    else
        GetSystemTimeAsFileTime(&ft);

    return Make100ns(ft);
}

int64_t TsUtc100nsToUnixSeconds(int64_t utc100ns)
{
    return utc100ns / 10000000LL - kSecondsFrom1601To1970;
}
