#include "time_hook.h"
#include "hook_state.h"

#include <stdlib.h>
#include <time.h>
#include <wchar.h>

namespace
{
typedef void (WINAPI* FnFileTime)(LPFILETIME);
typedef void (WINAPI* FnSystemTime)(LPSYSTEMTIME);
typedef BOOL (WINAPI* FnGetAdj)(PDWORD, PDWORD, PBOOL);
typedef BOOL (WINAPI* FnGetAdjPrecise)(PDWORD64, PDWORD64, PBOOL);
typedef LONG (NTAPI* FnNtQuerySystemTime)(PLARGE_INTEGER);

const int64_t kSecondsFrom1601To1970 = 11644473600LL;

TsMode   g_mode   = kTsModeOffset;
LONGLONG g_target = 0;
LONGLONG g_delta  = 0;

FnFileTime          g_realPrecise       = nullptr;
FnFileTime          g_realAsFileTime    = nullptr;
FnSystemTime        g_realGetLocalTime  = nullptr;
FnSystemTime        g_realGetSystemTime = nullptr;
FnGetAdj            g_realGetAdj        = nullptr;
FnGetAdjPrecise     g_realGetAdjPrecise = nullptr;
FnNtQuerySystemTime g_realNtQuery       = nullptr;

inline LONGLONG MakeLL(const FILETIME& ft)
{
    return ((LONGLONG)ft.dwHighDateTime << 32) | (LONGLONG)ft.dwLowDateTime;
}

inline FILETIME FromLL(LONGLONG v)
{
    FILETIME ft;
    ft.dwLowDateTime  = (DWORD)((uint64_t)v & 0xFFFFFFFFull);
    ft.dwHighDateTime = (DWORD)((uint64_t)v >> 32);
    return ft;
}

LONGLONG RealNow100ns()
{
    if (g_realPrecise)
    {
        FILETIME ft = {};
        g_realPrecise(&ft);
        return MakeLL(ft);
    }
    if (g_realAsFileTime)
    {
        FILETIME ft = {};
        g_realAsFileTime(&ft);
        return MakeLL(ft);
    }
    FILETIME ft = {};
    GetSystemTimeAsFileTime(&ft);
    return MakeLL(ft);
}

LONGLONG FakeNow100ns()
{
    if (g_mode == kTsModeFreeze)
        return g_target;
    return RealNow100ns() + g_delta;
}

time_t FakeEpochSeconds()
{
    return (time_t)(FakeNow100ns() / 10000000LL - kSecondsFrom1601To1970);
}

time_t RealEpochSeconds()
{
    return (time_t)(RealNow100ns() / 10000000LL - kSecondsFrom1601To1970);
}

bool UtcToLocal(const SYSTEMTIME& utc, SYSTEMTIME* local)
{
    DYNAMIC_TIME_ZONE_INFORMATION dtz = {};
    if (GetDynamicTimeZoneInformation(&dtz) != TIME_ZONE_ID_INVALID &&
        SystemTimeToTzSpecificLocalTimeEx(&dtz, &utc, local))
        return true;
    if (SystemTimeToTzSpecificLocalTime(nullptr, &utc, local))
        return true;
    *local = utc;
    return false;
}

// ---------------------------------------------------------------- hooks ------

void WINAPI HookGetSystemTime(LPSYSTEMTIME out)
{
    if (!out)
        return;
    TsRecursionGuard guard("GetSystemTime");
    if (!guard.ok())
    {
        if (g_realGetSystemTime)
            g_realGetSystemTime(out);
        return;
    }

    FILETIME ft = FromLL(FakeNow100ns());
    SYSTEMTIME st = {};
    if (FileTimeToSystemTime(&ft, &st))
        *out = st;
    else if (g_realGetSystemTime)
        g_realGetSystemTime(out);
}

void WINAPI HookGetLocalTime(LPSYSTEMTIME out)
{
    if (!out)
        return;
    TsRecursionGuard guard("GetLocalTime");
    if (!guard.ok())
    {
        if (g_realGetLocalTime)
            g_realGetLocalTime(out);
        return;
    }

    FILETIME ft = FromLL(FakeNow100ns());
    SYSTEMTIME utc = {};
    if (!FileTimeToSystemTime(&ft, &utc))
    {
        if (g_realGetLocalTime)
            g_realGetLocalTime(out);
        return;
    }
    UtcToLocal(utc, out);
}

void WINAPI HookGetSystemTimeAsFileTime(LPFILETIME out)
{
    if (!out)
        return;
    TsRecursionGuard guard("GetSystemTimeAsFileTime");
    if (!guard.ok())
    {
        if (g_realAsFileTime)
            g_realAsFileTime(out);
        return;
    }
    *out = FromLL(FakeNow100ns());
}

void WINAPI HookGetSystemTimePreciseAsFileTime(LPFILETIME out)
{
    if (!out)
        return;
    TsRecursionGuard guard("GetSystemTimePreciseAsFileTime");
    if (!guard.ok())
    {
        if (g_realPrecise)
            g_realPrecise(out);
        else if (g_realAsFileTime)
            g_realAsFileTime(out);
        return;
    }
    *out = FromLL(FakeNow100ns());
}

BOOL WINAPI HookGetSystemTimeAdjustment(PDWORD adjustment, PDWORD increment, PBOOL disabled)
{
    TsRecursionGuard guard("GetSystemTimeAdjustment");
    if (!guard.ok())
    {
        if (g_realGetAdj)
            return g_realGetAdj(adjustment, increment, disabled);
        return FALSE;
    }
    if (g_realGetAdj)
        return g_realGetAdj(adjustment, increment, disabled);
    if (adjustment)
        *adjustment = 156250;
    if (increment)
        *increment = 156250;
    if (disabled)
        *disabled = TRUE;
    return TRUE;
}

BOOL WINAPI HookGetSystemTimeAdjustmentPrecise(PDWORD64 adjustment, PDWORD64 increment, PBOOL disabled)
{
    TsRecursionGuard guard("GetSystemTimeAdjustmentPrecise");
    if (!guard.ok())
    {
        if (g_realGetAdjPrecise)
            return g_realGetAdjPrecise(adjustment, increment, disabled);
        return FALSE;
    }
    if (g_realGetAdjPrecise)
        return g_realGetAdjPrecise(adjustment, increment, disabled);
    if (adjustment)
        *adjustment = 156250;
    if (increment)
        *increment = 156250;
    if (disabled)
        *disabled = TRUE;
    return TRUE;
}

LONG NTAPI HookNtQuerySystemTime(PLARGE_INTEGER out)
{
    if (!out)
        return 0;
    TsRecursionGuard guard("NtQuerySystemTime");
    if (!guard.ok())
    {
        if (g_realNtQuery)
            return g_realNtQuery(out);
        return 0;
    }
    out->QuadPart = FakeNow100ns();
    return 0;
}

time_t __cdecl HookTime(time_t* out)
{
    TsRecursionGuard guard("time");
    time_t value = guard.ok() ? FakeEpochSeconds() : RealEpochSeconds();
    if (out)
        *out = value;
    return value;
}

__time64_t __cdecl HookTime64(__time64_t* out)
{
    TsRecursionGuard guard("_time64");
    __time64_t value = (__time64_t)(guard.ok() ? FakeEpochSeconds() : RealEpochSeconds());
    if (out)
        *out = value;
    return value;
}

__time32_t __cdecl HookTime32(__time32_t* out)
{
    TsRecursionGuard guard("_time32");
    __time32_t value = (__time32_t)(guard.ok() ? FakeEpochSeconds() : RealEpochSeconds());
    if (out)
        *out = value;
    return value;
}

const wchar_t* const kKernelDlls[] = { L"kernelbase.dll", L"kernel32.dll", nullptr };
const wchar_t* const kNtdllDlls[]  = { L"ntdll.dll", nullptr };
const wchar_t* const kCrtDlls[]    = { L"ucrtbase.dll", L"msvcrt.dll", nullptr };

const TsApiTarget kTargets[] = {
    { "GetSystemTime",                    (void*)&HookGetSystemTime,                    kKernelDlls },
    { "GetLocalTime",                     (void*)&HookGetLocalTime,                     kKernelDlls },
    { "GetSystemTimeAsFileTime",          (void*)&HookGetSystemTimeAsFileTime,          kKernelDlls },
    { "GetSystemTimePreciseAsFileTime",   (void*)&HookGetSystemTimePreciseAsFileTime,   kKernelDlls },
    { "GetSystemTimeAdjustment",          (void*)&HookGetSystemTimeAdjustment,          kKernelDlls },
    { "GetSystemTimeAdjustmentPrecise",   (void*)&HookGetSystemTimeAdjustmentPrecise,   kKernelDlls },
    { "NtQuerySystemTime",                (void*)&HookNtQuerySystemTime,                kNtdllDlls },
    { "time",                             (void*)&HookTime,                             kCrtDlls },
    { "_time32",                          (void*)&HookTime32,                           kCrtDlls },
    { "_time64",                          (void*)&HookTime64,                           kCrtDlls },
};

} // namespace

