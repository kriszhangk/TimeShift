// Integrity-level inspector for diagnostics (not part of the shipped tool).
// usage:
//   il.exe                     -> current process
//   il.exe --pid <pid>         -> another process
//   il.exe --path <path>       -> file/directory mandatory label
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")

namespace
{
const wchar_t* LevelName(DWORD rid)
{
    if (rid >= SECURITY_MANDATORY_PROTECTED_PROCESS_RID)
        return L"Protected";
    if (rid >= SECURITY_MANDATORY_SYSTEM_RID)
        return L"System";
    if (rid >= SECURITY_MANDATORY_HIGH_RID)
        return L"High";
    if (rid >= SECURITY_MANDATORY_MEDIUM_RID)
        return L"Medium";
    if (rid >= SECURITY_MANDATORY_LOW_RID)
        return L"Low";
    return L"Untrusted";
}

bool LevelFromSid(PSID sid, DWORD* rid)
{
    if (!sid)
        return false;
    BYTE* count = GetSidSubAuthorityCount(sid);
    if (!count || *count == 0)
        return false;
    DWORD* value = GetSidSubAuthority(sid, (DWORD)(*count - 1));
    if (!value)
        return false;
    *rid = *value;
    return true;
}

void PrintToken(HANDLE process, const wchar_t* label)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token))
    {
        wprintf(L"%s: OpenProcessToken failed: %lu\n", label, GetLastError());
        return;
    }

    TOKEN_ELEVATION elevation = {};
    DWORD size = sizeof(elevation);
    bool elevated = false;
    if (GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size))
        elevated = elevation.TokenIsElevated != 0;

    BYTE buffer[512] = {};
    DWORD rid = 0;
    if (GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof(buffer), &size))
    {
        TOKEN_MANDATORY_LABEL* labelInfo = (TOKEN_MANDATORY_LABEL*)buffer;
        LevelFromSid(labelInfo->Label.Sid, &rid);
    }

    wprintf(L"%s: integrity=%s (0x%lx) elevated=%s\n", label, LevelName(rid), rid,
            elevated ? L"yes" : L"no");
    CloseHandle(token);
}

bool PrintPathLabel(const wchar_t* path)
{
    PSID sid = nullptr;
    PACL sacl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    DWORD result = GetNamedSecurityInfoW((LPWSTR)path, SE_FILE_OBJECT, LABEL_SECURITY_INFORMATION,
                                         nullptr, nullptr, nullptr, &sacl, &descriptor);
    if (result != ERROR_SUCCESS)
    {
        wprintf(L"path %s: GetNamedSecurityInfo failed: %lu\n", path, result);
        return false;
    }

    DWORD rid = 0;
    bool found = false;
    if (sacl)
    {
        for (WORD i = 0; i < sacl->AceCount && !found; ++i)
        {
            LPVOID ace = nullptr;
            if (!GetAce(sacl, i, &ace))
                continue;
            ACE_HEADER* header = (ACE_HEADER*)ace;
            if (header->AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE)
                continue;
            SYSTEM_MANDATORY_LABEL_ACE* label = (SYSTEM_MANDATORY_LABEL_ACE*)ace;
            found = LevelFromSid((PSID)&label->SidStart, &rid);
        }
    }

    if (found)
        wprintf(L"path %s: integrity=%s (0x%lx)\n", path, LevelName(rid), rid);
    else
        wprintf(L"path %s: no explicit label (inherits Medium)\n", path);

    if (descriptor)
        LocalFree(descriptor);
    return found;
}
} // namespace

int wmain(int argc, wchar_t** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if (wcscmp(argv[i], L"--pid") == 0 && i + 1 < argc)
        {
            DWORD pid = (DWORD)_wtoi(argv[++i]);
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!process)
            {
                wprintf(L"pid %lu: OpenProcess failed: %lu\n", pid, GetLastError());
                continue;
            }
            wchar_t label[64];
            swprintf_s(label, L"pid %lu", pid);
            PrintToken(process, label);
            CloseHandle(process);
        }
        else if (wcscmp(argv[i], L"--path") == 0 && i + 1 < argc)
        {
            PrintPathLabel(argv[++i]);
        }
    }

    PrintToken(GetCurrentProcess(), L"self");
    return 0;
}
