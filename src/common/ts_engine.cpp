#include "ts_engine.h"

#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>

#include <new>
#include <string>
#include <unordered_map>

#pragma comment(lib, "advapi32.lib")

namespace
{
typedef LONG NTSTATUS;
typedef NTSTATUS(NTAPI* FnNtQuerySystemInformation)(ULONG, PVOID, ULONG, PULONG);
typedef LONG(NTAPI* FnNtSuspendProcess)(HANDLE);
} // namespace

// Injection workers may outlive Start/Stop, so everything they touch lives
// behind a shared_ptr.
struct TsEngine::Shared
{
    TsLogFn            log;
    std::atomic<long>  injected{0};
    std::atomic<long>  failed{0};
    std::atomic<long>  active{0};
    std::atomic<long>  maxInjections{0};
    std::atomic<bool>  stopRequested{false};
    FnNtQuerySystemInformation query = nullptr;
    FnNtSuspendProcess suspend = nullptr;
    FnNtSuspendProcess resume = nullptr;
};

namespace
{
struct NtUnicodeString
{
    USHORT Length;
    USHORT MaximumLength;
    PWSTR  Buffer;
};

struct SystemProcessEntry
{
    ULONG           NextEntryOffset;
    ULONG           NumberOfThreads;
    LARGE_INTEGER   WorkingSetPrivateSize;
    ULONG           HardFaultCount;
    ULONG           NumberOfThreadsHighWatermark;
    ULONGLONG       CycleTime;
    LARGE_INTEGER   CreateTime;
    LARGE_INTEGER   UserTime;
    LARGE_INTEGER   KernelTime;
    NtUnicodeString ImageName;
    LONG            BasePriority;
    HANDLE          UniqueProcessId;
    HANDLE          InheritedFromUniqueProcessId;
};

struct ProcEntry
{
    DWORD     pid;
    ULONGLONG createTime;
};

const ULONG kSystemProcessInformation = 5;
const NTSTATUS kStatusInfoLengthMismatch = (NTSTATUS)0xC0000004L;
const int kMaxWorkers = 64;

enum HelperFailure
{
    kHelperOk = 0,
    kHelperSpawnError,
    kHelperTimeout,
    kHelperExitCode
};

void LogMessage(TsEngine::Shared& state, const wchar_t* fmt, ...)
{
    if (!state.log)
        return;
    wchar_t buffer[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buffer, _TRUNCATE, fmt, ap);
    va_end(ap);
    state.log(buffer);
}

bool RunInjectionHelper(const wchar_t* helper, const wchar_t* hook32, DWORD pid,
                        HelperFailure* failure, DWORD* detail)
{
    *failure = kHelperOk;
    *detail = 0;

    if (!helper || !hook32 || helper[0] == L'\0' || hook32[0] == L'\0')
    {
        *failure = kHelperSpawnError;
        *detail = ERROR_FILE_NOT_FOUND;
        return false;
    }

    wchar_t command[2048];
    swprintf_s(command, L"\"%s\" --pid %lu --dll \"%s\"", helper, (unsigned long)pid, hook32);

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &si, &pi))
    {
        *failure = kHelperSpawnError;
        *detail = GetLastError();
        return false;
    }

    DWORD wait = WaitForSingleObject(pi.hProcess, 15000);
    DWORD code = 1;
    if (wait == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (wait != WAIT_OBJECT_0)
    {
        *failure = kHelperTimeout;
        return false;
    }
    if (code != 0)
    {
        *failure = kHelperExitCode;
        *detail = code;
        return false;
    }
    return true;
}

DWORD QueryProcessIntegrity(HANDLE process)
{
    DWORD rid = 0;
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token))
        return 0;

    BYTE buffer[256] = {};
    DWORD size = 0;
    if (GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof(buffer), &size))
    {
        TOKEN_MANDATORY_LABEL* label = (TOKEN_MANDATORY_LABEL*)buffer;
        if (label->Label.Sid)
        {
            BYTE* count = GetSidSubAuthorityCount(label->Label.Sid);
            if (count && *count > 0)
            {
                DWORD* sub = GetSidSubAuthority(label->Label.Sid, (DWORD)(*count - 1));
                if (sub)
                    rid = *sub;
            }
        }
    }
    CloseHandle(token);
    return rid;
}