void TsTimeInit()
{
    const TsConfig& cfg = TsGetConfig();

    g_mode   = (cfg.mode == (uint32_t)kTsModeFreeze) ? kTsModeFreeze : kTsModeOffset;
    g_target = cfg.targetUtc100ns;
    g_delta  = cfg.delta100ns;

    g_realPrecise       = (FnFileTime)TsIatRealAddress("GetSystemTimePreciseAsFileTime");
    g_realAsFileTime    = (FnFileTime)TsIatRealAddress("GetSystemTimeAsFileTime");
    g_realGetLocalTime  = (FnSystemTime)TsIatRealAddress("GetLocalTime");
    g_realGetSystemTime = (FnSystemTime)TsIatRealAddress("GetSystemTime");
    g_realGetAdj        = (FnGetAdj)TsIatRealAddress("GetSystemTimeAdjustment");
    g_realGetAdjPrecise = (FnGetAdjPrecise)TsIatRealAddress("GetSystemTimeAdjustmentPrecise");
    g_realNtQuery       = (FnNtQuerySystemTime)TsIatRealAddress("NtQuerySystemTime");

    TsHookLog(L"time init: mode=%d target=%lld delta=%lld precise=%p asfile=%p local=%p",
              (int)g_mode, (long long)g_target, (long long)g_delta,
              (void*)g_realPrecise, (void*)g_realAsFileTime, (void*)g_realGetLocalTime);
}

const TsApiTarget* TsTimeTargets(size_t* count)
{
    if (count)
        *count = _countof(kTargets);
    return kTargets;
}
