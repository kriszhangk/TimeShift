// TimeShift GUI - pick a directory and a target time, start/stop monitoring.
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>

#include "resource.h"
#include "ts_common.h"
#include "ts_engine.h"
#include "ts_time.h"

#include <stdarg.h>
#include <stdio.h>
#include <share.h>
#include <stdlib.h>
#include <math.h>
#include <wchar.h>

#include <string>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' " \
                        "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' " \
                        "language='*'\"")

namespace
{
const UINT kAppendLogMessage = WM_APP + 2;
const UINT kScreenshotMessage = WM_APP + 3;
const UINT_PTR kStatusTimer = 1;
const UINT_PTR kThemeTimer = 2;

struct Palette
{
    COLORREF bg, panel, border, text, label, hint, status;
    COLORREF accent, accentDown, accentHover, onAccent;
    COLORREF fieldBg, fieldBorder, fieldText;
    COLORREF btnBorder, btnHover, btnHoverBorder, btnPressed;
    COLORREF btnDisabledFill, btnDisabledBorder, btnDisabledText;
    COLORREF choiceBorder, choiceBorderDisabled, choiceFillDisabled;
    COLORREF closeHover, glyph, shadow1, shadow2, logDivider;
    COLORREF pillIdleBg, pillIdleFg, pillIdleDot;
    COLORREF pillRunBg, pillRunFg, pillRunDot;
    COLORREF btnPrimaryDisabled;
    COLORREF logText;
    COLORREF formCard;
    COLORREF formCardBorder;
};

const Palette kLightPalette = {
    RGB(0xF6, 0xF7, 0xF9), RGB(0xFF, 0xFF, 0xFF), RGB(0xE3, 0xE7, 0xEE),
    RGB(0x24, 0x2B, 0x36), RGB(0x4B, 0x53, 0x60), RGB(0x8A, 0x91, 0x9C),
    RGB(0x6B, 0x73, 0x80),
    RGB(0x2F, 0x6F, 0xED), RGB(0x25, 0x5A, 0xC4), RGB(0x3B, 0x7B, 0xF5),
    RGB(0xFF, 0xFF, 0xFF),
    RGB(0xFF, 0xFF, 0xFF), RGB(0xC9, 0xD1, 0xDC), RGB(0x24, 0x2B, 0x36),
    RGB(0xD7, 0xDC, 0xE4), RGB(0xF7, 0xF9, 0xFC), RGB(0xC9, 0xD0, 0xDA),
    RGB(0xF0, 0xF3, 0xF8), RGB(0xF7, 0xF8, 0xFA), RGB(0xD7, 0xDC, 0xE4),
    RGB(0xA8, 0xAE, 0xB8),
    RGB(0xB7, 0xC0, 0xCC), RGB(0xC9, 0xCF, 0xD8), RGB(0xF2, 0xF4, 0xF7),
    RGB(0xE8, 0x11, 0x23), RGB(0x4B, 0x55, 0x63), RGB(0xE9, 0xEC, 0xF2),
    RGB(0xF2, 0xF4, 0xF7), RGB(0xEC, 0xEF, 0xF4),
    RGB(0xED, 0xF0, 0xF4), RGB(0x5B, 0x63, 0x71), RGB(0x9A, 0xA3, 0xB0),
    RGB(0xE7, 0xF6, 0xEC), RGB(0x18, 0x76, 0x48), RGB(0x2B, 0xA5, 0x6E),
    RGB(0xC9, 0xD4, 0xE8),
    RGB(0x2B, 0x33, 0x40),
    RGB(0xFA, 0xFB, 0xFD), RGB(0xE4, 0xE8, 0xEF)};

const Palette kDarkPalette = {
    RGB(0x17, 0x1A, 0x1F), RGB(0x21, 0x25, 0x2C), RGB(0x32, 0x38, 0x43),
    RGB(0xE8, 0xEB, 0xF0), RGB(0xC3, 0xCA, 0xD4), RGB(0x8B, 0x94, 0xA3),
    RGB(0xA0, 0xA8, 0xB5),
    RGB(0x5B, 0x9B, 0xFF), RGB(0x4A, 0x85, 0xE8), RGB(0x74, 0xAC, 0xFF),
    RGB(0xFF, 0xFF, 0xFF),
    RGB(0x1B, 0x1F, 0x25), RGB(0x3A, 0x42, 0x4F), RGB(0xE8, 0xEB, 0xF0),
    RGB(0x3A, 0x42, 0x4F), RGB(0x2A, 0x30, 0x38), RGB(0x4A, 0x55, 0x67),
    RGB(0x26, 0x2B, 0x33), RGB(0x27, 0x2C, 0x35), RGB(0x3A, 0x42, 0x4F),
    RGB(0x96, 0xA0, 0xB0),
    RGB(0x4A, 0x55, 0x67), RGB(0x3A, 0x42, 0x4F), RGB(0x27, 0x2C, 0x35),
    RGB(0xE8, 0x11, 0x23), RGB(0xAE, 0xB6, 0xC2), RGB(0x12, 0x15, 0x1A),
    RGB(0x1A, 0x1E, 0x24), RGB(0x2E, 0x34, 0x40),
    RGB(0x2A, 0x2F, 0x38), RGB(0xA6, 0xAF, 0xBE), RGB(0x6E, 0x77, 0x87),
    RGB(0x1C, 0x3A, 0x2C), RGB(0x7B, 0xD3, 0xA5), RGB(0x3F, 0xBF, 0x84),
    RGB(0x2C, 0x3A, 0x55),
    RGB(0xC9, 0xD1, 0xDD),
    RGB(0x1E, 0x22, 0x2A), RGB(0x2A, 0x31, 0x3C)};

Palette g_pal = kLightPalette;
struct GuiState
{
    HWND             dialog = nullptr;
    TsEngine         engine;
    bool             running = false;
    bool             freeze = false;
    bool             elevated = false;
    DWORD            integrityRid = 0;
    std::wstring     exeDir;
    std::wstring     exePath;
    TsInjectionPaths paths;
    std::wstring     pathsError;
    std::wstring     logPath;
    FILE*            logFile = nullptr;
    TsConfig         cfg = {};
    int64_t          targetUtc = 0;
    int64_t          startUtc = 0;

    HFONT            baseFont = nullptr;
    HFONT            titleFont = nullptr;
    HFONT            subFont = nullptr;
    HFONT            hintFont = nullptr;
    HFONT            smallFont = nullptr;
    HFONT            logFont = nullptr;
    HBRUSH           bgBrush = nullptr;
    HBRUSH           whiteBrush = nullptr;
    HBRUSH           fieldBrush = nullptr;
    int              unitX = 4;   // pixels per 4 dialog units
    int              unitY = 8;   // pixels per 8 dialog units
    int              layoutWidth = 0;
    int              layoutHeight = 0;
    std::wstring     screenshotPath;
    bool             uiReady = false;
    bool             themeDark = false;
    bool             themeExplicit = false;
    HWND             tooltip = nullptr;
    Palette          tweenFrom = kLightPalette;
    Palette          tweenTo = kLightPalette;
    DWORD            tweenStart = 0;
    bool             tweening = false;
    HICON            folderIcon = nullptr;
    HICON            iconBig = nullptr;
    HICON            iconSmall = nullptr;

    int              focusField = 0;
};

GuiState g;

struct CliOptions
{
    std::wstring dir;
    std::vector<std::wstring> exes;
    std::wstring time;
    uint32_t     mode = kTsModeOffset;
    int          interval = 0;
    bool         hasMode = false;
    bool         hasChildren = false;
    bool         children = true;
    bool         autostart = false;
    bool         noHandoff = false;
    int          delayMs = -1;
    int          maxInjections = -1;
    int          screenshotDelayMs = 0;
    std::wstring iconPreview;
    int          simulateAvail = 0;
};

CliOptions g_cli;

// ---------------------------------------------------------------- helpers ---

std::wstring TrimW(const std::wstring& s)
{
    size_t b = s.find_first_not_of(L" \t\r\n");
    if (b == std::wstring::npos)
        return std::wstring();
    size_t e = s.find_last_not_of(L" \t\r\n");
    return s.substr(b, e - b + 1);
}

struct PrivilegeInfo
{
    bool  elevated = false;
    DWORD integrityRid = 0;
};

PrivilegeInfo QueryPrivilege()
{
    PrivilegeInfo info;

    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return info;

    TOKEN_ELEVATION elevation = {};
    DWORD size = sizeof(elevation);
    if (GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size))
        info.elevated = elevation.TokenIsElevated != 0;

    BYTE buffer[512] = {};
    if (GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof(buffer), &size))
    {
        TOKEN_MANDATORY_LABEL* label = (TOKEN_MANDATORY_LABEL*)buffer;
        if (label->Label.Sid)
        {
            BYTE* count = GetSidSubAuthorityCount(label->Label.Sid);
            if (count && *count > 0)
            {
                DWORD* rid = GetSidSubAuthority(label->Label.Sid, (DWORD)(*count - 1));
                if (rid)
                    info.integrityRid = *rid;
            }
        }
    }

    CloseHandle(token);
    return info;
}

std::wstring PrivilegeText()
{
    std::wstring level;
    if (g.integrityRid >= SECURITY_MANDATORY_HIGH_RID)
        level = L"高完整性";
    else if (g.integrityRid >= SECURITY_MANDATORY_MEDIUM_RID)
        level = L"中完整性";
    else
        level = L"低完整性（受限）";

    return std::wstring(g.elevated ? L"管理员" : L"标准用户") + L"，" + level;
}

std::wstring GetDlgText(HWND dlg, int id)
{
    HWND control = GetDlgItem(dlg, id);
    if (!control)
        return std::wstring();
    int len = GetWindowTextLengthW(control);
    if (len <= 0)
        return std::wstring();
    std::wstring text((size_t)len + 1, L'\0');
    GetWindowTextW(control, &text[0], len + 1);
    text.resize((size_t)len);
    return text;
}

void SetStatus(const std::wstring& text)
{
    if (g.dialog)
        SetDlgItemTextW(g.dialog, IDC_STATIC_STATUS, text.c_str());
}

void AppendLog(const std::wstring& text)
{
    if (!g.dialog)
        return;
    HWND edit = GetDlgItem(g.dialog, IDC_EDIT_LOG);
    if (!edit)
        return;

    SYSTEMTIME now = {};
    GetLocalTime(&now);

    wchar_t prefix[64];
    swprintf_s(prefix, L"[%02u:%02u:%02u] ", now.wHour, now.wMinute, now.wSecond);

    std::wstring line = prefix + text + L"\r\n";

    if (GetWindowTextLengthW(edit) > 400000)
        SetWindowTextW(edit, L"[日志过长，已清空]\r\n");

    SendMessageW(edit, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(edit, EM_REPLACESEL, FALSE, (LPARAM)line.c_str());
    SendMessageW(edit, EM_SCROLLCARET, 0, 0);

    if (g.logFile)
    {
        char utf8[16384];
        int bytes = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), utf8,
                                        (int)sizeof(utf8), nullptr, nullptr);
        if (bytes > 0)
        {
            fwrite(utf8, 1, (size_t)bytes, g.logFile);
            fflush(g.logFile);
        }
    }
}

void PostLog(const std::wstring& text)
{
    if (!g.dialog)
        return;
    std::wstring* copy = new std::wstring(text);
    if (!PostMessageW(g.dialog, kAppendLogMessage, 0, (LPARAM)copy))
        delete copy;
}