LONG QueryMitigationFlags(HANDLE process)
{
    LONG flags = 0;

    PROCESS_MITIGATION_BINARY_SIGNATURE_POLICY signature = {};
    if (GetProcessMitigationPolicy(process, ProcessSignaturePolicy, &signature, sizeof(signature)))
        flags |= (signature.Flags != 0) ? 1 : 0;

    PROCESS_MITIGATION_DYNAMIC_CODE_POLICY dynamicCode = {};
    if (GetProcessMitigationPolicy(process, ProcessDynamicCodePolicy, &dynamicCode,
                                   sizeof(dynamicCode)))
        flags |= (dynamicCode.Flags != 0) ? 2 : 0;

    return flags;
}

struct InjectionJob
{
    std::shared_ptr<TsEngine::Shared> shared;
    HANDLE             process = nullptr;
    DWORD              pid = 0;
    bool               is32 = false;
    int                delayMs = 0;
    DWORD              targetIntegrity = 0;
    LONG               mitigationFlags = 0;
    std::wstring       image;
    std::wstring       reason;
    TsConfig           cfg = {};
    TsInjectionPaths   paths;
};

DWORD WINAPI InjectionWorker(LPVOID param)
{
    std::unique_ptr<InjectionJob> job((InjectionJob*)param);
    TsEngine::Shared& state = *job->shared;

    // Optional delay between detection and injection.
    if (job->delayMs > 0)
    {
        Sleep((DWORD)job->delayMs);

        // Monitoring may have been stopped (or the limit reached) meanwhile.
        if (state.stopRequested.load())
        {
            CloseHandle(job->process);
            state.active.fetch_sub(1);
            return 0;
        }
    }

    // The process may already be gone (very short lived, or it exited while we
    // were waiting).  That is not an injection failure, just nothing to do.
    if (WaitForSingleObject(job->process, 0) == WAIT_OBJECT_0)
    {
        CloseHandle(job->process);
        state.active.fetch_sub(1);
        return 0;
    }

    // Deliberately do NOT suspend the target: a freshly started process often
    // still holds the loader lock, and a suspended thread would never release
    // it, so our remote LoadLibrary would wait until timeout.  Injecting into
    // the running process lets the loader lock drain normally.
    std::wstring reason;
    bool ok = TsInjectProcessNow(job->process, job->pid, job->is32, job->cfg, job->paths, &reason);
    if (!ok)
    {
        if (WaitForSingleObject(job->process, 0) == WAIT_OBJECT_0)
        {
            CloseHandle(job->process);
            state.active.fetch_sub(1);
            return 0;
        }

        // Give a process that is still initialising a moment, then retry once.
        Sleep(300);
        std::wstring retryReason;
        ok = TsInjectProcessNow(job->process, job->pid, job->is32, job->cfg, job->paths,
                                &retryReason);
        if (!ok)
            reason = retryReason;
    }

    CloseHandle(job->process);

    wchar_t line[1600];
    long limitHit = 0;
    if (ok)
    {
        long done = state.injected.fetch_add(1) + 1;
        long limit = state.maxInjections.load();
        if (limit > 0 && done >= limit && !state.stopRequested.exchange(true))
            limitHit = done;

        swprintf_s(line, L"[+] PID %-6lu %s  (%s)", (unsigned long)job->pid, job->image.c_str(),
                   job->is32 ? L"x86" : L"x64");
    }
    else
    {
        state.failed.fetch_add(1);

        const wchar_t* hint = L"";
        if (job->targetIntegrity >= SECURITY_MANDATORY_HIGH_RID)
            hint = L"（目标是高完整性/管理员进程，请以管理员身份运行 TimeShift）";
        else if (job->mitigationFlags != 0)
            hint = L"（目标启用了安全缓解策略，可能拒绝 DLL 注入）";

        swprintf_s(line, L"[-] PID %-6lu %s  注入失败：%s%s", (unsigned long)job->pid,
                   job->image.c_str(), reason.c_str(), hint);
    }

    if (state.log)
    {
        state.log(line);
        if (limitHit > 0)
        {
            wchar_t stopLine[256];
            swprintf_s(stopLine, L"[!] 已达到注入上限 %ld 个，自动停止监控", limitHit);
            state.log(stopLine);
        }
    }
    state.active.fetch_sub(1);
    return 0;
}
} // namespace

