#include "child_hook.h"
#include "hook_state.h"
#include "iat_hook.h"
#include "time_hook.h"

#include "ts_common.h"

#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <wchar.h>

namespace
{
HMODULE          g_selfModule = nullptr;
TsConfig         g_config     = {};
volatile LONG    g_stop       = 0;
HANDLE           g_logFile    = INVALID_HANDLE_VALUE;
SRWLOCK          g_logLock    = SRWLOCK_INIT;

DWORD WINAPI HookThread(LPVOID)
{
    TsConfig cfg = {};
    if (!TsReadOwnConfig(cfg) || cfg.magic != TS_MAGIC || cfg.version != TS_VERSION)
        return 0;

    g_config = cfg;
    TsHookLogOpen(cfg);
    TsHookLog(L"attach pid=%lu mode=%u target=%lld delta=%lld",
              (unsigned long)GetCurrentProcessId(), cfg.mode,
              (long long)cfg.targetUtc100ns, (long long)cfg.delta100ns);

    static TsApiTarget table[64];
    size_t total = 0;

    size_t nTime = 0, nChild = 0, nSelf = 0;
    const TsApiTarget* timeTargets  = TsTimeTargets(&nTime);
    const TsApiTarget* childTargets = TsChildTargets(&nChild);
    const TsApiTarget* selfTargets  = TsIatSelfTargets(&nSelf);

    const TsApiTarget* groups[3] = { timeTargets, childTargets, selfTargets };
    const size_t sizes[3] = { nTime, nChild, nSelf };
    for (int g = 0; g < 3; ++g)
    {
        for (size_t i = 0; i < sizes[g] && total < _countof(table); ++i)
            table[total++] = groups[g][i];
    }

    TsIatInit(g_selfModule, table, total);
    TsTimeInit();
    TsChildInit(g_selfModule);
    TsIatPatchAll();
    TsHookLog(L"hooks installed (%zu entries)", total);
    TsSignalReady();

    while (InterlockedCompareExchange(&g_stop, 0, 0) == 0)
    {
        Sleep(400);
        if (InterlockedCompareExchange(&g_stop, 0, 0) != 0)
            break;
        TsIatPatchAll();
    }
    return 0;
}
} // namespace

const TsConfig& TsGetConfig()
{
    return g_config;
}

void TsHookLogOpen(const TsConfig& cfg)
{
    if (cfg.logLevel < 2)
        return;

    wchar_t temp[MAX_PATH + 1] = {};
    DWORD len = GetTempPathW(MAX_PATH, temp);
    if (len == 0 || len > MAX_PATH)
        return;

    std::wstring dir = TsJoinPath(std::wstring(temp, len), L"TimeShift");
    CreateDirectoryW(dir.c_str(), nullptr);

    wchar_t name[64];
    swprintf_s(name, L"hook-%lu.log", (unsigned long)GetCurrentProcessId());
    std::wstring path = TsJoinPath(dir, name);

    g_logFile = CreateFileW(path.c_str(), FILE_APPEND_DATA,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

void TsHookLog(const wchar_t* fmt, ...)
{
    if (g_logFile == INVALID_HANDLE_VALUE || !fmt)
        return;

    wchar_t text[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(text, _TRUNCATE, fmt, ap);
    va_end(ap);

    // GetTickCount64 is not hooked, so this stays safe inside a time hook.
    ULONGLONG tick = GetTickCount64();

    wchar_t line[1200];
    swprintf_s(line, L"%llu.%03llu [%lu] %s\r\n",
               tick / 1000, tick % 1000,
               (unsigned long)GetCurrentProcessId(), text);

    char utf8[4096];
    int bytes = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, (int)sizeof(utf8), nullptr, nullptr);
    if (bytes <= 1)
        return;

    AcquireSRWLockExclusive(&g_logLock);
    if (g_logFile != INVALID_HANDLE_VALUE)
    {
        DWORD written = 0;
        WriteFile(g_logFile, utf8, (DWORD)(bytes - 1), &written, nullptr);
    }
    ReleaseSRWLockExclusive(&g_logLock);
}

// ------------------------------------------------------------- recursion ---

namespace
{
thread_local int  t_hookDepth = 0;
thread_local bool t_recursionReported = false;
}

TsRecursionGuard::TsRecursionGuard(const char* name) : m_ok(false)
{
    ++t_hookDepth;
    if (t_hookDepth > 6)
    {
        if (!t_recursionReported)
        {
            t_recursionReported = true;
            TsHookLog(L"recursion detected in %hs at depth %d", name, t_hookDepth);
        }
        --t_hookDepth;
        return;
    }
    m_ok = true;
}

TsRecursionGuard::~TsRecursionGuard()
{
    if (m_ok)
        --t_hookDepth;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_selfModule = (HMODULE)instance;
        DisableThreadLibraryCalls(instance);

        HANDLE thread = CreateThread(nullptr, 0, HookThread, nullptr, 0, nullptr);
        if (thread)
            CloseHandle(thread);
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        // This runs under the loader lock while other threads may still be
        // executing our hooks.  Only touch a plain atomic here: taking a lock
        // or closing handles can deadlock the whole process on exit.
        InterlockedExchange(&g_stop, 1);
    }
    return TRUE;
}
