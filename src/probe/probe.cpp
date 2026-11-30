// TimeProbe - prints the wall clock as seen through several Windows APIs.
// Used to verify that TimeShift's hooks actually take effect.
#include "ts_time.h"

#include <windows.h>
#include <time.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
FILE* g_file = nullptr;
bool  g_quiet = false;

const int64_t kEpochDiff = 116444736000000000LL;

std::wstring FormatSystemTime(const SYSTEMTIME& st)
{
    wchar_t buf[96];
    swprintf_s(buf, L"%04u-%02u-%02u %02u:%02u:%02u.%03u",
               st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
               st.wMilliseconds);
    return buf;
}

int64_t FromFileTime(const FILETIME& ft)
{
    return ((int64_t)ft.dwHighDateTime << 32) | (int64_t)ft.dwLowDateTime;
}

void Emit(const wchar_t* fmt, ...)
{
    wchar_t text[4096];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(text, _TRUNCATE, fmt, ap);
    va_end(ap);

    std::wstring line(text);
    line += L"\r\n";

    char utf8[16384];
    int bytes = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), utf8,
                                    (int)sizeof(utf8), nullptr, nullptr);
    if (bytes <= 0)
        return;

    if (!g_quiet)
    {
        fwrite(utf8, 1, (size_t)bytes, stdout);
        fflush(stdout);
    }
    if (g_file)
    {
        fwrite(utf8, 1, (size_t)bytes, g_file);
        fflush(g_file);
    }
}

using FnNtQuerySystemTime = LONG(NTAPI*)(PLARGE_INTEGER);

void ProbeOnce(int sample)
{
    SYSTEMTIME local = {};
    SYSTEMTIME utc = {};
    GetLocalTime(&local);
    GetSystemTime(&utc);

    FILETIME asFile = {};
    GetSystemTimeAsFileTime(&asFile);

    FILETIME precise = {};
    using FnPrecise = void(WINAPI*)(LPFILETIME);
    HMODULE kb = GetModuleHandleW(L"kernelbase.dll");
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    FnPrecise fnPrecise = nullptr;
    if (kb)
        fnPrecise = (FnPrecise)GetProcAddress(kb, "GetSystemTimePreciseAsFileTime");
    if (!fnPrecise && k32)
        fnPrecise = (FnPrecise)GetProcAddress(k32, "GetSystemTimePreciseAsFileTime");
    if (fnPrecise)
        fnPrecise(&precise);

    LARGE_INTEGER ntTime = {};
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    FnNtQuerySystemTime fnNt = ntdll ? (FnNtQuerySystemTime)GetProcAddress(ntdll, "NtQuerySystemTime")
                                     : nullptr;
    if (fnNt)
        fnNt(&ntTime);

    time_t t = time(nullptr);
    __time64_t t64 = _time64(nullptr);
    auto chronoNow = std::chrono::system_clock::now();
    auto chronoNs = std::chrono::duration_cast<std::chrono::nanoseconds>(chronoNow.time_since_epoch());
    int64_t chronoUtc = chronoNs.count() / 100 + kEpochDiff;

    Emit(L"--- sample %d ---", sample);
    Emit(L"  GetLocalTime              : %s", FormatSystemTime(local).c_str());
    Emit(L"  GetSystemTime (UTC)       : %s", FormatSystemTime(utc).c_str());
    Emit(L"  GetSystemTimeAsFileTime   : %s", TsFormatUtc(FromFileTime(asFile), 7).c_str());
    Emit(L"  GetSystemTimePrecise      : %s", TsFormatUtc(FromFileTime(precise), 7).c_str());
    Emit(L"  NtQuerySystemTime         : %s", TsFormatUtc(ntTime.QuadPart, 7).c_str());
    Emit(L"  time()                    : %s", TsFormatUtc((int64_t)t * 10000000LL + kEpochDiff, 0).c_str());
    Emit(L"  _time64()                 : %s", TsFormatUtc((int64_t)t64 * 10000000LL + kEpochDiff, 0).c_str());
    Emit(L"  std::chrono::system_clock : %s", TsFormatUtc(chronoUtc, 7).c_str());

    // Cross-check: local == UTC converted to local time?  Compare at second
    // granularity, the two samples are taken a few milliseconds apart.
    int64_t utcFromFile = FromFileTime(asFile);
    SYSTEMTIME expectedLocal = {};
    std::wstring localExpected;
    if (TsUtcToLocalSystemTime(utcFromFile, expectedLocal))
        localExpected = FormatSystemTime(expectedLocal);
    else
        localExpected = L"<n/a>";

    std::wstring localActual = FormatSystemTime(local);
    const bool localOk = expectedLocal.wYear == local.wYear &&
                         expectedLocal.wMonth == local.wMonth &&
                         expectedLocal.wDay == local.wDay &&
                         expectedLocal.wHour == local.wHour &&
                         expectedLocal.wMinute == local.wMinute &&
                         expectedLocal.wSecond == local.wSecond;

    long long epoch = (long long)TsUtc100nsToUnixSeconds(FromFileTime(asFile));
    Emit(L"  RESULT local=%s utc=%s epoch=%lld local_check=%s",
         TsFormatLocal(utcFromFile, 3).c_str(), TsFormatUtcIso(utcFromFile).c_str(),
         epoch, localOk ? L"OK" : L"MISMATCH");
    Emit(L"  local expected=%s actual=%s", localExpected.c_str(), localActual.c_str());
    Emit(L"");
}