bool TsResolveInjectionPaths(HMODULE module, TsInjectionPaths* paths, std::wstring* error)
{
    if (!paths)
        return false;

    TsResolveToolFile(module, L"TimeShiftHook64.dll", paths->hook64);
    TsResolveToolFile(module, L"TimeShiftHook32.dll", paths->hook32);
    TsResolveToolFile(module, L"TimeShiftInject32.exe", paths->inject32);

    if (!TsFileExists(paths->hook64))
    {
        if (error)
            *error = L"找不到 " + paths->hook64;
        return false;
    }
    return true;
}

bool TsInjectProcessNow(HANDLE process, DWORD pid, bool is32, const TsConfig& cfg,
                        const TsInjectionPaths& paths, std::wstring* reason)
{
    wchar_t readyName[128];
    TsMakeReadyEventName(readyName, _countof(readyName), pid);
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, readyName);
    HANDLE mapping = TsCreateConfigMapping(pid, cfg);

    bool ok = false;
    if (!is32)
    {
        ok = TsInjectDllIntoProcess(process, paths.hook64, 8000);
        if (!ok && reason)
        {
            DWORD error = GetLastError();
            wchar_t buffer[160];
            swprintf_s(buffer, L"远程线程注入失败（错误 %lu）", error ? error : 1);
            *reason = buffer;
        }
    }
    else
    {
        HelperFailure failure = kHelperOk;
        DWORD detail = 0;
        ok = RunInjectionHelper(paths.inject32.c_str(), paths.hook32.c_str(), pid,
                                &failure, &detail);
        if (!ok && reason)
        {
            wchar_t buffer[200];
            if (failure == kHelperSpawnError)
                swprintf_s(buffer, L"无法启动 32 位注入助手（错误 %lu）", detail);
            else if (failure == kHelperTimeout)
                swprintf_s(buffer, L"32 位注入助手超时");
            else
                swprintf_s(buffer, L"32 位注入助手失败（退出码 %lu）", detail);
            *reason = buffer;
        }
    }

    if (ready)
    {
        if (ok)
            WaitForSingleObject(ready, 4000);
        CloseHandle(ready);
    }
    if (mapping)
        CloseHandle(mapping);
    return ok;
}

TsEngine::TsEngine() = default;

TsEngine::~TsEngine()
{
    Stop();
}

bool TsEngine::Start(const TsEngineOptions& options, TsLogFn log, std::wstring* error)
{
    if (m_thread)
    {
        if (error)
            *error = L"监控已在运行";
        return false;
    }
    if (options.watchDir.empty() && options.watchExes.empty())
    {
        if (error)
            *error = L"没有指定监控目录或 EXE 文件";
        return false;
    }

    m_options = options;
    m_options.watchExes.clear();
    for (const auto& path : options.watchExes)
    {
        std::wstring normalized;
        if (!TsNormalizeExePath(path, normalized))
        {
            if (error) *error = L"EXE 文件不存在或无法访问: " + path;
            return false;
        }
        bool duplicate = false;
        for (const auto& existing : m_options.watchExes)
            if (_wcsicmp(existing.c_str(), normalized.c_str()) == 0) duplicate = true;
        if (!duplicate) m_options.watchExes.push_back(normalized);
    }
    if (m_options.pollMs < 1)
        m_options.pollMs = 1;
    if (m_options.pollMs > 5000)
        m_options.pollMs = 5000;

    if (!TsGetModulePath(nullptr, m_ownImage))
        m_ownImage.clear();

    m_shared = std::make_shared<Shared>();
    m_shared->log = std::move(log);
    if (options.maxInjections > 0)
        m_shared->maxInjections = options.maxInjections;
    if (m_options.delayMs < 0)
        m_options.delayMs = 0;
    if (m_options.delayMs > 120000)
        m_options.delayMs = 120000;

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll)
    {
        if (error)
            *error = L"无法加载 ntdll";
        return false;
    }
    m_shared->query = (FnNtQuerySystemInformation)GetProcAddress(ntdll, "NtQuerySystemInformation");
    m_shared->suspend = (FnNtSuspendProcess)GetProcAddress(ntdll, "NtSuspendProcess");
    m_shared->resume = (FnNtSuspendProcess)GetProcAddress(ntdll, "NtResumeProcess");
    if (!m_shared->query)
    {
        if (error)
            *error = L"无法解析 NtQuerySystemInformation";
        return false;
    }

    TsEnablePrivilege(L"SeDebugPrivilege");

    m_finished = false;
    InterlockedExchange(&m_stop, 0);
    m_thread = CreateThread(nullptr, 0, ThreadEntry, this, 0, nullptr);
    if (!m_thread)
    {
        if (error)
            *error = L"创建监控线程失败";
        return false;
    }
    return true;
}

