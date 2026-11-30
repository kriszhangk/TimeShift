// TimeShift - DLL injection helpers.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <string>

bool TsEnablePrivilege(const wchar_t* name);

// True when the target process is 32-bit (WOW64) as seen from a 64-bit caller.
bool TsIsProcess32Bit(HANDLE hProcess, bool* is32);

// Classic CreateRemoteThread(LoadLibraryW) injection.  The caller and the target
// must have the same bitness.
bool TsInjectDllIntoProcess(HANDLE hProcess, const std::wstring& dllPath, DWORD timeoutMs);

std::wstring TsFormatError(DWORD code);
