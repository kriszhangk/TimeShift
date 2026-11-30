#include "child_hook.h"
#include "hook_state.h"

#include "ts_common.h"
#include "ts_inject.h"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

namespace
{
typedef BOOL (WINAPI* FnCreateProcessW)(LPCWSTR, LPWSTR, LPSECURITY_ATTRIBUTES,
                                        LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID,
                                        LPCWSTR, LPSTARTUPINFOW, LPPROCESS_INFORMATION);
typedef BOOL (WINAPI* FnCreateProcessA)(LPCSTR, LPSTR, LPSECURITY_ATTRIBUTES,
                                        LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID,
                                        LPCSTR, LPSTARTUPINFOA, LPPROCESS_INFORMATION);

FnCreateProcessW g_realCreateProcessW = nullptr;
FnCreateProcessA g_realCreateProcessA = nullptr;

HMODULE g_dllSelf = nullptr;
DWORD   g_tlsSlot = TLS_OUT_OF_INDEXES;

#if defined(_WIN64)
const wchar_t* const kHookDllName = L"TimeShiftHook64.dll";
#else
const wchar_t* const kHookDllName = L"TimeShiftHook32.dll";
#endif
const wchar_t* const kHelperName = L"TimeShiftInject32.exe";
const wchar_t* const kHookDll32Name = L"TimeShiftHook32.dll";

bool InjectIntoChild(HANDLE hProcess, DWORD pid)
{
    const TsConfig& cfg = TsGetConfig();
    if ((cfg.flags & kTsFlagIncludeChildren) == 0)
        return false;

    bool target32 = false;
#if defined(_WIN64)
    if (!TsIsProcess32Bit(hProcess, &target32))
        target32 = false;
#else
    target32 = true;
#endif

    wchar_t readyName[128];
    TsMakeReadyEventName(readyName, _countof(readyName), pid);
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, readyName);
    HANDLE mapping = TsCreateConfigMapping(pid, cfg);

    bool ok = false;
    if (!target32)
    {
        std::wstring dll;
        if (TsResolveToolFile(g_dllSelf, kHookDllName, dll))
            ok = TsInjectDllIntoProcess(hProcess, dll, 8000);
        else
            TsHookLog(L"child %lu: %s not found", pid, kHookDllName);
    }
    else
    {
#if defined(_WIN64)
        std::wstring helper;
        std::wstring hook32;
        if (TsResolveToolFile(g_dllSelf, kHelperName, helper) &&
            TsResolveToolFile(g_dllSelf, kHookDll32Name, hook32))
        {
            wchar_t cmd[2048];
            swprintf_s(cmd, L"\"%s\" --pid %lu --dll \"%s\"", helper.c_str(),
                       (unsigned long)pid, hook32.c_str());

            STARTUPINFOW si = { sizeof(si) };
            PROCESS_INFORMATION pi = {};
            if (CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                               nullptr, nullptr, &si, &pi))
            {
                WaitForSingleObject(pi.hProcess, 15000);
                DWORD code = 1;
                GetExitCodeProcess(pi.hProcess, &code);
                ok = (code == 0);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
            else
            {
                TsHookLog(L"child %lu: cannot start injector helper (%lu)", pid, GetLastError());
            }
        }
        else
        {
            TsHookLog(L"child %lu: 32-bit helper or hook DLL not found", pid);
        }
#else
        std::wstring dll;
        if (TsResolveToolFile(g_dllSelf, kHookDll32Name, dll))
            ok = TsInjectDllIntoProcess(hProcess, dll, 8000);
#endif
    }

    if (ready)
    {
        if (ok)
            WaitForSingleObject(ready, 5000);
        CloseHandle(ready);
    }
    if (mapping)
        CloseHandle(mapping);

    TsHookLog(L"child %lu inject=%s", pid, ok ? L"ok" : L"failed");
    return ok;
}

