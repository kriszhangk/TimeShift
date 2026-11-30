// TimeShiftInject32 - tiny 32-bit helper used by the x64 monitor to inject the
// 32-bit hook DLL into WOW64 targets.  Arguments:
//   --pid <pid> --dll <path-to-TimeShiftHook32.dll>
// Progress is written to %TEMP%\TimeShift\inject32.log only on failure.
#include "ts_inject.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

namespace
{
void LogFailure(const wchar_t* fmt, ...)
{
    wchar_t temp[MAX_PATH + 1] = {};
    DWORD len = GetTempPathW(MAX_PATH, temp);
    if (len == 0)
        return;

    std::wstring dir = std::wstring(temp, len) + L"TimeShift";
    CreateDirectoryW(dir.c_str(), nullptr);

    std::wstring path = dir + L"\\inject32.log";

    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"ab") != 0 || !file)
        return;

    wchar_t text[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(text, _TRUNCATE, fmt, ap);
    va_end(ap);

    SYSTEMTIME now = {};
    GetLocalTime(&now);

    wchar_t line[1200];
    swprintf_s(line, L"%04u-%02u-%02u %02u:%02u:%02u [%lu] %s\r\n",
               now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
               (unsigned long)GetCurrentProcessId(), text);

    char utf8[4096];
    int bytes = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, (int)sizeof(utf8), nullptr, nullptr);
    if (bytes > 0)
        fwrite(utf8, 1, (size_t)(bytes - 1), file);
    fclose(file);
}
} // namespace

int wmain(int argc, wchar_t** argv)
{
    DWORD pid = 0;
    std::wstring dll;

    for (int i = 1; i < argc; ++i)
    {
        std::wstring arg = argv[i];
        if (arg == L"--pid" && i + 1 < argc)
            pid = (DWORD)_wtoi(argv[++i]);
        else if (arg == L"--dll" && i + 1 < argc)
            dll = argv[++i];
    }

    if (pid == 0 || dll.empty())
    {
        LogFailure(L"bad arguments");
        return 2;
    }

    TsEnablePrivilege(L"SeDebugPrivilege");

    // PROCESS_SUSPEND_RESUME is not needed here (the monitor suspends the
    // target) and is refused by some restricted/sandboxed tokens.
    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                     PROCESS_VM_OPERATION | PROCESS_VM_WRITE |
                                     PROCESS_VM_READ | SYNCHRONIZE,
                                 FALSE, pid);
    if (!process)
    {
        LogFailure(L"OpenProcess(pid=%lu) failed: %lu", (unsigned long)pid, GetLastError());
        return 3;
    }

    bool ok = TsInjectDllIntoProcess(process, dll, 10000);
    DWORD err = GetLastError();
    CloseHandle(process);

    if (!ok)
    {
        LogFailure(L"inject into pid=%lu failed: %lu (dll=%s)", (unsigned long)pid, err, dll.c_str());
        return 4;
    }
    return 0;
}