void TsEngine::Stop()
{
    if (m_shared)
        m_shared->stopRequested = true;

    if (!m_thread)
    {
        m_finished = true;
        return;
    }

    InterlockedExchange(&m_stop, 1);
    WaitForSingleObject(m_thread, 5000);
    CloseHandle(m_thread);
    m_thread = nullptr;
    m_finished = true;

    // Give in-flight injections a chance to finish; they only touch the shared
    // state, so timing out here is safe.
    if (m_shared)
    {
        for (int i = 0; i < 300 && m_shared->active.load() > 0; ++i)
            Sleep(20);
    }
}

long TsEngine::InjectedCount() const
{
    return m_shared ? m_shared->injected.load() : 0;
}

long TsEngine::FailedCount() const
{
    return m_shared ? m_shared->failed.load() : 0;
}

DWORD WINAPI TsEngine::ThreadEntry(LPVOID param)
{
    TsEngine* engine = static_cast<TsEngine*>(param);
    engine->Run();
    // Also publish completion when the initial process snapshot fails.
    engine->m_finished = true;
    return 0;
}

bool TsEngine::Snapshot(std::vector<BYTE>& buffer, void** entries, size_t* entryCount)
{
    *entries = nullptr;
    *entryCount = 0;

    if (buffer.empty())
        buffer.resize(512 * 1024);

    Shared& state = *m_shared;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        ULONG needed = 0;
        NTSTATUS status = state.query(kSystemProcessInformation, buffer.data(),
                                      (ULONG)buffer.size(), &needed);
        if (status == kStatusInfoLengthMismatch)
        {
            size_t next = needed ? (size_t)needed + 65536 : buffer.size() * 2;
            if (next <= buffer.size())
                next = buffer.size() * 2;
            if (next > 64 * 1024 * 1024)
                return false;
            buffer.resize(next);
            continue;
        }
        if (status < 0)
            return false;

        const BYTE* cursor = buffer.data();
        const BYTE* end = buffer.data() + buffer.size();
        size_t count = 0;
        while (cursor + sizeof(SystemProcessEntry) <= end)
        {
            const SystemProcessEntry* entry = (const SystemProcessEntry*)cursor;
            ++count;
            if (entry->NextEntryOffset == 0)
                break;
            cursor += entry->NextEntryOffset;
        }
        *entries = buffer.data();
        *entryCount = count;
        return count > 0;
    }
    return false;
}

void TsEngine::Run()
{
    std::vector<BYTE> buffer;
    void* raw = nullptr;
    size_t count = 0;
    if (!Snapshot(buffer, &raw, &count))
    {
        if (m_shared->log)
            m_shared->log(L"无法枚举进程，监控未启动");
        return;
    }

    std::unordered_map<DWORD, ULONGLONG> previous;
    previous.reserve(count + 16);
    {
        const BYTE* cursor = (const BYTE*)raw;
        for (size_t i = 0; i < count; ++i)
        {
            const SystemProcessEntry* entry = (const SystemProcessEntry*)cursor;
            previous[(DWORD)(ULONG_PTR)entry->UniqueProcessId] = (ULONGLONG)entry->CreateTime.QuadPart;
            if (entry->NextEntryOffset == 0)
                break;
            cursor += entry->NextEntryOffset;
        }
    }

    LogMessage(*m_shared, L"[ready] 监控就绪");
    while (InterlockedCompareExchange(&m_stop, 0, 0) == 0 && !m_shared->stopRequested.load())
    {
        Sleep((DWORD)m_options.pollMs);
        if (InterlockedCompareExchange(&m_stop, 0, 0) != 0 || m_shared->stopRequested.load())
            break;

        if (!Snapshot(buffer, &raw, &count))
            continue;

        std::unordered_map<DWORD, ULONGLONG> current;
        current.reserve(count + 16);

        const BYTE* cursor = (const BYTE*)raw;
        for (size_t i = 0; i < count; ++i)
        {
            const SystemProcessEntry* entry = (const SystemProcessEntry*)cursor;
            DWORD pid = (DWORD)(ULONG_PTR)entry->UniqueProcessId;
            ULONGLONG createTime = (ULONGLONG)entry->CreateTime.QuadPart;
            current[pid] = createTime;

            auto it = previous.find(pid);
            if (it == previous.end() || it->second != createTime)
                HandleNewProcess(pid);

            if (entry->NextEntryOffset == 0)
                break;
            cursor += entry->NextEntryOffset;
        }
        previous.swap(current);
    }

    m_finished = true;
}