void UpdateStatusText()
{
    if (g.running)
    {
        int64_t elapsedSeconds = (TsNowUtc100ns() - g.startUtc) / 10000000;
        if (elapsedSeconds < 0)
            elapsedSeconds = 0;
        const long long hours = elapsedSeconds / 3600;
        const long long minutes = (elapsedSeconds / 60) % 60;
        const long long seconds = elapsedSeconds % 60;

        wchar_t buffer[512];
        swprintf_s(buffer, L"已运行 %02lld:%02lld:%02lld  ·  目标 %s  ·  已注入 %ld  ·  失败 %ld",
                   hours, minutes, seconds, TsFormatLocal(g.targetUtc).c_str(),
                   g.engine.InjectedCount(), g.engine.FailedCount());
        SetStatus(buffer);
    }
    else
    {
        SetStatus(L"就绪 · 选择目录或 EXE 并设置目标时间，然后点击「开始监控」");
    }
}

void InvalidateHeader();

void UpdateControls()
{
    const bool running = g.running;
    const int inputs[] = { IDC_EDIT_DIR, IDC_BTN_BROWSE, IDC_EDIT_DATE, IDC_EDIT_TIME,
                           IDC_CHK_FILES, IDC_CHK_CHILDREN, IDC_RADIO_OFFSET, IDC_RADIO_FREEZE,
                           IDC_EDIT_INTERVAL, IDC_EDIT_DELAY, IDC_EDIT_MAXINJECT,
                           IDC_BTN_START };
    for (int id : inputs)
        EnableWindow(GetDlgItem(g.dialog, id), !running);
    EnableWindow(GetDlgItem(g.dialog, IDC_BTN_STOP), running);
    EnableWindow(GetDlgItem(g.dialog, IDC_BTN_SELFTEST), running);
    EnableWindow(GetDlgItem(g.dialog, IDC_BTN_ELEVATE), !g.elevated);
    UpdateStatusText();
    InvalidateHeader();
}

// ---------------------------------------------------------------- drawing ---

HFONT MakeFont(int points, int weight, const wchar_t* face)
{
    HDC dc = GetDC(nullptr);
    int height = -MulDiv(points, GetDeviceCaps(dc, LOGPIXELSY), 72);
    ReleaseDC(nullptr, dc);
    return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

RECT DluRect(int x, int y, int width, int height)
{
    RECT rc = {};
    rc.left = x * g.unitX / 4;
    rc.top = y * g.unitY / 8;
    rc.right = (x + width) * g.unitX / 4;
    rc.bottom = (y + height) * g.unitY / 8;
    return rc;
}

void FillSolid(HDC dc, const RECT& rc, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}

void DrawRounded(HDC dc, const RECT& rc, int radius, COLORREF fill, COLORREF border)
{
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

bool g_hot[1100] = {};

void DrawChoiceControl(HWND hwnd, HDC dc)
{
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    FillSolid(dc, rc, g_pal.bg);

    const int id = GetDlgCtrlID(hwnd);
    const bool radio = (id == IDC_RADIO_OFFSET || id == IDC_RADIO_FREEZE);
    const bool checked = SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool disabled = !IsWindowEnabled(hwnd);
    const bool hot = id > 0 && id < (int)_countof(g_hot) && g_hot[id];

    const int box = 8 * g.unitX / 4;          // ~14 px at 96 dpi
    const int top = rc.top + (rc.bottom - rc.top - box) / 2;
    RECT mark = { rc.left, top, rc.left + box, top + box };

    COLORREF border = disabled ? g_pal.choiceBorderDisabled
                              : ((checked || hot) ? g_pal.accent : g_pal.choiceBorder);
    COLORREF fill = disabled ? g_pal.choiceFillDisabled : g_pal.fieldBg;

    if (radio)
    {
        HBRUSH brush = CreateSolidBrush(fill);
        HPEN pen = CreatePen(PS_SOLID, 1, border);
        HGDIOBJ oldBrush = SelectObject(dc, brush);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        Ellipse(dc, mark.left, mark.top, mark.right + 1, mark.bottom + 1);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(brush);
        DeleteObject(pen);

        if (checked)
        {
            const int inset = 2 * g.unitX / 4;
            HBRUSH dot = CreateSolidBrush(disabled ? g_pal.btnDisabledText : g_pal.accent);
            HGDIOBJ old = SelectObject(dc, dot);
            HGDIOBJ oldPen2 = SelectObject(dc, GetStockObject(NULL_PEN));
            Ellipse(dc, mark.left + inset, mark.top + inset, mark.right - inset + 1,
                    mark.bottom - inset + 1);
            SelectObject(dc, old);
            SelectObject(dc, oldPen2);
            DeleteObject(dot);
        }
    }
    else
    {
        HBRUSH brush = CreateSolidBrush(checked ? (disabled ? g_pal.btnDisabledText : g_pal.accent) : fill);
        HPEN pen = CreatePen(PS_SOLID, 1, checked ? border : border);
        HGDIOBJ oldBrush = SelectObject(dc, brush);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        RoundRect(dc, mark.left, mark.top, mark.right, mark.bottom, 6, 6);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(brush);
        DeleteObject(pen);

        if (checked)
        {
            HPEN tick = CreatePen(PS_SOLID, 2, g_pal.onAccent);
            HGDIOBJ oldPen2 = SelectObject(dc, tick);
            const int x = mark.left;
            const int y = mark.top;
            MoveToEx(dc, x + 3, y + box / 2, nullptr);
            LineTo(dc, x + box / 2 - 1, y + box - 4);
            LineTo(dc, x + box - 3, y + 4);
            SelectObject(dc, oldPen2);
            DeleteObject(tick);
        }
    }

    wchar_t text[128] = {};
    GetWindowTextW(hwnd, text, _countof(text));
    RECT textRc = rc;
    textRc.left = mark.right + 7 * g.unitX / 4;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? g_pal.btnDisabledText : g_pal.text);
    HFONT oldFont = (HFONT)SelectObject(dc, g.baseFont);
    DrawTextW(dc, text, -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);

    if (GetFocus() == hwnd)
        DrawFocusRect(dc, &rc);
}

LRESULT CALLBACK ChoiceSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                                    UINT_PTR idSubclass, DWORD_PTR refData)
{
    switch (message)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps = {};
        HDC dc = BeginPaint(hwnd, &ps);
        DrawChoiceControl(hwnd, dc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_MOUSEMOVE:
    {
        const int id = GetDlgCtrlID(hwnd);
        if (id > 0 && id < (int)_countof(g_hot) && !g_hot[id])
        {
            g_hot[id] = true;
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&track);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;
    }

    case WM_MOUSELEAVE:
    {
        const int id = GetDlgCtrlID(hwnd);
        if (id > 0 && id < (int)_countof(g_hot))
        {
            g_hot[id] = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;
    }

    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, ChoiceSubclassProc, idSubclass);
        break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK ButtonSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                                    UINT_PTR idSubclass, DWORD_PTR refData)
{
    const int id = (int)refData;
    switch (message)
    {
    case WM_MOUSEMOVE:
        if (id > 0 && id < (int)_countof(g_hot) && !g_hot[id])
        {
            g_hot[id] = true;
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&track);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;

    case WM_MOUSELEAVE:
        if (id > 0 && id < (int)_countof(g_hot) && g_hot[id])
        {
            g_hot[id] = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;

    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, ButtonSubclassProc, idSubclass);
        break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

void InvalidateFieldFrame(HWND edit);
LRESULT CALLBACK FieldSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                                   UINT_PTR idSubclass, DWORD_PTR refData);


bool SaveBitmapFile(HBITMAP bitmap, HDC reference, int width, int height,
                    const std::wstring& path);

void DrawAppIcon(HDC dc, int size)
{
    const int pad = size / 16 + 1;
    const int radius = size / 4;
    RECT plate = { pad, pad, size - pad, size - pad };

    HBRUSH accent = CreateSolidBrush(RGB(0x2F, 0x6F, 0xED));
    HGDIOBJ oldBrush = SelectObject(dc, accent);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, plate.left, plate.top, plate.right, plate.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(accent);

    const int cx = size / 2;
    const int cy = size / 2;
    const int radiusFace = size / 4;
    const int stroke = size >= 48 ? 4 : (size >= 24 ? 2 : 1);

    HPEN pen = CreatePen(PS_SOLID, stroke, RGB(0xFF, 0xFF, 0xFF));
    oldPen = SelectObject(dc, pen);
    oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, cx - radiusFace, cy - radiusFace, cx + radiusFace, cy + radiusFace);

    MoveToEx(dc, cx, cy, nullptr);
    LineTo(dc, cx, cy - radiusFace * 6 / 10);
    MoveToEx(dc, cx, cy, nullptr);
    LineTo(dc, cx + radiusFace * 5 / 10, cy + radiusFace * 3 / 10);

    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

HICON MakeAppIcon(int size)
{
    HDC screen = GetDC(nullptr);
    HDC colorDc = CreateCompatibleDC(screen);
    HBITMAP color = CreateCompatibleBitmap(screen, size, size);
    HGDIOBJ oldColor = SelectObject(colorDc, color);

    HDC maskDc = CreateCompatibleDC(screen);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    HGDIOBJ oldMask = SelectObject(maskDc, mask);

    RECT full = { 0, 0, size, size };
    FillRect(colorDc, &full, (HBRUSH)GetStockObject(BLACK_BRUSH));
    FillRect(maskDc, &full, (HBRUSH)GetStockObject(WHITE_BRUSH));

    DrawAppIcon(colorDc, size);

    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    HGDIOBJ oldBrush = SelectObject(maskDc, black);
    HGDIOBJ oldPen = SelectObject(maskDc, GetStockObject(NULL_PEN));
    const int pad = size / 16 + 1;
    RoundRect(maskDc, pad, pad, size - pad, size - pad, size / 4, size / 4);
    SelectObject(maskDc, oldBrush);
    SelectObject(maskDc, oldPen);

    SelectObject(colorDc, oldColor);
    SelectObject(maskDc, oldMask);
    DeleteDC(colorDc);
    DeleteDC(maskDc);
    ReleaseDC(nullptr, screen);

    ICONINFO info = {};
    info.fIcon = TRUE;
    info.hbmMask = mask;
    info.hbmColor = color;
    HICON icon = CreateIconIndirect(&info);
    DeleteObject(color);
    DeleteObject(mask);
    return icon;
}

void SaveIconPreview(const std::wstring& path, int size)
{
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, size, size);
    HGDIOBJ old = SelectObject(dc, bitmap);

    RECT full = { 0, 0, size, size };
    FillRect(dc, &full, (HBRUSH)GetStockObject(WHITE_BRUSH));
    DrawAppIcon(dc, size);

    SelectObject(dc, old);
    SaveBitmapFile(bitmap, screen, size, size, path);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
}

void ApplyWindowIcon(HWND dlg)
{
    if (!g.iconBig)
        g.iconBig = MakeAppIcon(GetSystemMetrics(SM_CXICON));
    if (!g.iconSmall)
        g.iconSmall = MakeAppIcon(GetSystemMetrics(SM_CXSMICON));
    if (g.iconBig)
        SendMessageW(dlg, WM_SETICON, ICON_BIG, (LPARAM)g.iconBig);
    if (g.iconSmall)
        SendMessageW(dlg, WM_SETICON, ICON_SMALL, (LPARAM)g.iconSmall);
}

void EnsureUiResources(HWND dlg)
{
    if (!g.bgBrush)
        g.bgBrush = CreateSolidBrush(g_pal.bg);
    if (!g.whiteBrush)
        g.whiteBrush = CreateSolidBrush(g_pal.panel);
    if (!g.fieldBrush)
        g.fieldBrush = CreateSolidBrush(g_pal.fieldBg);

    RECT unit = { 0, 0, 4, 8 };
    MapDialogRect(dlg, &unit);
    g.unitX = unit.right > 0 ? unit.right : 4;
    g.unitY = unit.bottom > 0 ? unit.bottom : 8;
    g.layoutWidth = 440 * g.unitX / 4;
    g.layoutHeight = 312 * g.unitY / 8;

    if (!g.baseFont)
        g.baseFont = MakeFont(9, FW_NORMAL, L"Microsoft YaHei UI");
    if (!g.titleFont)
        g.titleFont = MakeFont(15, FW_SEMIBOLD, L"Microsoft YaHei UI");
    if (!g.subFont)
        g.subFont = MakeFont(8, FW_NORMAL, L"Microsoft YaHei UI");
    if (!g.hintFont)
        g.hintFont = MakeFont(8, FW_NORMAL, L"Microsoft YaHei UI");
    if (!g.logFont)
        g.logFont = MakeFont(9, FW_NORMAL, L"Consolas");
    if (!g.smallFont)
        g.smallFont = MakeFont(8, FW_NORMAL, L"Microsoft YaHei UI");

    const int secondaryLabels[] = { IDC_LBL_INTERVAL, IDC_LBL_DELAY, IDC_LBL_MAXINJECT,
                                    IDC_LBL_UNIT_MS1, IDC_LBL_UNIT_MS2, IDC_LBL_UNIT_COUNT };
    for (int id : secondaryLabels)
        SendDlgItemMessageW(dlg, id, WM_SETFONT, (WPARAM)g.smallFont, TRUE);

    SendDlgItemMessageW(dlg, IDC_EDIT_LOG, WM_SETFONT, (WPARAM)g.logFont, TRUE);

    if (!g.folderIcon)
    {
        SHFILEINFOW info = {};
        if (SHGetFileInfoW(g.exeDir.c_str(), FILE_ATTRIBUTE_DIRECTORY, &info, sizeof(info),
                           SHGFI_ICON | SHGFI_SMALLICON))
            g.folderIcon = info.hIcon;
    }

    const int fields[] = { IDC_EDIT_DIR, IDC_EDIT_DATE, IDC_EDIT_TIME,
                           IDC_EDIT_INTERVAL, IDC_EDIT_DELAY, IDC_EDIT_MAXINJECT };
    for (int id : fields)
        SendDlgItemMessageW(dlg, id, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                            MAKELPARAM(8, 8));


    SendDlgItemMessageW(dlg, IDC_EDIT_LOG, EM_SETMARGINS, EC_RIGHTMARGIN,
                        MAKELPARAM(0, 10));

    const int buttons[] = { IDC_BTN_BROWSE, IDC_BTN_SELFTEST, IDC_BTN_STOP, IDC_BTN_START,
                            IDC_BTN_CLEAR, IDC_BTN_ELEVATE, IDC_BTN_MIN, IDC_BTN_CLOSE, IDC_BTN_THEME };
    for (int id : buttons)
    {
        if (HWND button = GetDlgItem(dlg, id))
            SetWindowSubclass(button, ButtonSubclassProc, (UINT_PTR)id, (DWORD_PTR)id);
    }

    for (int id : fields)
    {
        if (HWND field = GetDlgItem(dlg, id))
            SetWindowSubclass(field, FieldSubclassProc, (UINT_PTR)id, (DWORD_PTR)id);
    }

    const int choices[] = { IDC_CHK_FILES, IDC_CHK_CHILDREN, IDC_RADIO_OFFSET, IDC_RADIO_FREEZE };
    for (int id : choices)
    {
        if (HWND choice = GetDlgItem(dlg, id))
            SetWindowSubclass(choice, ChoiceSubclassProc, (UINT_PTR)id, (DWORD_PTR)id);
    }

    g.tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT,
                                CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, dlg, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (g.tooltip)
    {
        SendMessageW(g.tooltip, TTM_SETMAXTIPWIDTH, 0, 320);

        struct { int id; const wchar_t* text; } tips[] = {
            { IDC_BTN_THEME, L"切换浅色 / 深色主题" },
            { IDC_BTN_MIN, L"最小化" },
            { IDC_BTN_CLOSE, L"关闭" },
            { IDC_BTN_SELFTEST, L"目录模式验证监控与注入；EXE 模式仅验证注入引擎" },
        };
        for (const auto& entry : tips)
        {
            HWND control = GetDlgItem(dlg, entry.id);
            if (!control)
                continue;
            TOOLINFOW info = { sizeof(info) };
            info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
            info.hwnd = dlg;
            info.uId = (UINT_PTR)control;
            info.lpszText = (LPWSTR)entry.text;
            SendMessageW(g.tooltip, TTM_ADDTOOLW, 0, (LPARAM)&info);
        }
    }

    g.uiReady = true;
}

COLORREF LerpColor(COLORREF from, COLORREF to, double amount)
{
    const auto mix = [amount](int a, int b) {
        const double value = a + (b - a) * amount;
        return (int)(value + 0.5);
    };
    return RGB(mix(GetRValue(from), GetRValue(to)), mix(GetGValue(from), GetGValue(to)),
               mix(GetBValue(from), GetBValue(to)));
}

Palette LerpPalette(const Palette& from, const Palette& to, double amount)
{
    static_assert(sizeof(Palette) % sizeof(COLORREF) == 0, "palette must be COLORREF only");
    Palette result;
    const COLORREF* a = (const COLORREF*)&from;
    const COLORREF* b = (const COLORREF*)&to;
    COLORREF* out = (COLORREF*)&result;
    const size_t count = sizeof(Palette) / sizeof(COLORREF);
    for (size_t i = 0; i < count; ++i)
        out[i] = LerpColor(a[i], b[i], amount);
    return result;
}

bool SystemPrefersDark()
{
    DWORD value = 1;
    DWORD size = sizeof(value);
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &key) == ERROR_SUCCESS)
    {
        RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr, (LPBYTE)&value, &size);
        RegCloseKey(key);
    }
    return value == 0;
}

