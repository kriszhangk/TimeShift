// TimeShift - console front-end: monitors a directory and injects the time
// hook DLL into every exe started inside it.
#include "ts_common.h"
#include "ts_engine.h"
#include "ts_inject.h"
#include "ts_time.h"

#include <stdarg.h>
#include <stdio.h>
#include <share.h>
#include <stdlib.h>
#include <limits.h>
#include <wchar.h>

#include <new>
#include <string>
#include <vector>

namespace
{
volatile LONG g_stop = 0;
FILE*         g_logFile = nullptr;
SRWLOCK       g_logLock = SRWLOCK_INIT;

// ---------------------------------------------------------------- logging ---

void LogLine(const wchar_t* fmt, ...)
{
    wchar_t text[2048];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(text, _TRUNCATE, fmt, ap);
    va_end(ap);

    SYSTEMTIME now = {};
    GetLocalTime(&now);

    wchar_t line[2300];
    swprintf_s(line, L"[%02u:%02u:%02u.%03u] %s\r\n", now.wHour, now.wMinute,
               now.wSecond, now.wMilliseconds, text);

    char utf8[9216];
    int bytes = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, (int)sizeof(utf8), nullptr, nullptr);
    if (bytes <= 1)
        return;

    AcquireSRWLockExclusive(&g_logLock);
    fwrite(utf8, 1, (size_t)(bytes - 1), stdout);
    fflush(stdout);

    if (g_logFile)
    {
        fwrite(utf8, 1, (size_t)(bytes - 1), g_logFile);
        fflush(g_logFile);
    }
    ReleaseSRWLockExclusive(&g_logLock);
}

// ---------------------------------------------------------------- helpers ---

std::wstring TrimW(const std::wstring& s)
{
    size_t b = s.find_first_not_of(L" \t\r\n");
    if (b == std::wstring::npos)
        return std::wstring();
    size_t e = s.find_last_not_of(L" \t\r\n");
    return s.substr(b, e - b + 1);
}

bool EqualsNoCase(const std::wstring& a, const wchar_t* b)
{
    return _wcsicmp(a.c_str(), b) == 0;
}

std::wstring QuoteArg(const std::wstring& arg)
{
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos)
        return arg;

    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : arg)
    {
        if (c == L'\\')
        {
            ++backslashes;
            continue;
        }
        if (c == L'"')
        {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
            continue;
        }
        out.append(backslashes, L'\\');
        backslashes = 0;
        out.push_back(c);
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

bool ReadFileUtf8(const std::wstring& path, std::wstring& out)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;

    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 4 * 1024 * 1024)
    {
        CloseHandle(file);
        return false;
    }

    std::string bytes((size_t)size.QuadPart, '\0');
    DWORD read = 0;
    BOOL ok = ReadFile(file, &bytes[0], (DWORD)bytes.size(), &read, nullptr);
    CloseHandle(file);
    if (!ok)
        return false;
    bytes.resize(read);

    size_t offset = 0;
    if (bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF &&
        (unsigned char)bytes[1] == 0xBB && (unsigned char)bytes[2] == 0xBF)
        offset = 3;

    int chars = MultiByteToWideChar(CP_UTF8, 0, bytes.data() + offset,
                                    (int)(bytes.size() - offset), nullptr, 0);
    if (chars <= 0)
        return false;
    out.resize((size_t)chars);
    MultiByteToWideChar(CP_UTF8, 0, bytes.data() + offset, (int)(bytes.size() - offset),
                        &out[0], chars);
    return true;
}

// ---------------------------------------------------------------- options ---

struct Options
{
    std::wstring watchDir;
    std::vector<std::wstring> watchExes;
    std::wstring targetTime;
    std::wstring configPath;
    std::wstring logPath;
    std::wstring command;
    uint32_t     mode     = kTsModeOffset;
    uint32_t     flags    = kTsFlagIncludeChildren;
    uint32_t     logLevel = 1;
    int          pollMs   = 10;
    int          delayMs  = 0;
    int          maxInjections = 0;
    bool         runMode  = false;
    bool         waitExit = false;
    bool         help     = false;
    bool         version  = false;
};