bool ReadTextFile(const std::wstring& path, std::wstring& out)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;

    DWORD size = GetFileSize(file, nullptr);
    if (size == INVALID_FILE_SIZE || size == 0)
    {
        CloseHandle(file);
        return false;
    }

    std::string bytes(size, '\0');
    DWORD read = 0;
    BOOL ok = ReadFile(file, &bytes[0], size, &read, nullptr);
    CloseHandle(file);
    if (!ok)
        return false;
    bytes.resize(read);

    int chars = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
    if (chars <= 0)
        return false;
    out.resize((size_t)chars);
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), &out[0], chars);
    return true;
}

bool SpawnChild(const std::wstring& childExe)
{
    wchar_t self[32768] = {};
    if (GetModuleFileNameW(nullptr, self, (DWORD)_countof(self)) == 0)
        return false;

    // Keep the child's output next to the probe: %TEMP% is not always writable
    // for sandboxed processes.
    wchar_t outPath[1024];
    swprintf_s(outPath, L"%s.child.txt", self);
    DeleteFileW(outPath);

    wchar_t command[4096];
    swprintf_s(command, L"\"%s\" --quiet --out \"%s\"",
               childExe.empty() ? self : childExe.c_str(), outPath);

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &si, &pi))
    {
        Emit(L"[child] CreateProcess failed: %lu", GetLastError());
        return false;
    }

    WaitForSingleObject(pi.hProcess, 30000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    std::wstring text;
    bool ok = ReadTextFile(outPath, text);
    if (!ok)
    {
        Emit(L"[child] no output file produced");
        return false;
    }

    Emit(L"[child] pid=%lu output:", (unsigned long)pi.dwProcessId);
    size_t pos = 0;
    while (pos < text.size())
    {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? text.size() : nl + 1;
        while (!line.empty() && (line.back() == L'\r' || line.back() == L'\n'))
            line.pop_back();
        if (!line.empty())
            Emit(L"  | %s", line.c_str());
    }
    DeleteFileW(outPath);
    return true;
}
} // namespace

int wmain(int argc, wchar_t** argv)
{
    SetConsoleOutputCP(CP_UTF8);

    int loops = 1;
    int sleepMs = 0;
    int delayMs = 0;
    bool spawnChild = false;
    std::wstring childExe;
    std::wstring outPath;

    for (int i = 1; i < argc; ++i)
    {
        std::wstring arg = argv[i];
        if (arg == L"--loop" && i + 1 < argc)
            loops = _wtoi(argv[++i]);
        else if (arg == L"--sleep" && i + 1 < argc)
            sleepMs = _wtoi(argv[++i]);
        else if (arg == L"--delay" && i + 1 < argc)
            delayMs = _wtoi(argv[++i]);
        else if (arg == L"--spawn-child")
            spawnChild = true;
        else if (arg == L"--child-exe" && i + 1 < argc)
            childExe = argv[++i];
        else if (arg == L"--out" && i + 1 < argc)
            outPath = argv[++i];
        else if (arg == L"--quiet")
            g_quiet = true;
        else
        {
            Emit(L"unknown argument: %s", arg.c_str());
            return 2;
        }
    }

    if (!outPath.empty())
    {
        if (_wfopen_s(&g_file, outPath.c_str(), L"wb") != 0)
            g_file = nullptr;
    }

    if (delayMs > 0)
        Sleep((DWORD)delayMs);

    Emit(L"TimeProbe %s pid=%lu", sizeof(void*) == 8 ? L"x64" : L"x86",
         (unsigned long)GetCurrentProcessId());

    for (int i = 0; i < loops; ++i)
    {
        ProbeOnce(i);
        if (i + 1 < loops && sleepMs > 0)
            Sleep((DWORD)sleepMs);
    }

    if (spawnChild)
        SpawnChild(childExe);

    if (g_file)
        fclose(g_file);
    return 0;
}
