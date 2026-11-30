// Tiny screenshot helper for UI verification (not part of the shipped tool).
// usage: shot.exe <process-exe-name> <output.bmp>
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace
{
struct FindContext
{
    DWORD  pids[64];
    int    pidCount;
    HWND   result;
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
        wprintf(L"usage: shot.exe <process-exe-name> <out.bmp>\n");
        return 2;
    }

    FindContext ctx = {};
    HWND hwnd = nullptr;
    if (CollectPids(argv[1], &ctx) == 0)
    {
        // Fall back to a window class ("#32770") or an exact title.  Toolhelp
        // can be restricted in sandboxed sessions and non-ASCII command line
        // arguments are not always preserved.
        if (argv[1][0] == L'#')
            hwnd = FindWindowW(argv[1] + 1, nullptr);
        else
            hwnd = FindWindowW(nullptr, argv[1]);
        if (!hwnd)
        {
            wprintf(L"process/window not found: %s\n", argv[1]);
            return 3;
        }
    }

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

    RECT rc = {};
    GetWindowRect(hwnd, &rc);
    int width = rc.right - rc.left;
    int height = rc.bottom - rc.top;
    if (width <= 0 || height <= 0)
        return 5;

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ old = SelectObject(mem, bitmap);

    if (!PrintWindow(hwnd, mem, 2 /* PW_RENDERFULLCONTENT */))
        BitBlt(mem, 0, 0, width, height, screen, rc.left, rc.top, SRCCOPY);
    SelectObject(mem, old);

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    DWORD imageSize = (DWORD)(width * height * 4);
    BYTE* pixels = (BYTE*)malloc(imageSize);
    if (!pixels)
        return 6;

    GetDIBits(mem, bitmap, 0, (UINT)height, pixels, &info, DIB_RGB_COLORS);

    BITMAPFILEHEADER fileHeader = {};
    fileHeader.bfType = 0x4D42;
    fileHeader.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fileHeader.bfSize = fileHeader.bfOffBits + imageSize;

    FILE* file = nullptr;
    if (_wfopen_s(&file, argv[2], L"wb") != 0 || !file)
        return 7;
    fwrite(&fileHeader, sizeof(fileHeader), 1, file);
    fwrite(&info.bmiHeader, sizeof(BITMAPINFOHEADER), 1, file);
    fwrite(pixels, imageSize, 1, file);
    fclose(file);

    free(pixels);
    DeleteObject(bitmap);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    wprintf(L"captured %dx%d -> %s\n", width, height, argv[2]);
    return 0;
}