bool ParseBoolean(const std::wstring& value, bool* out)
{
    if (EqualsNoCase(value, L"1") || EqualsNoCase(value, L"true") ||
        EqualsNoCase(value, L"yes") || EqualsNoCase(value, L"on"))
    {
        *out = true;
        return true;
    }
    if (EqualsNoCase(value, L"0") || EqualsNoCase(value, L"false") ||
        EqualsNoCase(value, L"no") || EqualsNoCase(value, L"off"))
    {
        *out = false;
        return true;
    }
    return false;
}

bool ParseModeValue(const std::wstring& value, uint32_t* mode)
{
    if (EqualsNoCase(value, L"offset"))
    {
        *mode = kTsModeOffset;
        return true;
    }
    if (EqualsNoCase(value, L"freeze"))
    {
        *mode = kTsModeFreeze;
        return true;
    }
    return false;
}

// Parse decimal options without accepting prefixes, signs, or overflowing int.
bool ParseNumber(const std::wstring& value, int minimum, int maximum, int* out)
{
    if (value.empty()) return false;
    int result = 0;
    for (wchar_t c : value)
    {
        if (c < L'0' || c > L'9') return false;
        int digit = c - L'0';
        if (result > (maximum - digit) / 10 || digit > maximum) return false;
        result = result * 10 + digit;
    }
    if (result < minimum || result > maximum) return false;
    *out = result;
    return true;
}

bool ApplyConfigKey(const std::wstring& key, const std::wstring& value, Options& opt,
                    std::wstring& err)
{
    if (EqualsNoCase(key, L"WatchDir") || EqualsNoCase(key, L"Dir"))
    {
        opt.watchDir = value;
        if (!value.empty()) opt.watchExes.clear();
        return true;
    }
    if (EqualsNoCase(key, L"Exe"))
    {
        if (value.empty()) { err = L"Exe 不能为空"; return false; }
        opt.watchDir.clear();
        opt.watchExes.push_back(value);
        return true;
    }
    if (EqualsNoCase(key, L"TargetTime") || EqualsNoCase(key, L"Time"))
    {
        opt.targetTime = value;
        return true;
    }
    if (EqualsNoCase(key, L"Mode"))
    {
        if (!ParseModeValue(value, &opt.mode))
        {
            err = L"Mode 只能是 offset 或 freeze";
            return false;
        }
        return true;
    }
    if (EqualsNoCase(key, L"IncludeChildren"))
    {
        bool enabled = true;
        if (!ParseBoolean(value, &enabled))
        {
            err = L"IncludeChildren 只能是 0 或 1";
            return false;
        }
        opt.flags = enabled ? (opt.flags | kTsFlagIncludeChildren)
                            : (opt.flags & ~kTsFlagIncludeChildren);
        return true;
    }
    if (EqualsNoCase(key, L"PollIntervalMs") || EqualsNoCase(key, L"Interval"))
    {
        int ms = 0;
        if (!ParseNumber(value, 1, 5000, &ms))
        {
            err = L"PollIntervalMs 应在 1 到 5000 之间";
            return false;
        }
        opt.pollMs = ms;
        return true;
    }
    if (EqualsNoCase(key, L"LogFile"))
    {
        opt.logPath = value;
        return true;
    }
    if (EqualsNoCase(key, L"DelayMs") || EqualsNoCase(key, L"Delay"))
    {
        int ms = 0;
        if (!ParseNumber(value, 0, 120000, &ms))
        {
            err = L"DelayMs 应在 0 到 120000 之间";
            return false;
        }
        opt.delayMs = ms;
        return true;
    }
    if (EqualsNoCase(key, L"MaxInjections") || EqualsNoCase(key, L"MaxInject"))
    {
        int count = 0;
        if (!ParseNumber(value, 0, INT_MAX, &count))
        {
            err = L"MaxInjections 不能为负数";
            return false;
        }
        opt.maxInjections = count;
        return true;
    }
    if (EqualsNoCase(key, L"LogLevel"))
    {
        int level = 0;
        if (!ParseNumber(value, 0, 2, &level))
        {
            err = L"LogLevel must be 0, 1 or 2";
            return false;
        }
        opt.logLevel = (uint32_t)level;
        return true;
    }
    err = L"未知配置项: " + key;
    return false;
}

