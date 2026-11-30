// Exercise the real dialog resources and command handlers without displaying
// UAC or requiring administrator rights in CI.
#include "../src/gui/main.cpp"

namespace {
int failures = 0;
int requests = 0;
DWORD simulatedError = ERROR_CANCELLED;
std::wstring verb, executable, parameters, workingDir;

void Require(bool ok, const wchar_t* name) {
    if (!ok) { ++failures; wprintf(L"FAIL: %s\n", name); }
}

BOOL WINAPI CaptureElevation(SHELLEXECUTEINFOW* request) {
    ++requests;
    verb = request->lpVerb;
    executable = request->lpFile;
    parameters = request->lpParameters;
    workingDir = request->lpDirectory;
    Require((request->fMask & SEE_MASK_NOASYNC) != 0, L"synchronous shell dispatch");
    SetLastError(simulatedError);
    return FALSE;
}

INT_PTR CALLBACK TestDialog(HWND dlg, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) return TRUE;
    if (message == WM_COMMAND) return DialogProc(dlg, message, wParam, lParam);
    return FALSE;
}

std::wstring Option(const wchar_t* option) {
    int count = 0;
    LPWSTR* args = CommandLineToArgvW((L"TimeShiftGui.exe " + parameters).c_str(), &count);
    std::wstring value;
    for (int i = 1; args && i + 1 < count; ++i)
        if (wcscmp(args[i], option) == 0) { value = args[i + 1]; break; }
    if (args) LocalFree(args);
    return value;
}
}

int wmain() {
    HWND dlg = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_MAIN), nullptr, TestDialog, 0);
    if (!dlg) { wprintf(L"FAIL: create dialog (%lu)\n", GetLastError()); return 1; }
    g.dialog = dlg;
    g.exePath = L"D:\\Portable Apps\\TimeShift\\x64\\TimeShiftGui.exe";
    g.exeDir = L"D:\\Portable Apps\\TimeShift\\x64";
    g_cli.noHandoff = true;
    g.integrityRid = SECURITY_MANDATORY_LOW_RID;
    g_elevationLauncher = CaptureElevation;

    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDC_RADIO_DIR, BN_CLICKED), 0);
    Require(IsDlgButtonChecked(dlg, IDC_RADIO_DIR) == BST_CHECKED &&
            IsDlgButtonChecked(dlg, IDC_RADIO_FILES) == BST_UNCHECKED, L"directory selection is exclusive");
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDC_RADIO_FILES, BN_CLICKED), 0);
    Require(IsDlgButtonChecked(dlg, IDC_RADIO_FILES) == BST_CHECKED &&
            IsDlgButtonChecked(dlg, IDC_RADIO_DIR) == BST_UNCHECKED, L"EXE selection is exclusive");
    RECT input, directory, files, time;
    GetWindowRect(GetDlgItem(dlg, IDC_EDIT_DIR), &input);
    GetWindowRect(GetDlgItem(dlg, IDC_RADIO_DIR), &directory);
    GetWindowRect(GetDlgItem(dlg, IDC_RADIO_FILES), &files);
    GetWindowRect(GetDlgItem(dlg, IDC_EDIT_DATE), &time);
    Require(directory.top >= input.bottom && files.top == directory.top && directory.bottom <= time.top,
            L"target choices are directly beneath the target input");
    Require((GetWindowLongPtrW(GetDlgItem(dlg, IDC_RADIO_FILES), GWL_STYLE) & BS_TYPEMASK) == BS_AUTORADIOBUTTON,
            L"EXE choice is a radio button");

    SetDlgItemTextW(dlg, IDC_EDIT_DIR, L"D:\\Apps\\One.exe | E:\\Two Apps\\Two.exe");
    SetDlgItemTextW(dlg, IDC_EDIT_DATE, L"2020-05-01");
    SetDlgItemTextW(dlg, IDC_EDIT_TIME, L"12:34:56");
    CheckRadioButton(dlg, IDC_RADIO_OFFSET, IDC_RADIO_FREEZE, IDC_RADIO_FREEZE);
    SetDlgItemInt(dlg, IDC_EDIT_INTERVAL, 25, FALSE);
    SetDlgItemInt(dlg, IDC_EDIT_DELAY, 750, FALSE);
    SetDlgItemInt(dlg, IDC_EDIT_MAXINJECT, 12, FALSE);
    CheckDlgButton(dlg, IDC_CHK_CHILDREN, BST_UNCHECKED);
    g.logPath = L"D:\\Logs With Spaces\\session.log";
    g.running = true;
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDC_BTN_ELEVATE, BN_CLICKED), 0);
    Require(requests == 1 && verb == L"runas" && executable == g.exePath && workingDir == g.exeDir,
            L"low-integrity explicit button requests UAC for current portable executable");
    Require(Option(L"--exe") == L"D:\\Apps\\One.exe" && parameters.find(L"Two Apps\\Two.exe") != std::wstring::npos,
            L"both file selections survive restart");
    Require(Option(L"--time") == L"2020-05-01 12:34:56" && Option(L"--mode") == L"freeze" &&
            Option(L"--interval") == L"25" && Option(L"--delay") == L"750" && Option(L"--max-injections") == L"12" &&
            Option(L"--log") == g.logPath && parameters.find(L"--no-children") != std::wstring::npos &&
            parameters.find(L"--start") != std::wstring::npos, L"all monitoring settings survive restart");
    Require(IsWindow(dlg) && g.running && GetDlgText(dlg, IDC_EDIT_LOG).find(L"已取消") != std::wstring::npos,
            L"UAC cancellation preserves current monitoring and reports cancellation");

    simulatedError = ERROR_ACCESS_DENIED;
    g.integrityRid = SECURITY_MANDATORY_MEDIUM_RID;
    g.running = false;
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDC_RADIO_DIR, BN_CLICKED), 0);
    SetDlgItemTextW(dlg, IDC_EDIT_DIR, L"D:\\");
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDC_BTN_ELEVATE, BN_CLICKED), 0);
    Require(requests == 2 && Option(L"--dir") == L"D:\\" && parameters.find(L"--start") == std::wstring::npos,
            L"drive root and stopped state survive restart argument quoting");
    Require(IsWindow(dlg) && GetDlgText(dlg, IDC_EDIT_LOG).find(L"管理员重启失败") != std::wstring::npos,
            L"elevation errors stay visible without closing original window");
    DestroyWindow(dlg);
    g.dialog = nullptr;
    wprintf(L"GUI regression tests: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