void CenterWindow(HWND dlg)
{
    RECT rc = {};
    GetWindowRect(dlg, &rc);
    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;

    MONITORINFO info = { sizeof(info) };
    if (!GetMonitorInfoW(MonitorFromWindow(dlg, MONITOR_DEFAULTTONEAREST), &info))
        return;

    const int x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - width) / 2;
    const int y = info.rcWork.top + (info.rcWork.bottom - info.rcWork.top - height) / 2;
    SetWindowPos(dlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void ApplyNativeDarkMode(HWND hwnd, bool dark)
{
    static HMODULE theme = LoadLibraryW(L"uxtheme.dll");
    if (!theme)
        return;

    using FnSetPreferredAppMode = int(WINAPI*)(int);
    using FnAllowDarkModeForWindow = BOOL(WINAPI*)(HWND, BOOL);
    using FnSetWindowTheme = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);

    static FnSetPreferredAppMode setPreferred =
        (FnSetPreferredAppMode)GetProcAddress(theme, MAKEINTRESOURCEA(135));
    static FnAllowDarkModeForWindow allowDark =
        (FnAllowDarkModeForWindow)GetProcAddress(theme, MAKEINTRESOURCEA(133));
    static FnSetWindowTheme setWindowTheme =
        (FnSetWindowTheme)GetProcAddress(theme, "SetWindowTheme");

    if (setPreferred)
        setPreferred(dark ? 2 : 3);
    if (hwnd && allowDark)
        allowDark(hwnd, dark ? TRUE : FALSE);
    if (hwnd && setWindowTheme)
        setWindowTheme(hwnd, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
}

void RebuildBrushes()
{
    if (g.bgBrush)
        DeleteObject(g.bgBrush);
    if (g.whiteBrush)
        DeleteObject(g.whiteBrush);
    if (g.fieldBrush)
        DeleteObject(g.fieldBrush);
    g.bgBrush = CreateSolidBrush(g_pal.bg);
    g.whiteBrush = CreateSolidBrush(g_pal.panel);
    g.fieldBrush = CreateSolidBrush(g_pal.fieldBg);
}

void SetTheme(bool dark, bool animate)
{
    g.themeDark = dark;
    g_pal = g_pal;

    const Palette& target = dark ? kDarkPalette : kLightPalette;

    if (g.dialog)
    {
        ApplyNativeDarkMode(g.dialog, dark);
        if (HWND log = GetDlgItem(g.dialog, IDC_EDIT_LOG))
            ApplyNativeDarkMode(log, dark);
        if (g.tooltip)
            ApplyNativeDarkMode(g.tooltip, dark);
    }

    if (animate && g.dialog && g.uiReady)
    {
        g.tweenFrom = g_pal;
        g.tweenTo = target;
        g.tweenStart = GetTickCount();
        g.tweening = true;
        SetTimer(g.dialog, kThemeTimer, 15, nullptr);
        return;
    }

    g.tweening = false;
    g_pal = target;
    RebuildBrushes();
    if (g.dialog)
        RedrawWindow(g.dialog, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
COLORREF BlendColor(COLORREF foreground, COLORREF background, int foregroundPercent);

void DrawHeader(HDC dc, const RECT& client)
{
    RECT header = { 0, 0, client.right, 40 * g.unitY / 8 };
    FillSolid(dc, header, g_pal.panel);

    HPEN pen = CreatePen(PS_SOLID, 1, g_pal.border);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    MoveToEx(dc, 0, header.bottom - 1, nullptr);
    LineTo(dc, client.right, header.bottom - 1);
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    // faint shadow under the header
    RECT shadow1 = { 0, header.bottom, client.right, header.bottom + 1 };
    FillSolid(dc, shadow1, g_pal.shadow1);
    RECT shadow2 = { 0, header.bottom + 1, client.right, header.bottom + 2 };
    FillSolid(dc, shadow2, g_pal.shadow2);

    SetBkMode(dc, TRANSPARENT);

    // small accent mark before the product name
    RECT accent = DluRect(20, 9, 3, 16);
    DrawRounded(dc, accent, 2 * g.unitX / 4, g_pal.accent, g_pal.accent);

    RECT title = DluRect(30, 6, 260, 18);
    HFONT oldFont = (HFONT)SelectObject(dc, g.titleFont);
    SetTextColor(dc, g_pal.text);
    DrawTextW(dc, L"TimeShift", -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);

    RECT subtitle = DluRect(30, 23, 300, 13);
    oldFont = (HFONT)SelectObject(dc, g.subFont);
    SetTextColor(dc, g_pal.hint);
    DrawTextW(dc, L"目录进程时间虚拟化", -1, &subtitle,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);

    // status pill
    const bool running = g.running;
    const int pillW = 74 * g.unitX / 4;
    RECT pill = { client.right - 70 * g.unitX / 4 - pillW, 9 * g.unitY / 8,
                  client.right - 70 * g.unitX / 4, 9 * g.unitY / 8 + 22 * g.unitY / 8 };
    COLORREF pillBg = running ? g_pal.pillRunBg : g_pal.pillIdleBg;
    COLORREF pillFg = running ? g_pal.pillRunFg : g_pal.pillIdleFg;
    COLORREF dot = running ? g_pal.pillRunDot : g_pal.pillIdleDot;
    DrawRounded(dc, pill, 11 * g.unitX / 4, pillBg, BlendColor(pillFg, pillBg, 18));

    HBRUSH dotBrush = CreateSolidBrush(dot);
    HGDIOBJ oldBrush = SelectObject(dc, dotBrush);
    HGDIOBJ oldPen2 = SelectObject(dc, GetStockObject(NULL_PEN));
    int radius = 3 * g.unitY / 8;
    int centerY = (pill.top + pill.bottom) / 2;
    int dotX = pill.left + 10 * g.unitX / 4;
    Ellipse(dc, dotX, centerY - radius, dotX + radius * 2, centerY + radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen2);
    DeleteObject(dotBrush);

    RECT pillText = pill;
    pillText.left += 20 * g.unitX / 4;
    oldFont = (HFONT)SelectObject(dc, g.baseFont);
    SetTextColor(dc, pillFg);
    DrawTextW(dc, running ? L"监控中" : L"未运行", -1, &pillText,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);
}

void InvalidateFieldFrame(HWND edit)
{
    HWND parent = GetParent(edit);
    if (!parent)
        return;
    RECT rc = {};
    GetWindowRect(edit, &rc);
    MapWindowPoints(nullptr, parent, (POINT*)&rc, 2);
    InflateRect(&rc, 3, 3);
    InvalidateRect(parent, &rc, FALSE);
}

const wchar_t* FieldHint(int id)
{
    switch (id)
    {
    case IDC_EDIT_DIR:
        return L"选择目录，或勾选指定 EXE 后选择文件";
    case IDC_EDIT_DATE:
        return L"2026-11-30";
    case IDC_EDIT_TIME:
        return L"10:00:00";
    }
    return nullptr;
}

LRESULT CALLBACK FieldSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                                   UINT_PTR idSubclass, DWORD_PTR refData)
{
    const int id = (int)refData;
    switch (message)
    {
    case WM_PAINT:
    {
        LRESULT result = DefSubclassProc(hwnd, message, wParam, lParam);
        const wchar_t* hint = FieldHint(id);
        if (hint && GetWindowTextLengthW(hwnd) == 0)
        {
            HDC dc = GetDC(hwnd);
            RECT rc = {};
            GetClientRect(hwnd, &rc);
            rc.left += 8 * g.unitX / 4;
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, g_pal.hint);
            HFONT oldFont = (HFONT)SelectObject(dc, g.baseFont);
            DrawTextW(dc, hint, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, oldFont);
            ReleaseDC(hwnd, dc);
        }
        return result;
    }

    case WM_SETFOCUS:
        g.focusField = id;
        InvalidateFieldFrame(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        break;

    case WM_KEYUP:
    case WM_CHAR:
        InvalidateRect(hwnd, nullptr, FALSE);
        break;

    case WM_KILLFOCUS:
        if (g.focusField == id)
        {
            g.focusField = 0;
            InvalidateFieldFrame(hwnd);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        break;

    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, FieldSubclassProc, idSubclass);
        break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

COLORREF BlendColor(COLORREF foreground, COLORREF background, int foregroundPercent)
{
    const int r = (GetRValue(foreground) * foregroundPercent +
                   GetRValue(background) * (100 - foregroundPercent)) / 100;
    const int g = (GetGValue(foreground) * foregroundPercent +
                   GetGValue(background) * (100 - foregroundPercent)) / 100;
    const int b = (GetBValue(foreground) * foregroundPercent +
                   GetBValue(background) * (100 - foregroundPercent)) / 100;
    return RGB(r, g, b);
}

void DrawFieldFrame(HWND dlg, HDC dc, int id)
{
    HWND control = GetDlgItem(dlg, id);
    if (!control)
        return;
    RECT rc = {};
    GetWindowRect(control, &rc);
    MapWindowPoints(nullptr, dlg, (POINT*)&rc, 2);
    InflateRect(&rc, 1, 1);
    const bool focused = (g.focusField == id);
    if (focused)
    {
        RECT glow = rc;
        InflateRect(&glow, 2, 2);
        const COLORREF glowColor = BlendColor(g_pal.accent, g_pal.bg, g.themeDark ? 32 : 22);
        DrawRounded(dc, glow, 6 * g.unitX / 4, glowColor, glowColor);
    }
    FillSolid(dc, rc, g_pal.fieldBg);
    HBRUSH edge = CreateSolidBrush(focused ? g_pal.accent : g_pal.fieldBorder);
    FrameRect(dc, &rc, edge);
    DeleteObject(edge);
}

void DrawLogPanel(HWND dlg, HDC dc)
{
    HWND edit = GetDlgItem(dlg, IDC_EDIT_LOG);
    if (!edit)
        return;
    RECT e = {};
    GetWindowRect(edit, &e);
    MapWindowPoints(nullptr, dlg, (POINT*)&e, 2);

    RECT panel = {};
    panel.left = e.left - 6 * g.unitX / 4;
    panel.right = e.right + 6 * g.unitX / 4;
    panel.top = e.top - 26 * g.unitY / 8;
    panel.bottom = e.bottom + 6 * g.unitY / 8;
    DrawRounded(dc, panel, 6 * g.unitX / 4, g_pal.panel, g_pal.border);

    RECT title = { panel.left + 8 * g.unitX / 4, panel.top + 5 * g.unitY / 8,
                   panel.left + 90 * g.unitX / 4, panel.top + 19 * g.unitY / 8 };
    SetBkMode(dc, TRANSPARENT);
    HFONT oldFont = (HFONT)SelectObject(dc, g.subFont);
    SetTextColor(dc, g_pal.hint);
    DrawTextW(dc, L"运行日志", -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);

    const int dividerY = panel.top + 22 * g.unitY / 8;
    HPEN pen = CreatePen(PS_SOLID, 1, g_pal.logDivider);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    MoveToEx(dc, panel.left + 8 * g.unitX / 4, dividerY, nullptr);
    LineTo(dc, panel.right - 8 * g.unitX / 4, dividerY);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void DrawUi(HWND dlg, HDC dc)
{
    RECT client = {};
    GetClientRect(dlg, &client);
    FillRect(dc, &client, g.bgBrush);
    DrawHeader(dc, client);
    DrawLogPanel(dlg, dc);


    const int fields[] = { IDC_EDIT_DIR, IDC_EDIT_DATE, IDC_EDIT_TIME,
                           IDC_EDIT_INTERVAL, IDC_EDIT_DELAY, IDC_EDIT_MAXINJECT };
    for (int id : fields)
        DrawFieldFrame(dlg, dc, id);

    HBRUSH edge = CreateSolidBrush(g_pal.border);
    FrameRect(dc, &client, edge);
    DeleteObject(edge);
}

void DrawOwnerButton(LPDRAWITEMSTRUCT item)
{
    const int id = (int)item->CtlID;
    const bool primary = (id == IDC_BTN_START);
    const bool link = (id == IDC_BTN_CLEAR || id == IDC_BTN_ELEVATE);
    const bool disabled = (item->itemState & ODS_DISABLED) != 0;
    const bool pressed = (item->itemState & ODS_SELECTED) != 0;
    const bool hot = id > 0 && id < (int)_countof(g_hot) && g_hot[id];

    RECT rc = item->rcItem;
    HDC dc = item->hDC;

    HBRUSH linkBackground = (id == IDC_BTN_CLEAR) ? g.whiteBrush : g.bgBrush;
    FillRect(dc, &rc, link ? linkBackground : g.bgBrush);

    wchar_t text[128] = {};
    GetWindowTextW(item->hwndItem, text, _countof(text));

    SetBkMode(dc, TRANSPARENT);

    if (id == IDC_BTN_THEME)
    {
        FillRect(dc, &rc, g.whiteBrush);
        if (pressed || hot)
            FillSolid(dc, rc, g_pal.btnHover);

        const int cx = (rc.left + rc.right) / 2;
        const int cy = (rc.top + rc.bottom) / 2;
        const COLORREF ink = (pressed || hot) ? g_pal.text : g_pal.glyph;

        if (g.themeDark)
        {
            // sun: when the dark theme is active, offer light
            HBRUSH brush = CreateSolidBrush(ink);
            HGDIOBJ oldBrush = SelectObject(dc, brush);
            HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
            const int radius = 3 * g.unitX / 4;
            Ellipse(dc, cx - radius, cy - radius, cx + radius + 1, cy + radius + 1);
            SelectObject(dc, oldBrush);
            SelectObject(dc, oldPen);
            DeleteObject(brush);

            HPEN pen = CreatePen(PS_SOLID, 1, ink);
            oldPen = SelectObject(dc, pen);
            const int inner = 5 * g.unitX / 4;
            const int outer = 7 * g.unitX / 4;
            for (int i = 0; i < 8; ++i)
            {
                const double angle = i * 3.14159265358979 / 4.0;
                MoveToEx(dc, cx + (int)(cos(angle) * inner), cy + (int)(sin(angle) * inner),
                         nullptr);
                LineTo(dc, cx + (int)(cos(angle) * outer), cy + (int)(sin(angle) * outer));
            }
            SelectObject(dc, oldPen);
            DeleteObject(pen);
        }
        else
        {
            // moon: filled disc with a bite taken out of the top right
            const int radius = 5 * g.unitX / 4;
            HBRUSH brush = CreateSolidBrush(ink);
            HGDIOBJ oldBrush = SelectObject(dc, brush);
            HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
            Ellipse(dc, cx - radius, cy - radius, cx + radius + 1, cy + radius + 1);
            SelectObject(dc, oldBrush);
            DeleteObject(brush);

            HBRUSH bite = CreateSolidBrush((pressed || hot) ? g_pal.btnHover : g_pal.panel);
            oldBrush = SelectObject(dc, bite);
            Ellipse(dc, cx - radius + 3, cy - radius - 2, cx + radius + 4, cy + radius - 1);
            SelectObject(dc, oldBrush);
            SelectObject(dc, oldPen);
            DeleteObject(bite);
        }
        return;
    }

    if (id == IDC_BTN_MIN || id == IDC_BTN_CLOSE)
    {
        const bool closeHot = (id == IDC_BTN_CLOSE && hot && !disabled);
        if (closeHot)
        {
            HBRUSH red = CreateSolidBrush(g_pal.closeHover);
            FillRect(dc, &rc, red);
            DeleteObject(red);
        }
        else
        {
            FillRect(dc, &rc, g.whiteBrush);
        }
        if (!closeHot && (pressed || hot))
            FillSolid(dc, rc, g_pal.btnHover);
        const int cx = (rc.left + rc.right) / 2;
        const int cy = (rc.top + rc.bottom) / 2;
        HPEN pen = CreatePen(PS_SOLID, 1,
                             closeHot ? g_pal.onAccent : g_pal.glyph);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        if (id == IDC_BTN_MIN)
        {
            MoveToEx(dc, cx - 4, cy, nullptr);
            LineTo(dc, cx + 5, cy);
        }
        else
        {
            MoveToEx(dc, cx - 4, cy - 4, nullptr);
            LineTo(dc, cx + 5, cy + 5);
            MoveToEx(dc, cx + 4, cy - 4, nullptr);
            LineTo(dc, cx - 5, cy + 5);
        }
        SelectObject(dc, oldPen);
        DeleteObject(pen);
        return;
    }

    if (link)
    {
        SetTextColor(dc, disabled ? g_pal.btnDisabledText : (hot ? g_pal.accentDown : g_pal.accent));
        HFONT oldFont = (HFONT)SelectObject(dc, g.hintFont);
        const UINT align = (id == IDC_BTN_CLEAR) ? DT_RIGHT : DT_LEFT;
        DrawTextW(dc, text, -1, &rc, align | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, oldFont);
        return;
    }

    COLORREF fill, border, foreground;
    if (primary)
    {
        fill = disabled ? g_pal.btnPrimaryDisabled
                        : (pressed ? g_pal.accentDown : (hot ? g_pal.accentHover : g_pal.accent));
        border = fill;
        foreground = g_pal.onAccent;
    }
    else
    {
        fill = disabled ? g_pal.btnDisabledFill
                        : (pressed ? g_pal.btnPressed
                                   : (hot ? g_pal.btnHover : g_pal.panel));
        border = hot ? g_pal.btnHoverBorder : g_pal.btnBorder;
        foreground = disabled ? g_pal.btnDisabledText : g_pal.text;
    }

    RECT visual = rc;
    if (pressed && !disabled)
        OffsetRect(&visual, 0, 1);

    DrawRounded(dc, visual, 6 * g.unitX / 4, fill, border);

    SetTextColor(dc, foreground);
    HFONT oldFont = (HFONT)SelectObject(dc, g.baseFont);

    if (id == IDC_BTN_BROWSE && g.folderIcon && !disabled)
    {
        const int iconSize = 16;
        const int iconX = visual.left + 8 * g.unitX / 4;
        const int iconY = (visual.top + visual.bottom) / 2 - iconSize / 2;
        DrawIconEx(dc, iconX, iconY, g.folderIcon, iconSize, iconSize, 0, nullptr, DI_NORMAL);

        RECT label = visual;
        label.left = iconX + iconSize + 5 * g.unitX / 4;
        DrawTextW(dc, text, -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
    else
    {
        DrawTextW(dc, text, -1, &visual, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    SelectObject(dc, oldFont);

    if (item->itemState & ODS_FOCUS)
        DrawFocusRect(dc, &visual);
}

void InvalidateHeader()
{
    if (!g.dialog)
        return;
    RECT header = DluRect(0, 0, 440, 40);
    InvalidateRect(g.dialog, &header, FALSE);
}

// ------------------------------------------------------------ screenshots ---

bool SaveBitmapFile(HBITMAP bitmap, HDC reference, int width, int height,
                    const std::wstring& path)
{
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    const DWORD imageSize = (DWORD)(width * height * 4);
    std::vector<BYTE> pixels(imageSize);
    if (!GetDIBits(reference, bitmap, 0, (UINT)height, pixels.data(), &info, DIB_RGB_COLORS))
        return false;

    BITMAPFILEHEADER fileHeader = {};
    fileHeader.bfType = 0x4D42;
    fileHeader.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fileHeader.bfSize = fileHeader.bfOffBits + imageSize;

    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file)
        return false;
    fwrite(&fileHeader, sizeof(fileHeader), 1, file);
    fwrite(&info.bmiHeader, sizeof(BITMAPINFOHEADER), 1, file);
    fwrite(pixels.data(), imageSize, 1, file);
    fclose(file);
    return true;
}

void CaptureWindow(HWND hwnd, const std::wstring& path)
{
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;
    if (width <= 0 || height <= 0)
        return;

    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ old = SelectObject(memory, bitmap);

    // The window is visible at this point, so copy its client area directly.
    // (Screen copy is exact; WM_PRINT does not render owner-drawn children
    // reliably in this composition mode.)
    HDC windowDc = GetDC(hwnd);
    BitBlt(memory, 0, 0, width, height, windowDc, 0, 0, SRCCOPY);
    ReleaseDC(hwnd, windowDc);

    SelectObject(memory, old);

    SaveBitmapFile(bitmap, screen, width, height, path);

    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
}

// --------------------------------------------------------------- settings ---

std::wstring SettingsPath()
{
    return TsJoinPath(g.exeDir, L"TimeShiftGui.ini");
}

void SetDateControl(HWND dlg, const SYSTEMTIME& value)
{
    wchar_t text[32];
    swprintf_s(text, L"%04u-%02u-%02u", value.wYear, value.wMonth, value.wDay);
    SetDlgItemTextW(dlg, IDC_EDIT_DATE, text);
}

void SetTimeControl(HWND dlg, const SYSTEMTIME& value)
{
    wchar_t text[16];
    swprintf_s(text, L"%02u:%02u:%02u", value.wHour, value.wMinute, value.wSecond);
    SetDlgItemTextW(dlg, IDC_EDIT_TIME, text);
}

bool ParseDateText(const std::wstring& text, SYSTEMTIME* out)
{
    int year = 0, month = 0, day = 0;
    if (swscanf_s(text.c_str(), L"%d-%d-%d", &year, &month, &day) != 3)
        return false;
    if (year < 1601 || month < 1 || month > 12 || day < 1 || day > 31)
        return false;
    SYSTEMTIME st = {};
    st.wYear = (WORD)year;
    st.wMonth = (WORD)month;
    st.wDay = (WORD)day;
    *out = st;
    return true;
}

bool ParseTimeText(const std::wstring& text, SYSTEMTIME* out)
{
    int hour = 0, minute = 0, second = 0;
    int count = swscanf_s(text.c_str(), L"%d:%d:%d", &hour, &minute, &second);
    if (count < 2)
        return false;
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59)
        return false;
    SYSTEMTIME st = {};
    st.wHour = (WORD)hour;
    st.wMinute = (WORD)minute;
    st.wSecond = (WORD)second;
    *out = st;
    return true;
}

void LoadSettings(HWND dlg)
{
    std::wstring text;
    if (!TsReadTextFileUtf8(SettingsPath(), text))
        return;

    size_t pos = 0;
    while (pos < text.size())
    {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? text.size() : nl + 1;

        line = TrimW(line);
        if (line.empty() || line[0] == L'[' || line[0] == L';' || line[0] == L'#')
            continue;

        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos)
            continue;

        std::wstring key = TrimW(line.substr(0, eq));
        std::wstring value = TrimW(line.substr(eq + 1));

        if (_wcsicmp(key.c_str(), L"Theme") == 0)
        {
            g.themeExplicit = true;
            g.themeDark = (_wcsicmp(value.c_str(), L"dark") == 0);
        }
        else if (_wcsicmp(key.c_str(), L"Dir") == 0)
        {
            SetDlgItemTextW(dlg, IDC_EDIT_DIR, value.c_str());
        }
        else if (_wcsicmp(key.c_str(), L"FileTargets") == 0)
        {
            CheckDlgButton(dlg, IDC_CHK_FILES, value == L"1" ? BST_CHECKED : BST_UNCHECKED);
        }
        else if (_wcsicmp(key.c_str(), L"Date") == 0)
        {
            SYSTEMTIME st = {};
            if (ParseDateText(value, &st))
                SetDateControl(dlg, st);
        }
        else if (_wcsicmp(key.c_str(), L"Time") == 0)
        {
            SYSTEMTIME st = {};
            if (ParseTimeText(value, &st))
                SetTimeControl(dlg, st);
        }
        else if (_wcsicmp(key.c_str(), L"Mode") == 0)
        {
            if (_wcsicmp(value.c_str(), L"freeze") == 0)
                CheckRadioButton(dlg, IDC_RADIO_OFFSET, IDC_RADIO_FREEZE, IDC_RADIO_FREEZE);
        }
        else if (_wcsicmp(key.c_str(), L"Children") == 0)
        {
            CheckDlgButton(dlg, IDC_CHK_CHILDREN,
                           _wtoi(value.c_str()) != 0 ? BST_CHECKED : BST_UNCHECKED);
        }
        else if (_wcsicmp(key.c_str(), L"Interval") == 0)
        {
            int interval = _wtoi(value.c_str());
            if (interval >= 1 && interval <= 1000)
                SetDlgItemInt(dlg, IDC_EDIT_INTERVAL, (UINT)interval, FALSE);
        }
        else if (_wcsicmp(key.c_str(), L"Delay") == 0)
        {
            int delay = _wtoi(value.c_str());
            if (delay >= 0 && delay <= 120000)
                SetDlgItemInt(dlg, IDC_EDIT_DELAY, (UINT)delay, FALSE);
        }
        else if (_wcsicmp(key.c_str(), L"MaxInjections") == 0)
        {
            int count = _wtoi(value.c_str());
            if (count >= 0)
                SetDlgItemInt(dlg, IDC_EDIT_MAXINJECT, (UINT)count, FALSE);
        }
    }
}

void SaveSettings(HWND dlg)
{
    const std::wstring dateText = TrimW(GetDlgText(dlg, IDC_EDIT_DATE));
    const std::wstring timeText = TrimW(GetDlgText(dlg, IDC_EDIT_TIME));

    wchar_t buffer[2048];
    swprintf_s(buffer,
               L"[Gui]\r\nDate=%s\r\nTime=%s\r\n"
               L"Mode=%s\r\nChildren=%d\r\nInterval=%d\r\nDelay=%d\r\nMaxInjections=%d\r\n"
               L"Theme=%s\r\n",
               dateText.c_str(),
               timeText.c_str(),
               IsDlgButtonChecked(dlg, IDC_RADIO_FREEZE) == BST_CHECKED ? L"freeze" : L"offset",
               IsDlgButtonChecked(dlg, IDC_CHK_CHILDREN) == BST_CHECKED ? 1 : 0,
               _wtoi(GetDlgText(dlg, IDC_EDIT_INTERVAL).c_str()),
               _wtoi(GetDlgText(dlg, IDC_EDIT_DELAY).c_str()),
               _wtoi(GetDlgText(dlg, IDC_EDIT_MAXINJECT).c_str()),
               g.themeDark ? L"dark" : L"light");

    std::wstring settings = buffer;
    settings += L"Dir=" + GetDlgText(dlg, IDC_EDIT_DIR) + L"\r\nFileTargets=";
    settings += IsDlgButtonChecked(dlg, IDC_CHK_FILES) == BST_CHECKED ? L"1\r\n" : L"0\r\n";
    TsWriteTextFileUtf8(SettingsPath(), settings);
}

// ------------------------------------------------------------ monitoring ---

bool ReadLocalTimeFromControls(HWND dlg, SYSTEMTIME* local, std::wstring* error)
{
    SYSTEMTIME date = {};
    if (!ParseDateText(TrimW(GetDlgText(dlg, IDC_EDIT_DATE)), &date))
    {
        *error = L"日期格式不正确，例如 2026-11-30";
        SetFocus(GetDlgItem(dlg, IDC_EDIT_DATE));
        return false;
    }

    SYSTEMTIME tm = {};
    if (!ParseTimeText(TrimW(GetDlgText(dlg, IDC_EDIT_TIME)), &tm))
    {
        *error = L"时间格式不正确，例如 10:00:00";
        SetFocus(GetDlgItem(dlg, IDC_EDIT_TIME));
        return false;
    }

    SYSTEMTIME st = date;
    st.wHour = tm.wHour;
    st.wMinute = tm.wMinute;
    st.wSecond = tm.wSecond;

    FILETIME ft = {};
    if (!SystemTimeToFileTime(&st, &ft))
    {
        *error = L"日期或时间超出有效范围";
        return false;
    }

    *local = st;
    return true;
}

bool StartMonitoring(HWND dlg, std::wstring* error)
{
    if (g.running)
        return true;

    if (!g.pathsError.empty())
    {
        *error = g.pathsError;
        return false;
    }

    std::wstring input = TrimW(GetDlgText(dlg, IDC_EDIT_DIR));
    const bool fileTargets = IsDlgButtonChecked(dlg, IDC_CHK_FILES) == BST_CHECKED;
    std::wstring dir;
    std::vector<std::wstring> exes;
    if (fileTargets)
    {
        exes = TsSplitExeList(input);
        if (exes.empty()) { *error = L"请选择至少一个 EXE 文件"; return false; }
        for (auto& path : exes)
        {
            std::wstring normalized;
            if (!TsNormalizeExePath(path, normalized))
            { *error = L"EXE 文件不存在或无法访问：\r\n" + path; return false; }
            path = normalized;
        }
        SetDlgItemTextW(dlg, IDC_EDIT_DIR, TsJoinExeList(exes).c_str());
    }
    else
    {
        if (!TsNormalizeDir(input, dir) || !TsIsDirectory(dir))
        { *error = L"目录不存在：\r\n" + input; return false; }
        SetDlgItemTextW(dlg, IDC_EDIT_DIR, dir.c_str());
    }

    SYSTEMTIME local = {};
    if (!ReadLocalTimeFromControls(dlg, &local, error))
        return false;

    int64_t target = 0;
    std::wstring timeError;
    if (!TsLocalSystemTimeToUtc100ns(local, &target, &timeError))
    {
        *error = timeError;
        return false;
    }

    int interval = _wtoi(TrimW(GetDlgText(dlg, IDC_EDIT_INTERVAL)).c_str());
    if (interval < 1)
        interval = 1;
    if (interval > 1000)
        interval = 1000;
    SetDlgItemInt(dlg, IDC_EDIT_INTERVAL, (UINT)interval, FALSE);

    int delayMs = _wtoi(TrimW(GetDlgText(dlg, IDC_EDIT_DELAY)).c_str());
    if (delayMs < 0)
        delayMs = 0;
    if (delayMs > 120000)
        delayMs = 120000;
    SetDlgItemInt(dlg, IDC_EDIT_DELAY, (UINT)delayMs, FALSE);

    int maxInjections = _wtoi(TrimW(GetDlgText(dlg, IDC_EDIT_MAXINJECT)).c_str());
    if (maxInjections < 0)
        maxInjections = 0;
    if (maxInjections > 100000)
        maxInjections = 100000;
    SetDlgItemInt(dlg, IDC_EDIT_MAXINJECT, (UINT)maxInjections, FALSE);

    const bool children = IsDlgButtonChecked(dlg, IDC_CHK_CHILDREN) == BST_CHECKED;
    const bool freeze = IsDlgButtonChecked(dlg, IDC_RADIO_FREEZE) == BST_CHECKED;

    TsConfig cfg = {};
    cfg.magic          = TS_MAGIC;
    cfg.version        = TS_VERSION;
    cfg.mode           = freeze ? kTsModeFreeze : kTsModeOffset;
    cfg.flags          = children ? kTsFlagIncludeChildren : 0u;
    cfg.logLevel       = 1;
    cfg.targetUtc100ns = target;
    cfg.delta100ns     = target - TsNowUtc100ns();
    wcsncpy_s(cfg.watchDir, dir.c_str(), _TRUNCATE);
    std::wstring localText = TsFormatLocal(target);
    wcsncpy_s(cfg.targetTimeText, localText.c_str(), _TRUNCATE);

    TsEngineOptions options;
    options.watchDir = dir;
    options.watchExes = exes;
    options.cfg = cfg;
    options.pollMs = interval;
    options.delayMs = delayMs;
    options.maxInjections = maxInjections;
    options.paths = g.paths;

    HWND dialog = dlg;
    TsLogFn log = [dialog](const std::wstring& line) { PostLog(line); };

    if (!g.engine.Start(options, log, error))
        return false;

    g.running = true;
    g.targetUtc = target;
    g.startUtc = TsNowUtc100ns();
    g.freeze = freeze;
    g.cfg = cfg;

    AppendLog(L"====== 开始监控 ======");
    if (exes.empty()) AppendLog(L"目录: " + dir);
    else for (const auto& path : exes) AppendLog(L"EXE: " + path);
    AppendLog(L"目标时间: " + TsFormatLocal(target) + L" (本地) / " + TsFormatUtc(target) + L" (UTC)");
    AppendLog(freeze ? L"模式: 固定时间（冻结）" : L"模式: 偏移时间（继续流逝）");
    AppendLog(children ? L"子进程: 跟随注入" : L"子进程: 不处理");
    if (delayMs > 0)
        AppendLog(L"延时注入: " + std::to_wstring(delayMs) + L" ms");
    if (maxInjections > 0)
        AppendLog(L"注入上限: " + std::to_wstring(maxInjections) + L" 个，达到后自动停止监控");
    AppendLog(L"提示: 只对开始监控之后新启动的进程生效，已在运行的程序需要重新启动。");

    if (!TsFileExists(g.paths.hook32) || !TsFileExists(g.paths.inject32))
        AppendLog(L"提示: 缺少 32 位组件，x86 目标将无法注入");

    SaveSettings(dlg);
    UpdateControls();
    return true;
}

void StopMonitoring()
{
    if (!g.running)
        return;

    SetStatus(L"状态：正在停止...");
    g.engine.Stop();
    g.running = false;

    wchar_t buffer[256];
    swprintf_s(buffer, L"====== 已停止（成功 %ld，失败 %ld）======",
               g.engine.InjectedCount(), g.engine.FailedCount());
    AppendLog(buffer);
    UpdateControls();
}

void CloseDialog(HWND dlg)
{
    if (g.running)
        StopMonitoring();
    SaveSettings(dlg);
    KillTimer(dlg, kStatusTimer);
    EndDialog(dlg, 0);
}

// -------------------------------------------------------------- self-test ---

struct SelfTestOutcome
{
    bool         attempted = false;
    bool         passed = false;
    std::wstring message;
};

std::wstring ExtractProbeStamp(const std::wstring& text)
{
    size_t pos = text.find(L"RESULT local=");
    if (pos == std::wstring::npos)
        return std::wstring();
    pos += wcslen(L"RESULT local=");
    size_t end = text.find(L" utc=", pos);
    if (end == std::wstring::npos)
        return std::wstring();
    return text.substr(pos, end - pos);
}

int64_t ExpectedFakeTime()
{
    if (g.freeze)
        return g.cfg.targetUtc100ns;
    return TsNowUtc100ns() + g.cfg.delta100ns;
}

bool StampMatches(const std::wstring& stamp)
{
    std::wstring expected = TsFormatLocal(ExpectedFakeTime());
    return stamp.size() >= 13 && expected.size() >= 13 &&
           stamp.compare(0, 13, expected, 0, 13) == 0;
}

// Injects into a probe we launch ourselves: proves that the hook DLL and the
// injection path work, independent of the watched folder permissions.
SelfTestOutcome RunEngineSelfTest()
{
    SelfTestOutcome outcome;
    outcome.attempted = true;

    std::wstring source = TsJoinPath(g.exeDir, L"TimeProbe.exe");
    if (!TsFileExists(source))
    {
        outcome.message = L"[selftest] 引擎: FAIL 找不到 " + source;
        return outcome;
    }

    // Keep the self-test files next to the exe: %TEMP% is not always writable
    // for sandboxed processes.
    const DWORD pid = GetCurrentProcessId();
    wchar_t probe[MAX_PATH * 2];
    wchar_t outPath[MAX_PATH * 2];
    swprintf_s(probe, L"%s\\TimeShiftSelfTest_engine_%lu.exe", g.exeDir.c_str(), (unsigned long)pid);
    swprintf_s(outPath, L"%s\\TimeShiftSelfTest_engine_%lu.txt", g.exeDir.c_str(), (unsigned long)pid);
    DeleteFileW(probe);
    DeleteFileW(outPath);

    if (!CopyFileW(source.c_str(), probe, FALSE))
    {
        outcome.message = L"[selftest] 引擎: FAIL 无法复制测试程序（错误 " +
                          std::to_wstring(GetLastError()) + L"）";
        return outcome;
    }

    wchar_t command[2048];
    swprintf_s(command, L"\"%s\" --delay 800 --quiet --out \"%s\"", probe, outPath);

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, CREATE_SUSPENDED,
                        nullptr, nullptr, &si, &pi))
    {
        outcome.message = L"[selftest] 引擎: FAIL 无法启动测试程序（错误 " +
                          std::to_wstring(GetLastError()) + L"）";
        DeleteFileW(probe);
        return outcome;
    }

    bool is32 = false;
    if (!TsIsProcess32Bit(pi.hProcess, &is32))
        is32 = false;

    std::wstring reason;
    bool injected = TsInjectProcessNow(pi.hProcess, pi.dwProcessId, is32, g.cfg, g.paths, &reason);
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, 8000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    std::wstring text;
    bool haveOutput = TsReadTextFileUtf8(outPath, text);
    DeleteFileW(outPath);
    DeleteFileW(probe);

    if (!injected)
    {
        outcome.message = L"[selftest] 引擎: FAIL 注入失败：" + reason;
        return outcome;
    }
    if (!haveOutput || text.find(L"RESULT local=") == std::wstring::npos)
    {
        outcome.message = L"[selftest] 引擎: FAIL 测试程序没有产生结果";
        return outcome;
    }

    std::wstring stamp = ExtractProbeStamp(text);
    outcome.passed = StampMatches(stamp);
    outcome.message = outcome.passed
                          ? L"[selftest] 引擎: PASS 注入正常，读到 " + stamp
                          : L"[selftest] 引擎: FAIL 读到 " + stamp + L"，期望 " +
                                TsFormatLocal(ExpectedFakeTime());
    return outcome;
}

// Launches a probe from inside the watched directory and lets the monitor pick
// it up: proves path matching + detection + injection.
SelfTestOutcome RunFolderSelfTest(const std::wstring& dir)
{
    SelfTestOutcome outcome;

    std::wstring source = TsJoinPath(g.exeDir, L"TimeProbe.exe");
    if (!TsFileExists(source))
    {
        outcome.message = L"[selftest] 目录: FAIL 找不到 " + source;
        return outcome;
    }

    const DWORD pid = GetCurrentProcessId();
    wchar_t name[64];
    swprintf_s(name, L"TimeShiftSelfTest_%lu.exe", (unsigned long)pid);
    std::wstring probePath = TsJoinPath(dir, name);

    wchar_t outPath[MAX_PATH * 2];
    swprintf_s(outPath, L"%s\\TimeShiftSelfTest_%lu.txt", g.exeDir.c_str(), (unsigned long)pid);
    DeleteFileW(outPath);
    DeleteFileW(probePath.c_str());

    if (!CopyFileW(source.c_str(), probePath.c_str(), FALSE))
    {
        DWORD error = GetLastError();
        outcome.message = L"[selftest] 目录: 跳过（无法写入监控目录，错误 " +
                          std::to_wstring(error) +
                          L"）。这不影响监控目录中已有的 exe，自检只是无法放置探针。";
        return outcome;
    }

    outcome.attempted = true;

    wchar_t command[2048];
    swprintf_s(command, L"\"%s\" --delay 900 --quiet --out \"%s\"", probePath.c_str(), outPath);

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &si, &pi))
    {
        outcome.message = L"[selftest] 目录: FAIL 无法启动测试程序（错误 " +
                          std::to_wstring(GetLastError()) + L"）";
        DeleteFileW(probePath.c_str());
        return outcome;
    }

    WaitForSingleObject(pi.hProcess, 8000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    std::wstring text;
    bool haveOutput = TsReadTextFileUtf8(outPath, text);
    DeleteFileW(outPath);
    DeleteFileW(probePath.c_str());

    if (!haveOutput || text.find(L"RESULT local=") == std::wstring::npos)
    {
        outcome.message = L"[selftest] 目录: FAIL 测试程序没有产生结果（可能无法运行）";
        return outcome;
    }

    std::wstring stamp = ExtractProbeStamp(text);
    outcome.passed = StampMatches(stamp);
    outcome.message = outcome.passed
                          ? L"[selftest] 目录: PASS 监控目录内启动的程序读到 " + stamp
                          : L"[selftest] 目录: FAIL 程序读到 " + stamp + L"，期望 " +
                                TsFormatLocal(ExpectedFakeTime()) + L"，未被注入";
    return outcome;
}

void RunSelfTest(HWND dlg)
{
    if (!g.running)
    {
        AppendLog(L"[selftest] 请先点“开始监控”");
        return;
    }

    if (IsDlgButtonChecked(dlg, IDC_CHK_FILES) == BST_CHECKED)
    {
        SelfTestOutcome engine = RunEngineSelfTest();
        AppendLog(engine.message);
        AppendLog(engine.passed ? L"[selftest] PARTIAL 引擎正常；请重新启动选中的 EXE 验证文件监控"
                                : L"[selftest] FAIL 注入引擎异常");
        return;
    }

    std::wstring dir = TrimW(GetDlgText(dlg, IDC_EDIT_DIR));
    if (dir.empty() || !TsIsDirectory(dir))
    {
        AppendLog(L"[selftest] 监控目录无效");
        return;
    }

    AppendLog(L"[selftest] 开始自检 ...");

    SelfTestOutcome engine = RunEngineSelfTest();
    AppendLog(engine.message);

    SelfTestOutcome folder = RunFolderSelfTest(dir);
    AppendLog(folder.message);

    if (engine.passed && folder.passed)
    {
        AppendLog(L"[selftest] PASS 注入内核与目录监控都正常");
    }
    else if (engine.passed && !folder.attempted)
    {
        AppendLog(L"[selftest] PARTIAL 注入内核正常；目录不可写只影响自检，"
                  L"不影响监控目录中已有的 exe");
    }
    else
    {
        AppendLog(L"[selftest] FAIL 请根据上面两条结果排查（见 README 第 5 节）");
    }
}

// ------------------------------------------------------------- elevation ---

std::wstring OriginalArguments()
{
    const wchar_t* cursor = GetCommandLineW();
    if (*cursor == L'"')
    {
        ++cursor;
        while (*cursor && *cursor != L'"')
            ++cursor;
        if (*cursor == L'"')
            ++cursor;
    }
    else
    {
        while (*cursor && *cursor != L' ')
            ++cursor;
    }
    while (*cursor == L' ')
        ++cursor;
    return cursor;
}

std::wstring InstalledGuiPath()
{
    wchar_t programFiles[MAX_PATH + 1] = {};
    DWORD length = GetEnvironmentVariableW(L"ProgramFiles", programFiles, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return L"C:\\Program Files\\TimeShift\\x64\\TimeShiftGui.exe";
    return std::wstring(programFiles, length) + L"\\TimeShift\\x64\\TimeShiftGui.exe";
}

// When started without full rights (e.g. directly from the workspace), restart
// through the shell / installed copy which gets the full administrator token.
void HandOffToElevatedCopy(HWND dlg)
{
    if (g.integrityRid >= SECURITY_MANDATORY_MEDIUM_RID || g_cli.noHandoff)
        return;

    std::wstring installed = InstalledGuiPath();
    std::wstring target = (_wcsicmp(g.exePath.c_str(), installed.c_str()) == 0)
                              ? g.exePath
                              : installed;
    if (!TsFileExists(target))
        return;

    std::wstring args = OriginalArguments();
    args += L" --no-handoff";

    HINSTANCE result = ShellExecuteW(dlg, L"open", target.c_str(), args.c_str(),
                                     nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)result > 32)
    {
        CloseDialog(dlg);
    }
    else
    {
        AppendLog(L"[!] 以完整权限重启失败（错误 " + std::to_wstring((INT_PTR)result) +
                  L"）。请双击 StartTimeShift.cmd 启动。");
    }
}

void RestartElevated(HWND dlg)
{
    if (g.integrityRid < SECURITY_MANDATORY_MEDIUM_RID)
    {
        HandOffToElevatedCopy(dlg);
        return;
    }

    std::wstring dir = TrimW(GetDlgText(dlg, IDC_EDIT_DIR));
    SYSTEMTIME date = {};
    SYSTEMTIME tm = {};
    if (!ParseDateText(TrimW(GetDlgText(dlg, IDC_EDIT_DATE)), &date))
        GetLocalTime(&date);
    if (!ParseTimeText(TrimW(GetDlgText(dlg, IDC_EDIT_TIME)), &tm))
        tm.wHour = 10;

    const bool freeze = IsDlgButtonChecked(dlg, IDC_RADIO_FREEZE) == BST_CHECKED;
    const bool children = IsDlgButtonChecked(dlg, IDC_CHK_CHILDREN) == BST_CHECKED;
    int interval = _wtoi(TrimW(GetDlgText(dlg, IDC_EDIT_INTERVAL)).c_str());
    if (interval < 1)
        interval = 10;

    wchar_t params[2048];
    swprintf_s(params,
               L"--time \"%04u-%02u-%02u %02u:%02u:%02u\" --mode %s %s "
               L"--interval %d%s",
               date.wYear, date.wMonth, date.wDay,
               tm.wHour, tm.wMinute, tm.wSecond,
               freeze ? L"freeze" : L"offset",
               children ? L"--children" : L"--no-children",
               interval, g.running ? L" --start" : L"");

    std::wstring arguments;
    if (IsDlgButtonChecked(dlg, IDC_CHK_FILES) == BST_CHECKED) {
        for (const auto& file : TsSplitExeList(dir)) arguments += L"--exe \"" + file + L"\" ";
    } else arguments = L"--dir \"" + dir + L"\" ";
    arguments += params;
    HINSTANCE result = ShellExecuteW(dlg, L"runas", g.exePath.c_str(), arguments.c_str(), g.exeDir.c_str(),
                                     SW_SHOWNORMAL);
    if ((INT_PTR)result <= 32)
    {
        MessageBoxW(dlg,
                    L"提升权限失败（可能取消了 UAC 提示）。\r\n"
                    L"请关闭本窗口，右键 TimeShiftGui.exe → 以管理员身份运行。",
                    L"TimeShift", MB_ICONWARNING);
        return;
    }

    CloseDialog(dlg);
}

// ---------------------------------------------------------------- browse ---
void BrowseFolder(HWND dlg){
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog))))
    {
        MessageBoxW(dlg, L"无法打开选择目录的对话框", L"TimeShift", MB_ICONERROR);
        return;
    }

    DWORD flags = 0;
    dialog->GetOptions(&flags);
    const bool files = IsDlgButtonChecked(dlg, IDC_CHK_FILES) == BST_CHECKED;
    dialog->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                       (files ? (FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST) : FOS_PICKFOLDERS));
    if (files) {
        COMDLG_FILTERSPEC filter = { L"可执行程序 (*.exe)", L"*.exe" };
        dialog->SetFileTypes(1, &filter);
        dialog->SetTitle(L"选择一个或多个 EXE（Ctrl / Shift 多选）");
    }

    std::wstring current = TrimW(GetDlgText(dlg, IDC_EDIT_DIR));
    if (!current.empty() && !files)
    {
        IShellItem* folder = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(current.c_str(), nullptr,
                                                  IID_PPV_ARGS(&folder))))
        {
            dialog->SetFolder(folder);
            folder->Release();
        }
    }

    if (SUCCEEDED(dialog->Show(dlg)))
    {
        IShellItemArray* items = nullptr;
        if (SUCCEEDED(dialog->GetResults(&items)))
        {
            std::vector<std::wstring> paths;
            DWORD count = 0;
            items->GetCount(&count);
            for (DWORD i = 0; i < count; ++i) {
                IShellItem* item = nullptr;
                if (SUCCEEDED(items->GetItemAt(i, &item))) {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                        paths.push_back(path);
                        CoTaskMemFree(path);
                    }
                    item->Release();
                }
            }
            if (!paths.empty()) SetDlgItemTextW(dlg, IDC_EDIT_DIR, TsJoinExeList(paths).c_str());
            items->Release();
        }
    }
    dialog->Release();
}