bool LoadConfigFile(const std::wstring& path, Options& opt, std::wstring& err)
{
    std::wstring text;
    if (!ReadFileUtf8(path, text))
    {
        err = L"无法读取配置文件: " + path;
        return false;
    }

    size_t pos = 0;
    int lineNo = 0;
    while (pos <= text.size())
    {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? text.substr(pos)
                                                       : text.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? text.size() + 1 : nl + 1;
        ++lineNo;

        line = TrimW(line);
        if (line.empty() || line[0] == L';' || line[0] == L'#' || line[0] == L'[')
            continue;

        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos)
            continue;

        std::wstring key = TrimW(line.substr(0, eq));
        std::wstring value = TrimW(line.substr(eq + 1));
        if (key.empty())
            continue;

        std::wstring keyError;
        if (!ApplyConfigKey(key, value, opt, keyError))
        {
            wchar_t prefix[512];
            swprintf_s(prefix, L"%s 第 %d 行: ", path.c_str(), lineNo);
            err = std::wstring(prefix) + keyError;
            return false;
        }
    }
    return true;
}

bool ParseCommandLine(int argc, wchar_t** argv, Options& opt, std::wstring& err)
{
    bool afterDashes = false;
    bool cliExes = false;

    // Pass 1: config path / help / version / run.
    for (int i = 1; i < argc; ++i)
    {
        std::wstring arg = argv[i];
        // Everything after -- belongs to the target, including --help/--config.
        if (arg == L"--")
            break;
        if (arg == L"run")
            opt.runMode = true;
        else if (arg == L"--config" || arg == L"-c")
        {
            if (i + 1 >= argc)
            {
                err = L"--config 缺少参数";
                return false;
            }
            opt.configPath = argv[++i];
        }
        else if (arg == L"--help" || arg == L"-h" || arg == L"/?")
            opt.help = true;
        else if (arg == L"--version")
            opt.version = true;
    }

    if (opt.help || opt.version)
        return true;

    if (opt.configPath.empty())
    {
        std::wstring exePath;
        std::wstring exeDir;
        if (TsGetModulePath(nullptr, exePath) && TsGetDirectoryOf(exePath, exeDir))
        {
            std::wstring def = TsJoinPath(exeDir, L"config.ini");
            if (TsFileExists(def))
                opt.configPath = def;
        }
    }
    if (!opt.configPath.empty())
    {
        if (!TsFileExists(opt.configPath))
        {
            err = L"配置文件不存在: " + opt.configPath;
            return false;
        }
        if (!LoadConfigFile(opt.configPath, opt, err))
            return false;
    }

    // Pass 2: command line overrides.
    for (int i = 1; i < argc; ++i)
    {
        std::wstring arg = argv[i];
        if (afterDashes)
        {
            if (!opt.command.empty())
                opt.command += L' ';
            opt.command += QuoteArg(arg);
            continue;
        }
        if (arg == L"--")
        {
            afterDashes = true;
            continue;
        }
        if (arg == L"run" || arg == L"--version")
            continue;
        if (arg == L"--help" || arg == L"-h" || arg == L"/?")
        {
            opt.help = true;
            continue;
        }
        if (arg == L"--config" || arg == L"-c")
        {
            if (i + 1 < argc)
                ++i;
            continue;
        }
        if (arg == L"--dir" || arg == L"-d")
        {
            if (i + 1 >= argc)
            {
                err = L"--dir 缺少参数";
                return false;
            }
            opt.watchDir = argv[++i];
            opt.watchExes.clear();
            cliExes = false;
            continue;
        }
        if (arg == L"--exe")
        {
            if (i + 1 >= argc || !argv[i + 1][0]) { err = L"--exe 缺少文件路径"; return false; }
            if (!cliExes) { opt.watchExes.clear(); cliExes = true; }
            opt.watchDir.clear();
            opt.watchExes.push_back(argv[++i]);
            continue;
        }
        if (arg == L"--time" || arg == L"-t")
        {
            if (i + 1 >= argc)
            {
                err = L"--time 缺少参数";
                return false;
            }
            opt.targetTime = argv[++i];
            continue;
        }
        if (arg == L"--mode" || arg == L"-m")
        {
            if (i + 1 >= argc || !ParseModeValue(argv[i + 1], &opt.mode))
            {
                err = L"--mode 只能是 offset 或 freeze";
                return false;
            }
            ++i;
            continue;
        }
        if (arg == L"--interval")
        {
            if (i + 1 >= argc)
            {
                err = L"--interval 缺少参数";
                return false;
            }
            int ms = 0;
            if (!ParseNumber(argv[++i], 1, 5000, &ms))
            {
                err = L"--interval 应在 1 到 5000 之间";
                return false;
            }
            opt.pollMs = ms;
            continue;
        }
        if (arg == L"--no-children")
        {
            opt.flags &= ~kTsFlagIncludeChildren;
            continue;
        }
        if (arg == L"--children")
        {
            opt.flags |= kTsFlagIncludeChildren;
            continue;
        }
        if (arg == L"--delay")
        {
            if (i + 1 >= argc)
            {
                err = L"--delay 缺少参数";
                return false;
            }
            int ms = 0;
            if (!ParseNumber(argv[++i], 0, 120000, &ms))
            {
                err = L"--delay 应在 0 到 120000 之间";
                return false;
            }
            opt.delayMs = ms;
            continue;
        }
        if (arg == L"--max-injections" || arg == L"--max")
        {
            if (i + 1 >= argc)
            {
                err = L"--max-injections 缺少参数";
                return false;
            }
            int count = 0;
            if (!ParseNumber(argv[++i], 0, INT_MAX, &count))
            {
                err = L"--max-injections 不能为负数";
                return false;
            }
            opt.maxInjections = count;
            continue;
        }
        if (arg == L"--log")
        {
            if (i + 1 >= argc)
            {
                err = L"--log 缺少参数";
                return false;
            }
            opt.logPath = argv[++i];
            continue;
        }
        if (arg == L"--log-level")
        {
            if (i + 1 >= argc)
            {
                err = L"--log-level 缺少参数";
                return false;
            }
            int level = 0;
            if (!ParseNumber(argv[++i], 0, 2, &level))
            {
                err = L"--log-level must be 0, 1 or 2";
                return false;
            }
            opt.logLevel = (uint32_t)level;
            continue;
        }
        if (arg == L"--wait")
        {
            opt.waitExit = true;
            continue;
        }
        if (arg == L"--quiet")
        {
            opt.logLevel = 0;
            continue;
        }
        if (!arg.empty() && arg[0] == L'-')
        {
            err = L"未知参数: " + arg;
            return false;
        }
        err = L"多余的参数: " + arg + L"（启动程序的参数请放在 -- 之后）";
        return false;
    }
    return true;
}

