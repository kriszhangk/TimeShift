// TimeShift - import address table hook engine.
//
// Instead of patching code (fragile, needs an instruction length disassembler)
// every loaded module's IAT is scanned and entries that currently point to one
// of the time APIs are redirected to our replacement.  The original address is
// remembered so wrappers can still call through when needed.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <stddef.h>

struct TsApiTarget
{
    const char*           name;         // exported name, e.g. "GetLocalTime"
    void*                 replacement;  // our function
    const wchar_t* const* dlls;         // null terminated list of provider DLLs
};

// Store the table (must outlive the process) and resolve the original pointers.
void  TsIatInit(HMODULE self, const TsApiTarget* targets, size_t count);

// Patch every currently loaded module.  Cheap and idempotent; called on start
// and whenever a new DLL got loaded.
void  TsIatPatchAll();

// Original implementation of `name` (first provider found), or nullptr.
void* TsIatRealAddress(const char* name);

// Table with GetProcAddress / LoadLibrary* hooks (owned by this module).
const TsApiTarget* TsIatSelfTargets(size_t* count);

FARPROC WINAPI TsIatHookGetProcAddress(HMODULE module, LPCSTR name);
HMODULE WINAPI TsIatHookLoadLibraryW(LPCWSTR name);
HMODULE WINAPI TsIatHookLoadLibraryA(LPCSTR name);
HMODULE WINAPI TsIatHookLoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags);
HMODULE WINAPI TsIatHookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags);
