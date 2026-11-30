// Tiny UI click helper for automated checks (not part of the shipped tool).
// usage: click.exe <process-exe-name> <control-id>
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#pragma comment(lib, "user32.lib")

namespace
{
struct FindContext
{
    DWORD pids[64];
    int   pidCount;
    HWND  result;
};

BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM param)
{
    FindContext* ctx = (FindContext*)param;
    if (!IsWindowVisible(hwnd))
        return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    for (int i = 0; i < ctx->pidCount; ++i)
    {
        if (ctx->pids[i] == pid)
        {
            wchar_t title[256] = {};
            GetWindowTextW(hwnd, title, 255);
            if (title[0] != L'\0')
            {
                ctx->result = hwnd;
                return FALSE;
            }
        }
    }
    return TRUE;
}

int CollectPids(const wchar_t* exeName, FindContext* ctx)
{
    ctx->pidCount = 0;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return 0;

    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry))
    {
        do
        {
            if (_wcsicmp(entry.szExeFile, exeName) == 0 && ctx->pidCount < 64)
                ctx->pids[ctx->pidCount++] = entry.th32ProcessID;
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return ctx->pidCount;
}
} // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc < 3)
    {
        wprintf(L"usage: click.exe <process-exe-name> <control-id>\n");
        return 2;
    }

    FindContext ctx = {};
    if (CollectPids(argv[1], &ctx) == 0)
    {
        wprintf(L"process not running: %s\n", argv[1]);
        return 3;
    }

    HWND hwnd = nullptr;
    for (int attempt = 0; attempt < 20 && !hwnd; ++attempt)
    {
        ctx.result = nullptr;
        EnumWindows(EnumWindowsProc, (LPARAM)&ctx);
        hwnd = ctx.result;
        if (!hwnd)
            Sleep(100);
    }
    if (!hwnd)
    {
        wprintf(L"window not found\n");
        return 4;
    }

    int controlId = _wtoi(argv[2]);
    HWND control = GetDlgItem(hwnd, controlId);
    if (!control)
    {
        wprintf(L"control %d not found\n", controlId);
        return 5;
    }

    // PostMessage, not SendMessage: a button handler may open a modal dialog
    // (e.g. the folder picker) and SendMessage would block until it closes.
    PostMessageW(control, BM_CLICK, 0, 0);
    wprintf(L"clicked control %d\n", controlId);
    return 0;
}