void PrintUsage()
{
    LogLine(L"用法:");
    LogLine(L"  TimeShift.exe [监控选项]                     持续监控目录，自动注入新启动的 exe");
    LogLine(L"  TimeShift.exe run [选项] -- <exe> [参数...]   直接启动一个程序并注入");
    LogLine(L"");
    LogLine(L"监控选项:");
    LogLine(L"  --exe <文件>          精确监控 EXE，可重复指定多个文件");
    LogLine(L"  --dir <目录>          要监控的目录");
    LogLine(L"  --time <时间>         目标时间，如 \"2020-01-01 10:00:00\"（本地时间）");
    LogLine(L"                        加 \" UTC\" 后缀或末尾 Z 表示 UTC");
    LogLine(L"  --mode offset|freeze  offset=时间继续流逝（默认），freeze=冻结在该时刻");
    LogLine(L"  --interval <毫秒>     进程轮询间隔，默认 10");
    LogLine(L"  --delay <毫秒>        检测到新进程后延时多久再注入，默认 0");
    LogLine(L"  --max-injections <N>  成功注入 N 个进程后自动停止监控，默认 0 表示不限");
    LogLine(L"  --no-children         不向子进程传播");
    LogLine(L"  --log <文件>          日志文件");
    LogLine(L"  --log-level 0|1|2     日志级别，2 会为每个目标进程写 hook 日志到 TEMP\\TimeShift");
    LogLine(L"  --wait                run 模式下等待目标进程退出");
    LogLine(L"  --config <文件>       配置文件，默认使用 exe 同目录的 config.ini");
    LogLine(L"");
    LogLine(L"示例:");
    LogLine(L"  TimeShift.exe --dir D:\\Test --time \"2020-01-01 10:00:00\"");
    LogLine(L"  TimeShift.exe run --time \"2020-01-01 10:00:00\" -- D:\\Test\\app.exe");
}

