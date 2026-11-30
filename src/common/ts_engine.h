// TimeShift - reusable monitoring engine (shared by the console and the GUI).
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "ts_common.h"
#include "ts_inject.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct TsInjectionPaths
{
    std::wstring hook64;
    std::wstring hook32;
    std::wstring inject32;
};

// Called from the engine thread and from injection worker threads.
using TsLogFn = std::function<void(const std::wstring&)>;

struct TsEngineOptions
{
    std::wstring     watchDir;
    std::vector<std::wstring> watchExes; // exact file targets, overrides watchDir
    TsConfig         cfg = {};
    int              pollMs = 10;
    int              delayMs = 0;        // wait this long after detection before injecting
    int              maxInjections = 0;  // stop monitoring after N successful injections (0 = no limit)
    TsInjectionPaths paths;
};

// Locates the hook DLL and the 32-bit helper next to `module` (nullptr = the
// current executable).  Fails only when the 64-bit hook DLL is missing.
bool TsResolveInjectionPaths(HMODULE module, TsInjectionPaths* paths, std::wstring* error);

// Injects the hook DLL into an already opened process.  `is32` selects the
// 32-bit helper (the caller and the target may have different bitness).
// On failure `reason` receives a human readable explanation.
bool TsInjectProcessNow(HANDLE process, DWORD pid, bool is32, const TsConfig& cfg,
                        const TsInjectionPaths& paths, std::wstring* reason = nullptr);

class TsEngine
{
public:
    // State shared with injection workers that may outlive a Stop() call.
    struct Shared;

    TsEngine();
    ~TsEngine();

    TsEngine(const TsEngine&) = delete;
    TsEngine& operator=(const TsEngine&) = delete;

    bool Start(const TsEngineOptions& options, TsLogFn log, std::wstring* error);
    void Stop();

    // Running means the monitor thread is alive.  Finished becomes true after
    // the thread stopped on its own (e.g. the injection limit was reached).
    bool IsRunning() const { return m_thread != nullptr && !m_finished.load(); }
    bool Finished() const { return m_finished.load(); }
    long InjectedCount() const;
    long FailedCount() const;

private:
    static DWORD WINAPI ThreadEntry(LPVOID param);
    void Run();
    bool Snapshot(std::vector<BYTE>& buffer, void** entries, size_t* entryCount);
    void HandleNewProcess(DWORD pid);

    std::shared_ptr<Shared> m_shared;
    TsEngineOptions         m_options;
    std::wstring            m_ownImage;
    HANDLE                  m_thread = nullptr;
    volatile LONG           m_stop = 0;
    std::atomic<bool>       m_finished{false};
};
