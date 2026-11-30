#include "ts_inject.h"

#include <stdio.h>
#include <vector>

#pragma comment(lib, "advapi32.lib")

bool TsEnablePrivilege(const wchar_t* name)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return false;

    LUID luid = {};
    if (!LookupPrivilegeValueW(nullptr, name, &luid))
    {
        CloseHandle(token);
        return false;
    }

    TOKEN_PRIVILEGES tp = {};
    tp.PrivilegeCount           = 1;
    tp.Privileges[0].Luid       = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    SetLastError(ERROR_SUCCESS);
    BOOL ok = AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), nullptr, nullptr);
    DWORD err = GetLastError();
    CloseHandle(token);
    return ok && err == ERROR_SUCCESS;
}

bool TsIsProcess32Bit(HANDLE hProcess, bool* is32)
{
    if (!is32)
        return false;

    using FnIsWow64Process2 = BOOL (WINAPI*)(HANDLE, USHORT*, USHORT*);
    static FnIsWow64Process2 pIsWow64Process2 = []() -> FnIsWow64Process2 {
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        return k32 ? (FnIsWow64Process2)GetProcAddress(k32, "IsWow64Process2") : nullptr;
    }();

    if (pIsWow64Process2)
    {
        USHORT processMachine = 0;
        USHORT nativeMachine  = 0;
        if (pIsWow64Process2(hProcess, &processMachine, &nativeMachine))
        {
            // processMachine == IMAGE_FILE_MACHINE_UNKNOWN means "native" (same
            // bitness as the OS).
            *is32 = processMachine != IMAGE_FILE_MACHINE_UNKNOWN;
            return true;
        }
    }

    BOOL wow64 = FALSE;
    if (!IsWow64Process(hProcess, &wow64))
        return false;
    *is32 = wow64 != FALSE;
    return true;
}

bool TsInjectDllIntoProcess(HANDLE hProcess, const std::wstring& dllPath, DWORD timeoutMs)
{
    if (!hProcess || dllPath.empty())
        return false;

    const size_t bytes = (dllPath.size() + 1) * sizeof(wchar_t);

    void* remote = VirtualAllocEx(hProcess, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote)
        return false;

    bool ok = false;
    if (WriteProcessMemory(hProcess, remote, dllPath.c_str(), bytes, nullptr))
    {
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        auto pLoadLibraryW = k32 ? (LPTHREAD_START_ROUTINE)GetProcAddress(k32, "LoadLibraryW") : nullptr;
        if (pLoadLibraryW)
        {
            HANDLE thread = CreateRemoteThread(hProcess, nullptr, 0, pLoadLibraryW, remote, 0, nullptr);
            if (thread)
            {
                DWORD wait = WaitForSingleObject(thread, timeoutMs);
                if (wait == WAIT_OBJECT_0)
                {
                    DWORD exitCode = 0;
                    if (GetExitCodeThread(thread, &exitCode))
                        ok = exitCode != 0;   // HMODULE of the loaded DLL (low 32 bits)
                }
                CloseHandle(thread);
            }
        }
    }

    VirtualFreeEx(hProcess, remote, 0, MEM_RELEASE);
    return ok;
}

std::wstring TsFormatError(DWORD code)
{
    wchar_t* buffer = nullptr;
    DWORD len = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                   FORMAT_MESSAGE_IGNORE_INSERTS,
                               nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                               (LPWSTR)&buffer, 0, nullptr);
    std::wstring out;
    if (len && buffer)
    {
        out.assign(buffer, len);
        while (!out.empty() && (out.back() == L'\r' || out.back() == L'\n' || out.back() == L' '))
            out.pop_back();
        LocalFree(buffer);
    }
    if (out.empty())
    {
        wchar_t buf[64];
        swprintf_s(buf, L"错误码 %lu", (unsigned long)code);
        out = buf;
    }
    return out;
}