// ------------------------------------------------------------------ runs ---

bool BuildConfig(const Options& opt, const std::wstring& watchDir, TsConfig* cfg,
                 std::wstring* error)
{
    int64_t target = 0;
    if (!TsParseTargetTime(opt.targetTime, &target, error))
        return false;

    *cfg = TsConfig();
    cfg->magic          = TS_MAGIC;
    cfg->version        = TS_VERSION;
    cfg->mode           = opt.mode;
    cfg->flags          = opt.flags;
    cfg->logLevel       = opt.logLevel;
    cfg->targetUtc100ns = target;
    cfg->delta100ns     = target - TsNowUtc100ns();
    wcsncpy_s(cfg->watchDir, watchDir.c_str(), _TRUNCATE);
    wcsncpy_s(cfg->targetTimeText, opt.targetTime.c_str(), _TRUNCATE);
    return true;
}

void PrintBanner(const std::wstring& dir, const TsConfig& cfg, const Options& opt)
{
    int64_t target = cfg.targetUtc100ns;
    LogLine(L"================================================================");
    LogLine(L"  TimeShift - 目录进程时间虚拟化");
    if (opt.watchExes.empty()) LogLine(L"  监控目录 : %s", dir.c_str());
    else for (const auto& file : opt.watchExes) LogLine(L"  监控 EXE : %s", file.c_str());
    LogLine(L"  目标时间 : %s (本地) = %s (UTC)",
            TsFormatLocal(target).c_str(), TsFormatUtc(target).c_str());
    LogLine(L"  模式     : %s", cfg.mode == kTsModeFreeze
                                    ? L"freeze - 时间冻结在目标时刻"
                                    : L"offset - 从目标时刻起继续正常流逝");
    LogLine(L"  子进程   : %s", (cfg.flags & kTsFlagIncludeChildren) ? L"跟随注入" : L"不处理");
    LogLine(L"  轮询间隔 : %d ms", opt.pollMs);
    if (opt.delayMs > 0)
        LogLine(L"  延时注入 : %d ms（检测到新进程后延时再注入）", opt.delayMs);
    if (opt.maxInjections > 0)
        LogLine(L"  注入上限 : %d 个（达到后自动停止监控）", opt.maxInjections);
    LogLine(L"  按 Ctrl+C 退出");
    LogLine(L"================================================================");
}

int RunMonitor(const Options& opt)
{
    std::wstring dir;
    if (opt.watchExes.empty() && (!TsNormalizeDir(opt.watchDir, dir) || !TsIsDirectory(dir)))
    {
        LogLine(L"监控目录不存在: %s", opt.watchDir.c_str());
        return 3;
    }

    std::wstring err;
    TsInjectionPaths paths;
    if (!TsResolveInjectionPaths(nullptr, &paths, &err))
    {
        LogLine(L"%s", err.c_str());
        return 3;
    }
    if (!TsFileExists(paths.hook32) || !TsFileExists(paths.inject32))
        LogLine(L"提示: 缺少 32 位组件，x86 目标将无法注入");

    TsConfig cfg;
    if (!BuildConfig(opt, dir, &cfg, &err))
    {
        LogLine(L"目标时间无效: %s", err.c_str());
        return 3;
    }

    PrintBanner(dir, cfg, opt);

    TsEngine engine;
    TsEngineOptions engineOptions;
    engineOptions.watchDir = dir;
    engineOptions.watchExes = opt.watchExes;
    engineOptions.cfg = cfg;
    engineOptions.pollMs = opt.pollMs;
    engineOptions.delayMs = opt.delayMs;
    engineOptions.maxInjections = opt.maxInjections;
    engineOptions.paths = paths;

    if (!engine.Start(engineOptions,
                      [](const std::wstring& line) { LogLine(L"%s", line.c_str()); },
                      &err))
    {
        LogLine(L"启动监控失败: %s", err.c_str());
        return 3;
    }

    while (InterlockedCompareExchange(&g_stop, 0, 0) == 0 && !engine.Finished())
        Sleep(100);

    const bool limitReached =
        InterlockedCompareExchange(&g_stop, 0, 0) == 0 && engine.Finished();
    engine.Stop();

    if (limitReached)
        LogLine(L"已达到注入上限，自动停止监控。");
    LogLine(L"监控结束：成功注入 %ld 个，失败 %ld 个", engine.InjectedCount(), engine.FailedCount());
    return 0;
}

