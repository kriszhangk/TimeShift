#include "ts_time.h"
#include "ts_common.h"
#include <stdio.h>
#include <cwctype>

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
    auto require = [&](bool ok, const wchar_t* name) {
        if (!ok) { wprintf(L"FAIL: %s\n", name); ++failed; }
    };
    std::wstring self, normalized;
    require(TsGetModulePath(nullptr, self) && TsNormalizeExePath(self, normalized), L"normalize existing EXE");
    std::wstring lower = normalized;
    for (auto& c : lower) c = (wchar_t)towlower(c);
    require(TsMatchesTarget(lower, L"", {normalized}), L"case-insensitive exact file");
    std::wstring parent;
    TsGetDirectoryOf(normalized, parent);
    require(!TsMatchesTarget(TsJoinPath(parent, L"other\\TimeShiftTests.exe"), parent, {normalized}),
            L"same filename elsewhere is excluded, file selection overrides directory");
    require(TsMatchesTarget(normalized, parent, {}), L"directory matching remains available");
    require(!TsNormalizeExePath(parent, normalized), L"reject directory as EXE");
    auto files = TsSplitExeList(L" \"C:\\测试目录\\a.exe\" | D:\\two words\\b.exe ");
    require(files.size() == 2 && files[0] == L"C:\\测试目录\\a.exe" &&
            files[1] == L"D:\\two words\\b.exe", L"parse multiple GUI paths");
    require(TsSplitExeList(TsJoinExeList(files)) == files, L"GUI list round trip");
    wprintf(L"Regression tests: %d failure(s)\n", failed);
    return failed ? 1 : 0;
}