// ------------------------------------------------------------ dialog init ---

void ApplyCommandLine(HWND dlg)
{
    if (!g_cli.dir.empty()) {
        SetDlgItemTextW(dlg, IDC_EDIT_DIR, g_cli.dir.c_str());
        CheckDlgButton(dlg, IDC_CHK_FILES, BST_UNCHECKED);
    }
    if (!g_cli.exes.empty()) {
        SetDlgItemTextW(dlg, IDC_EDIT_DIR, TsJoinExeList(g_cli.exes).c_str());
        CheckDlgButton(dlg, IDC_CHK_FILES, BST_CHECKED);
    }

    if (!g_cli.time.empty())
    {
        int64_t target = 0;
        std::wstring error;
        if (TsParseTargetTime(g_cli.time, &target, &error))
        {
            SYSTEMTIME local = {};
            if (TsUtcToLocalSystemTime(target, local))
            {
                SetDateControl(dlg, local);
                SetTimeControl(dlg, local);
            }
        }
    }

    if (g_cli.hasMode)
        CheckRadioButton(dlg, IDC_RADIO_OFFSET, IDC_RADIO_FREEZE,
                         g_cli.mode == kTsModeFreeze ? IDC_RADIO_FREEZE : IDC_RADIO_OFFSET);

    if (g_cli.hasChildren)
        CheckDlgButton(dlg, IDC_CHK_CHILDREN,
                       g_cli.children ? BST_CHECKED : BST_UNCHECKED);

    if (g_cli.interval > 0)
        SetDlgItemInt(dlg, IDC_EDIT_INTERVAL, (UINT)g_cli.interval, FALSE);
    if (g_cli.delayMs >= 0)
        SetDlgItemInt(dlg, IDC_EDIT_DELAY, (UINT)g_cli.delayMs, FALSE);
    if (g_cli.maxInjections >= 0)
        SetDlgItemInt(dlg, IDC_EDIT_MAXINJECT, (UINT)g_cli.maxInjections, FALSE);
}

