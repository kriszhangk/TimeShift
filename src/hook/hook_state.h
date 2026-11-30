// TimeShift - hook DLL internal state, shared by the hook modules.
#pragma once

#include "ts_common.h"

const TsConfig& TsGetConfig();

// Verbose per-process log (only when cfg.logLevel >= 2), written to
// %TEMP%\TimeShift\hook-<pid>.log.  Never uses a hooked time API so it is safe
// to call from inside a hook.
void TsHookLogOpen(const TsConfig& cfg);
void TsHookLog(const wchar_t* fmt, ...);

// Cheap thread-local recursion detector: hooks must never call each other in a
// loop (that would overflow the stack).  When the depth limit is exceeded the
// guard reports !ok() and the hook falls back to the original API.
struct TsRecursionGuard
{
    explicit TsRecursionGuard(const char* name);
    ~TsRecursionGuard();
    bool ok() const { return m_ok; }

private:
    bool m_ok;
};
