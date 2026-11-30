#include "ts_time.h"
#include <stdio.h>

int wmain()
{
    int failed = 0;
    auto check = [&](const wchar_t* input, const wchar_t* expected) {
        int64_t value = -1;
        std::wstring error;
        bool ok = TsParseTargetTime(input, &value, &error);
        bool pass = expected ? (ok && TsFormatUtc(value) == expected) : !ok;
        if (!pass) { wprintf(L"FAIL: %s (%s)\n", input, error.c_str()); ++failed; }
    };
    check(L"2020-05-01 12:00:00Z", L"2020-05-01 12:00:00.000");
    check(L"2020-05-01T12:00:00 UTC", L"2020-05-01 12:00:00.000");
    check(L"2020-05-01 12:34Z", L"2020-05-01 12:34:00.000");
    check(L"2020-02-29Z", L"2020-02-29 00:00:00.000");
    check(L" 2020-05-01 12:00:00.1z ", L"2020-05-01 12:00:00.100");
    check(L"2020-05-01 12:00:00.12Z", L"2020-05-01 12:00:00.120");
    check(L"2020-05-01 12:00:00.123Z", L"2020-05-01 12:00:00.123");
    check(L"1601-01-01Z", L"1601-01-01 00:00:00.000");
    for (const wchar_t* input : {
        L"", L"garbage", L"2019-02-29Z", L"2020-02-30Z", L"2020-04-31Z",
        L"2020-13-01Z", L"2020-01-00Z", L"2020-01-01 24:00Z",
        L"2020-01-01 12:60Z", L"2020-01-01 12:00:60Z",
        L"2020-01-01 junk", L"2020-01-01 12", L"2020-01-01 12:",
        L"2020-01-01 12:00:00.1234Z", L"2020-01-01 12:00:00.Z",
        L"2020-01-01 12:00:00 trailing", L"1600-01-01Z", L"99999-01-01Z" })
        check(input, nullptr);
    wprintf(L"Time parsing: %d failure(s)\n", failed);
    return failed ? 1 : 0;
}