BOOL WINAPI HookCreateProcessW(LPCWSTR application, LPWSTR commandLine,
                               LPSECURITY_ATTRIBUTES processAttributes,
                               LPSECURITY_ATTRIBUTES threadAttributes,
                               BOOL inheritHandles, DWORD creationFlags, LPVOID environment,
                               LPCWSTR currentDirectory, LPSTARTUPINFOW startupInfo,
                               LPPROCESS_INFORMATION processInfo)
{
    if (!g_realCreateProcessW)
        return FALSE;

    TsRecursionGuard guard("CreateProcessW");
    const TsConfig& cfg = TsGetConfig();
    const bool watchChildren = (cfg.flags & kTsFlagIncludeChildren) != 0;
    const bool busy = g_tlsSlot != TLS_OUT_OF_INDEXES && TlsGetValue(g_tlsSlot) != nullptr;

    if (!processInfo || !watchChildren || busy || !guard.ok())
        return g_realCreateProcessW(application, commandLine, processAttributes, threadAttributes,
                                    inheritHandles, creationFlags, environment, currentDirectory,
                                    startupInfo, processInfo);

    BOOL ok = g_realCreateProcessW(application, commandLine, processAttributes, threadAttributes,
                                   inheritHandles, creationFlags | CREATE_SUSPENDED, environment,
                                   currentDirectory, startupInfo, processInfo);
    if (!ok)
        return FALSE;

    if (g_tlsSlot != TLS_OUT_OF_INDEXES)
        TlsSetValue(g_tlsSlot, (LPVOID)1);
    InjectIntoChild(processInfo->hProcess, processInfo->dwProcessId);
    if (g_tlsSlot != TLS_OUT_OF_INDEXES)
        TlsSetValue(g_tlsSlot, nullptr);

    if ((creationFlags & CREATE_SUSPENDED) == 0 && processInfo->hThread)
        ResumeThread(processInfo->hThread);

    return TRUE;
}

BOOL WINAPI HookCreateProcessA(LPCSTR application, LPSTR commandLine,
                               LPSECURITY_ATTRIBUTES processAttributes,
                               LPSECURITY_ATTRIBUTES threadAttributes,
                               BOOL inheritHandles, DWORD creationFlags, LPVOID environment,
                               LPCSTR currentDirectory, LPSTARTUPINFOA startupInfo,
                               LPPROCESS_INFORMATION processInfo)
{
    if (!g_realCreateProcessA)
        return FALSE;

    TsRecursionGuard guard("CreateProcessA");
    const TsConfig& cfg = TsGetConfig();
    const bool watchChildren = (cfg.flags & kTsFlagIncludeChildren) != 0;
    const bool busy = g_tlsSlot != TLS_OUT_OF_INDEXES && TlsGetValue(g_tlsSlot) != nullptr;

    if (!processInfo || !watchChildren || busy || !guard.ok())
        return g_realCreateProcessA(application, commandLine, processAttributes, threadAttributes,
                                    inheritHandles, creationFlags, environment, currentDirectory,
                                    startupInfo, processInfo);

    BOOL ok = g_realCreateProcessA(application, commandLine, processAttributes, threadAttributes,
                                   inheritHandles, creationFlags | CREATE_SUSPENDED, environment,
                                   currentDirectory, startupInfo, processInfo);
    if (!ok)
        return FALSE;

    if (g_tlsSlot != TLS_OUT_OF_INDEXES)
        TlsSetValue(g_tlsSlot, (LPVOID)1);
    InjectIntoChild(processInfo->hProcess, processInfo->dwProcessId);
    if (g_tlsSlot != TLS_OUT_OF_INDEXES)
        TlsSetValue(g_tlsSlot, nullptr);

    if ((creationFlags & CREATE_SUSPENDED) == 0 && processInfo->hThread)
        ResumeThread(processInfo->hThread);

    return TRUE;
}

const wchar_t* const kKernelDlls[] = { L"kernelbase.dll", L"kernel32.dll", nullptr };

const TsApiTarget kTargets[] = {
    { "CreateProcessW", (void*)&HookCreateProcessW, kKernelDlls },
    { "CreateProcessA", (void*)&HookCreateProcessA, kKernelDlls },
};
} // namespace

void TsChildInit(HMODULE dllSelf)
{
    g_dllSelf = dllSelf;
    g_tlsSlot = TlsAlloc();

    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    if (k32)
    {
        g_realCreateProcessW = (FnCreateProcessW)GetProcAddress(k32, "CreateProcessW");
        g_realCreateProcessA = (FnCreateProcessA)GetProcAddress(k32, "CreateProcessA");
    }
}

const TsApiTarget* TsChildTargets(size_t* count)
{
    if (count)
        *count = _countof(kTargets);
    return kTargets;
}