int RunOnce(const Options& opt)
{
    std::wstring dir;
    if (!TsNormalizeDir(opt.watchDir, dir))
        dir = opt.watchDir;

    std::wstring err;
    TsInjectionPaths paths;
    if (!TsResolveInjectionPaths(nullptr, &paths, &err))
    {
        LogLine(L"%s", err.c_str());
        return 3;
    }

    TsConfig cfg;
    if (!BuildConfig(opt, dir, &cfg, &err))
    {
        LogLine(L"目标时间无效: %s", err.c_str());
        return 3;
    }

    std::vector<wchar_t> command(opt.command.begin(), opt.command.end());
    command.push_back(L'\0');

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED,
                        nullptr, nullptr, &si, &pi))
    {
        LogLine(L"启动失败: %s", TsFormatError(GetLastError()).c_str());
        return 4;
    }

    bool is32 = false;
    if (!TsIsProcess32Bit(pi.hProcess, &is32))
        is32 = false;

    std::wstring reason;
    bool ok = TsInjectProcessNow(pi.hProcess, pi.dwProcessId, is32, cfg, paths, &reason);
    ResumeThread(pi.hThread);

    if (ok)
        LogLine(L"[+] PID %lu 已注入 (%s)", (unsigned long)pi.dwProcessId, is32 ? L"x86" : L"x64");
    else
        LogLine(L"[-] PID %lu 注入失败：%s", (unsigned long)pi.dwProcessId, reason.c_str());

    if (opt.waitExit)
        WaitForSingleObject(pi.hProcess, INFINITE);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok ? 0 : 5;
}

BOOL WINAPI ControlHandler(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT)
    {
        InterlockedExchange(&g_stop, 1);
        return TRUE;
    }
    return FALSE;
}
} // namespace

int wmain(int argc, wchar_t** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCtrlHandler(ControlHandler, TRUE);

    Options opt;
    std::wstring err;
    if (!ParseCommandLine(argc, argv, opt, err))
    {
        LogLine(L"参数错误: %s", err.c_str());
        PrintUsage();
        return 2;
    }

    if (opt.help)
    {
        PrintUsage();
        return 0;
    }
    if (opt.version)
    {
        LogLine(L"TimeShift 1.1.1 (%s)", sizeof(void*) == 8 ? L"x64" : L"x86");
        return 0;
    }

    if (opt.runMode)
    {
        if (opt.command.empty())
        {
            LogLine(L"run 模式需要 -- <exe> [参数...]");
            return 2;
        }
    }
    else if ((opt.watchDir.empty() && opt.watchExes.empty()) || opt.targetTime.empty())
    {
        LogLine(L"缺少 --dir/--exe 或 --time，也可以在 config.ini 中配置");
        PrintUsage();
        return 2;
    }

    if (!opt.logPath.empty())
    {
        g_logFile = _wfsopen(opt.logPath.c_str(), L"ab", _SH_DENYWR);
    }

    int result = opt.runMode ? RunOnce(opt) : RunMonitor(opt);

    if (g_logFile)
    {
        fclose(g_logFile);
        g_logFile = nullptr;
    }
    return result;
}