void TsEngine::HandleNewProcess(DWORD pid)
{
    if (pid == 0 || pid == 4 || pid == GetCurrentProcessId())
        return;

    // Query the image path with the minimal access right first.  The full mask
    // is refused for elevated / protected targets, but we still want to report
    // that a matching process was seen.
    HANDLE limited = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!limited)
        return;

    wchar_t imagePath[32768] = {};
    DWORD size = (DWORD)_countof(imagePath);
    BOOL gotPath = QueryFullProcessImageNameW(limited, 0, imagePath, &size);
    CloseHandle(limited);
    if (!gotPath)
        return;

    std::wstring image(imagePath, size);
    if (!TsMatchesTarget(image, m_options.watchDir, m_options.watchExes))
        return;
    if ((!m_ownImage.empty() && _wcsicmp(image.c_str(), m_ownImage.c_str()) == 0) ||
        (!m_options.paths.inject32.empty() &&
         _wcsicmp(image.c_str(), m_options.paths.inject32.c_str()) == 0))
    {
        return;
    }

    const DWORD desiredAccess = PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_CREATE_THREAD |
                                PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ |
                                PROCESS_SUSPEND_RESUME | SYNCHRONIZE;

    HANDLE process = OpenProcess(desiredAccess, FALSE, pid);
    if (!process)
    {
        // Restricted tokens may refuse PROCESS_SUSPEND_RESUME; without it we
        // can still inject, just not freeze the target first.
        process = OpenProcess(desiredAccess & ~PROCESS_SUSPEND_RESUME, FALSE, pid);
    }
    if (!process)
    {
        LogMessage(*m_shared,
                   L"[!] 检测到 %s（PID %lu），但无法打开进程（错误 %lu）。"
                   L"错误 5 表示权限/完整性级别不足：若目标以管理员身份启动，"
                   L"或 TimeShift 运行在受限（低完整性）环境，请以管理员身份运行 TimeShift。",
                   image.c_str(), (unsigned long)pid, GetLastError());
        return;
    }

    bool is32 = false;
    if (!TsIsProcess32Bit(process, &is32))
        is32 = false;

    if (is32 && (!TsFileExists(m_options.paths.inject32) ||
                 !TsFileExists(m_options.paths.hook32)))
    {
        LogMessage(*m_shared, L"[!] 检测到 %s（PID %lu），但缺少 32 位注入组件"
                              L"（bin\\x86\\TimeShiftHook32.dll + TimeShiftInject32.exe），已跳过。",
                   image.c_str(), (unsigned long)pid);
        CloseHandle(process);
        return;
    }

    if (m_shared->active.load() >= kMaxWorkers)
    {
        LogMessage(*m_shared, L"[!] 注入任务过多，跳过 PID %lu", (unsigned long)pid);
        CloseHandle(process);
        return;
    }

    InjectionJob* job = new (std::nothrow) InjectionJob();
    if (!job)
    {
        CloseHandle(process);
        return;
    }
    job->shared = m_shared;
    job->process = process;
    job->pid = pid;
    job->is32 = is32;
    job->delayMs = m_options.delayMs;
    job->targetIntegrity = QueryProcessIntegrity(process);
    job->mitigationFlags = QueryMitigationFlags(process);
    job->image = std::move(image);
    job->cfg = m_options.cfg;
    job->paths = m_options.paths;

    m_shared->active.fetch_add(1);
    HANDLE thread = CreateThread(nullptr, 0, InjectionWorker, job, 0, nullptr);
    if (thread)
    {
        CloseHandle(thread);
        return;
    }

    // Thread creation failed: run inline.
    InjectionWorker(job);
}
