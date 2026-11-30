// TimeShift - shared definitions between injector, monitor and hook DLL.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

#define TS_MAGIC   0x54485354u   // 'TSHT'
#define TS_VERSION 1u

enum TsMode : uint32_t
{
    kTsModeOffset = 0u,   // fake = real + delta  (clock keeps running from target)
    kTsModeFreeze = 1u    // fake = target        (clock frozen)
};

enum TsFlags : uint32_t
{
    kTsFlagIncludeChildren = 0x00000001u
};

// Handed to the hook DLL through a named shared memory section.  Must keep the
// exact same layout for 32-bit and 64-bit processes: fixed width types only,
// no pointers, explicitly packed.
#pragma pack(push, 8)
struct TsConfig
{
    uint32_t magic;
    uint32_t version;
    uint32_t mode;
    uint32_t flags;
    int64_t  targetUtc100ns;   // requested instant, UTC, 100ns since 1601-01-01
    int64_t  delta100ns;       // targetUtc100ns - real time when the monitor started
    uint32_t logLevel;         // 0 = quiet, 1 = normal, 2 = verbose (per-process hook log)
    uint32_t reserved;
    wchar_t  watchDir[512];
    wchar_t  targetTimeText[64];
};
#pragma pack(pop)

static_assert(sizeof(TsConfig) == 1192, "TsConfig layout must match between x86 and x64");

void   TsMakeConfigMappingName(wchar_t* buf, size_t cch, DWORD pid);
void   TsMakeReadyEventName(wchar_t* buf, size_t cch, DWORD pid);

// Creates (or re-creates) "Local\TimeShiftCfg.<pid>" and fills it with cfg.
// The returned handle must stay open until the hook DLL has read the config.
HANDLE TsCreateConfigMapping(DWORD pid, const TsConfig& cfg);

// Called inside the injected process: reads the config prepared for this pid.
bool   TsReadOwnConfig(TsConfig& cfg);

// Called by the hook DLL once the hooks are installed.
void   TsSignalReady();

bool         TsGetModulePath(HMODULE mod, std::wstring& out);
bool         TsGetDirectoryOf(const std::wstring& path, std::wstring& dir);
std::wstring TsBaseNameOf(const std::wstring& path);
std::wstring TsJoinPath(const std::wstring& dir, const wchar_t* leaf);
bool         TsFileExists(const std::wstring& path);

// Absolute path with no trailing separator (root "C:\" kept as is).
bool         TsNormalizeDir(const std::wstring& path, std::wstring& out);
bool         TsIsDirectory(const std::wstring& path);

// True when `image` lives inside `dir` (case-insensitive, path-boundary aware).
bool         TsPathUnderDir(const std::wstring& image, const std::wstring& dir);

// Validates an existing .exe and resolves its absolute, long, final path.
bool TsNormalizeExePath(const std::wstring& path, std::wstring& out);
// File targets take precedence over the directory; comparisons use full paths.
bool TsMatchesTarget(const std::wstring& image, const std::wstring& dir,
                     const std::vector<std::wstring>& files);
// The GUI uses | (not a valid Windows filename character) as its list separator.
std::vector<std::wstring> TsSplitExeList(const std::wstring& text);
std::wstring TsJoinExeList(const std::vector<std::wstring>& files);

bool         TsReadTextFileUtf8(const std::wstring& path, std::wstring& out);
bool         TsWriteTextFileUtf8(const std::wstring& path, const std::wstring& text);

// Locates a companion file (hook DLL / helper exe) next to `self`, also looking
// into the sibling bin\x86 or bin\x64 directory.
bool         TsResolveToolFile(HMODULE self, const wchar_t* fileName, std::wstring& out);