void InitDialog(HWND dlg)
{
    g.dialog = dlg;
    SendDlgItemMessageW(dlg, IDC_EDIT_DIR, EM_SETLIMITTEXT, 262144, 0);


    SYSTEMTIME now = {};
    GetLocalTime(&now);
    SetDateControl(dlg, now);
    SYSTEMTIME ten = {};
    ten.wHour = 10;
    SetTimeControl(dlg, ten);

    CheckRadioButton(dlg, IDC_RADIO_OFFSET, IDC_RADIO_FREEZE, IDC_RADIO_OFFSET);
    CheckDlgButton(dlg, IDC_CHK_CHILDREN, BST_CHECKED);
    SetDlgItemInt(dlg, IDC_EDIT_INTERVAL, 10, FALSE);
    SetDlgItemInt(dlg, IDC_EDIT_DELAY, 0, FALSE);
    SetDlgItemInt(dlg, IDC_EDIT_MAXINJECT, 0, FALSE);
    SetDlgItemTextW(dlg, IDC_EDIT_LOG, L"");

    LoadSettings(dlg);
    if (!g.themeExplicit)
        g.themeDark = SystemPrefersDark();
    SetTheme(g.themeDark, false);
    ApplyCommandLine(dlg);
    EnsureUiResources(dlg);

    SetTimer(dlg, kStatusTimer, 500, nullptr);
    UpdateControls();

    if (!g.pathsError.empty())
        AppendLog(L"警告: " + g.pathsError);

    AppendLog(L"权限: " + PrivilegeText());
    if (g.integrityRid < SECURITY_MANDATORY_MEDIUM_RID)
    {
        AppendLog(L"警告: 当前为低完整性（受限）环境，无法注入普通程序。"
                  L"请从 C:\\Program Files\\TimeShift 运行，或双击 StartTimeShift.cmd。");
    }
    else if (!g.elevated)
    {
        AppendLog(L"提示: 当前不是管理员权限；若目标程序以管理员身份运行，"
                  L"注入会失败（日志显示 [!] 错误 5）。");
    }

    if (g_cli.autostart)
        PostMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDC_BTN_START, BN_CLICKED), 0);

    ApplyWindowIcon(dlg);

    // If the dialog does not fit the work area (high DPI / small screen),
    // give the space back by shrinking the log view instead of overflowing.
    {
        MONITORINFO info = { sizeof(info) };
        if (GetMonitorInfoW(MonitorFromWindow(dlg, MONITOR_DEFAULTTONEAREST), &info))
        {
            const int monitorAvailable = (info.rcWork.bottom - info.rcWork.top) - 40;
            const int available = g_cli.simulateAvail > 0 ? g_cli.simulateAvail : monitorAvailable;

            RECT windowRect = {};
            RECT clientRect = {};
            GetWindowRect(dlg, &windowRect);
            GetClientRect(dlg, &clientRect);
            const int frameWidth = (windowRect.right - windowRect.left) - clientRect.right;
            const int frameHeight = (windowRect.bottom - windowRect.top) - clientRect.bottom;
            const int contentLimit = available - frameHeight;
            const int clientHeight = clientRect.bottom;

            if (clientHeight > contentLimit)
            {
                HWND edit = GetDlgItem(dlg, IDC_EDIT_LOG);
                if (edit)
                {
                    RECT e = {};
                    GetWindowRect(edit, &e);
                    MapWindowPoints(nullptr, dlg, (POINT*)&e, 2);

                    const int deficit = clientHeight - contentLimit;
                    const int minHeight = 40 * g.unitY / 8;
                    int newHeight = (e.bottom - e.top) - deficit;
                    if (newHeight < minHeight)
                        newHeight = minHeight;

                    SetWindowPos(edit, nullptr, 0, 0, e.right - e.left, newHeight,
                                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

                    const int panelBottom = e.top + newHeight + 6 * g.unitY / 8;
                    const int newClientHeight = panelBottom + 10 * g.unitY / 8;

                    g.layoutWidth = clientRect.right;
                    g.layoutHeight = newClientHeight;
                    SetWindowPos(dlg, nullptr, 0, 0, clientRect.right + frameWidth,
                                 newClientHeight + frameHeight,
                                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
            }
        }
    }
    CenterWindow(dlg);

    if (g.screenshotPath.empty())
    {
        ShowWindow(dlg, SW_HIDE);
        if (!AnimateWindow(dlg, 160, AW_BLEND))
            ShowWindow(dlg, SW_SHOW);
    }

    if (!g.screenshotPath.empty())
        PostMessageW(dlg, kScreenshotMessage, 0, 0);
}

// -------------------------------------------------------------- dlg proc ---

INT_PTR CALLBACK DialogProc(HWND dlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_INITDIALOG:
        InitDialog(dlg);
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_BTN_BROWSE:
            BrowseFolder(dlg);
            return TRUE;

        case IDC_BTN_SELFTEST:
            RunSelfTest(dlg);
            return TRUE;

        case IDC_BTN_ELEVATE:
            RestartElevated(dlg);
            return TRUE;

        case IDC_BTN_START:
        case IDOK:
        {
            if (g.running)
                return TRUE;
            std::wstring error;
            if (!StartMonitoring(dlg, &error))
                MessageBoxW(dlg, error.c_str(), L"无法开始监控", MB_ICONWARNING);
            return TRUE;
        }

        case IDC_BTN_STOP:
            StopMonitoring();
            return TRUE;

        case IDC_BTN_CLEAR:
            SetDlgItemTextW(dlg, IDC_EDIT_LOG, L"");
            return TRUE;

        case IDC_BTN_THEME:
            SetTheme(!g.themeDark, true);
            SaveSettings(dlg);
            return TRUE;

        case IDC_BTN_MIN:
            ShowWindow(dlg, SW_MINIMIZE);
            return TRUE;

        case IDC_BTN_CLOSE:
            CloseDialog(dlg);
            return TRUE;

        case IDCANCEL:
            CloseDialog(dlg);
            return TRUE;
        }
        return FALSE;

    case WM_CLOSE:
        CloseDialog(dlg);
        return TRUE;

    case WM_SIZE:
        // Keep the fixed layout even if the window is snapped or dragged to a
        // screen edge (Aero Snap would otherwise resize it).
        if (wParam != SIZE_MINIMIZED && g.uiReady && g.dialog == dlg &&
            g.unitX > 0 && g.unitY > 0)
        {
            static bool adjusting = false;
            const int wantW = g.layoutWidth > 0 ? g.layoutWidth : 440 * g.unitX / 4;
            const int wantH = g.layoutHeight > 0 ? g.layoutHeight : 312 * g.unitY / 8;
            RECT client = {};
            GetClientRect(dlg, &client);
            if (!adjusting && (client.right != wantW || client.bottom != wantH))
            {
                adjusting = true;
                SetWindowPos(dlg, nullptr, 0, 0, wantW, wantH,
                             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                adjusting = false;
            }
        }
        return TRUE;

    case WM_NCCALCSIZE:
        if (wParam)
            return 0;              // client area covers the whole window
        break;

    case WM_NCHITTEST:
    {
        LRESULT hit = DefWindowProcW(dlg, WM_NCHITTEST, wParam, lParam);
        if (hit != HTCLIENT)
            return HTCLIENT;       // no resize borders on a fixed-size window
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ScreenToClient(dlg, &pt);
        const int headerHeight = 40 * g.unitY / 8;
        if (pt.y >= 0 && pt.y < headerHeight)
            return HTCAPTION;      // drag the window by its header
        return HTCLIENT;
    }

    case WM_NCLBUTTONDBLCLK:
        return 0;                  // no maximize on header double click

    case WM_SETTINGCHANGE:
        if (!g.themeExplicit && wParam == 0)
            SetTheme(SystemPrefersDark(), true);
        return TRUE;

    case WM_ERASEBKGND:
        return TRUE;

    case WM_PAINT:
    {
        PAINTSTRUCT ps = {};
        HDC dc = BeginPaint(dlg, &ps);
        RECT client = {};
        GetClientRect(dlg, &client);
        if (client.right > 0 && client.bottom > 0)
        {
            HDC memory = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, client.right, client.bottom);
            HGDIOBJ old = SelectObject(memory, bitmap);
            DrawUi(dlg, memory);
            BitBlt(dc, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
            SelectObject(memory, old);
            DeleteObject(bitmap);
            DeleteDC(memory);
        }
        EndPaint(dlg, &ps);
        return TRUE;
    }

    case WM_PRINTCLIENT:
        DrawUi(dlg, (HDC)wParam);
        return TRUE;

    case WM_CTLCOLOREDIT:
    {
        HDC dc = (HDC)wParam;
        SetTextColor(dc, g_pal.fieldText);
        SetBkColor(dc, g_pal.fieldBg);
        return (INT_PTR)g.fieldBrush;
    }

    case WM_CTLCOLORSTATIC:
    {
        HDC dc = (HDC)wParam;
        HWND control = (HWND)lParam;
        if (control == GetDlgItem(dlg, IDC_EDIT_LOG))
        {
            SetTextColor(dc, g_pal.text);
            SetBkColor(dc, g_pal.panel);
            return (INT_PTR)g.whiteBrush;
        }
        const int controlId = GetDlgCtrlID(control);
        if (control == GetDlgItem(dlg, IDC_STATIC_HINT) ||
            (controlId >= IDC_LBL_INTERVAL && controlId <= IDC_LBL_UNIT_COUNT))
            SetTextColor(dc, g_pal.hint);
        else if (control == GetDlgItem(dlg, IDC_STATIC_STATUS))
            SetTextColor(dc, g_pal.status);
        else
            SetTextColor(dc, g_pal.label);
        SetBkColor(dc, g_pal.bg);
        SetBkMode(dc, TRANSPARENT);
        return (INT_PTR)g.bgBrush;
    }

    case WM_DRAWITEM:
        DrawOwnerButton((LPDRAWITEMSTRUCT)lParam);
        return TRUE;

    case WM_TIMER:
        if (wParam == kThemeTimer)
        {
            const DWORD elapsed = GetTickCount() - g.tweenStart;
            double amount = elapsed >= 160 ? 1.0 : (double)elapsed / 160.0;
            amount = amount * amount * (3.0 - 2.0 * amount);   // smoothstep
            g_pal = LerpPalette(g.tweenFrom, g.tweenTo, amount);
            RebuildBrushes();
            RedrawWindow(dlg, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            if (elapsed >= 160)
            {
                KillTimer(dlg, kThemeTimer);
                g.tweening = false;
            }
            return TRUE;
        }

        if (wParam == kStatusTimer)
        {
            if (g.running && g.engine.Finished())
            {
                g.engine.Stop();
                g.running = false;
                AppendLog(L"====== 已达到注入上限，自动停止监控 ======");
                UpdateControls();
                return TRUE;
            }

            UpdateStatusText();
            return TRUE;
        }
        return FALSE;

    case kAppendLogMessage:
    {
        std::wstring* line = (std::wstring*)lParam;
        if (line)
        {
            AppendLog(*line);
            delete line;
        }
        return TRUE;
    }

    case kScreenshotMessage:
        // Make sure the dialog and its children are visible (and painted)
        // before rendering it to a bitmap.
        ShowWindow(dlg, SW_SHOWNOACTIVATE);
        UpdateWindow(dlg);

        // Pump messages while waiting so log lines posted by the engine show up.
        const DWORD total = 500 + (DWORD)(g_cli.screenshotDelayMs > 0 ? g_cli.screenshotDelayMs : 0);
        const DWORD started = GetTickCount();
        while (GetTickCount() - started < total)
        {
            MSG msg = {};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            Sleep(10);
        }

        CaptureWindow(dlg, g.screenshotPath);
        CloseDialog(dlg);
        return TRUE;

    }
    return FALSE;
}

// --------------------------------------------------------------- startup ---

void ParseCommandLine()
{
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return;

    for (int i = 1; i < argc; ++i)
    {
        std::wstring arg = argv[i];
        if (arg == L"--dir" && i + 1 < argc)
        {
            g_cli.dir = argv[++i];
            g_cli.exes.clear();
        }
        else if (arg == L"--exe" && i + 1 < argc)
        {
            g_cli.dir.clear();
            g_cli.exes.push_back(argv[++i]);
        }
        else if (arg == L"--time" && i + 1 < argc)
            g_cli.time = argv[++i];
        else if (arg == L"--mode" && i + 1 < argc)
        {
            g_cli.hasMode = true;
            g_cli.mode = _wcsicmp(argv[++i], L"freeze") == 0 ? kTsModeFreeze : kTsModeOffset;
        }
        else if (arg == L"--interval" && i + 1 < argc)
            g_cli.interval = _wtoi(argv[++i]);
        else if (arg == L"--children")
        {
            g_cli.hasChildren = true;
            g_cli.children = true;
        }
        else if (arg == L"--no-children")
        {
            g_cli.hasChildren = true;
            g_cli.children = false;
        }
        else if (arg == L"--start")
            g_cli.autostart = true;
        else if (arg == L"--log" && i + 1 < argc)
            g.logPath = argv[++i];
        else if (arg == L"--no-handoff")
            g_cli.noHandoff = true;
        else if (arg == L"--screenshot" && i + 1 < argc)
            g.screenshotPath = argv[++i];
        else if (arg == L"--screenshot-delay" && i + 1 < argc)
            g_cli.screenshotDelayMs = _wtoi(argv[++i]);
        else if (arg == L"--icon-preview" && i + 1 < argc)
            g_cli.iconPreview = argv[++i];
        else if (arg == L"--simulate-avail" && i + 1 < argc)
            g_cli.simulateAvail = _wtoi(argv[++i]);
        else if (arg == L"--delay" && i + 1 < argc)
            g_cli.delayMs = _wtoi(argv[++i]);
        else if ((arg == L"--max-injections" || arg == L"--max") && i + 1 < argc)
            g_cli.maxInjections = _wtoi(argv[++i]);
    }

    LocalFree(argv);
}
} // namespace

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int)
{
    // Render at the real monitor DPI instead of letting the shell bitmap-scale
    // the window (text stays sharp at 125% / 150%).
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    ParseCommandLine();
    if (!g_cli.iconPreview.empty())
    {
        SaveIconPreview(g_cli.iconPreview, 128);
        return 0;
    }


    INITCOMMONCONTROLSEX controls = {};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_DATE_CLASSES | ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&controls);

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    TsGetModulePath(nullptr, g.exePath);
    TsGetDirectoryOf(g.exePath, g.exeDir);
    if (!TsResolveInjectionPaths(nullptr, &g.paths, &g.pathsError))
        g.pathsError = g.pathsError.empty() ? L"找不到 TimeShiftHook64.dll" : g.pathsError;

    if (!g.logPath.empty())
    {
        g.logFile = _wfsopen(g.logPath.c_str(), L"ab", _SH_DENYWR);
    }

    INT_PTR result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_MAIN), nullptr,
                                     DialogProc, 0);

    if (g.logFile)
    {
        fclose(g.logFile);
        g.logFile = nullptr;
    }

    if (SUCCEEDED(hr))
        CoUninitialize();
    return (int)result;
}
