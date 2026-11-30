#include "ts_common.h"

#include <stdio.h>
#include <string.h>

void TsMakeConfigMappingName(wchar_t* buf, size_t cch, DWORD pid)
{
    swprintf_s(buf, cch, L"Local\\TimeShiftCfg.%lu", (unsigned long)pid);
}

void TsMakeReadyEventName(wchar_t* buf, size_t cch, DWORD pid)
{
    swprintf_s(buf, cch, L"Local\\TimeShiftReady.%lu", (unsigned long)pid);
}

HANDLE TsCreateConfigMapping(DWORD pid, const TsConfig& cfg)
{
    wchar_t name[128];
    TsMakeConfigMappingName(name, _countof(name), pid);

    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                        (DWORD)sizeof(TsConfig), name);
    if (!mapping)
        return nullptr;

    void* view = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(TsConfig));
    if (!view)
    {
        CloseHandle(mapping);
        return nullptr;
    }
    memcpy(view, &cfg, sizeof(TsConfig));
    FlushViewOfFile(view, sizeof(TsConfig));
    UnmapViewOfFile(view);
    return mapping;
}

bool TsReadOwnConfig(TsConfig& cfg)
{
    wchar_t name[128];
    TsMakeConfigMappingName(name, _countof(name), GetCurrentProcessId());

    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    if (!mapping)
        return false;

    bool ok = false;
    void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(TsConfig));
    if (view)
    {
        memcpy(&cfg, view, sizeof(TsConfig));
        UnmapViewOfFile(view);
        ok = true;
    }
    CloseHandle(mapping);
    return ok;
}

void TsSignalReady()
{
    wchar_t name[128];
    TsMakeReadyEventName(name, _countof(name), GetCurrentProcessId());

    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    if (ev)
    {
        SetEvent(ev);
        CloseHandle(ev);
    }
}

bool TsGetModulePath(HMODULE mod, std::wstring& out)
{
    wchar_t buf[4096];
    DWORD n = GetModuleFileNameW(mod, buf, (DWORD)_countof(buf));
    if (n == 0 || n >= _countof(buf))
        return false;
    out.assign(buf, n);
    return true;
}

std::wstring TsBaseNameOf(const std::wstring& path)
{
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos)
        return path;
    return path.substr(pos + 1);
}

bool TsGetDirectoryOf(const std::wstring& path, std::wstring& dir)
{
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos)
        return false;
    if (pos == 2 && path[1] == L':')          // "C:\foo" -> "C:\"
    {
        dir = path.substr(0, 3);
        return true;
    }
    dir = path.substr(0, pos);
    return !dir.empty();
}

std::wstring TsJoinPath(const std::wstring& dir, const wchar_t* leaf)
{
    std::wstring out = dir;
    if (!out.empty() && out.back() != L'\\' && out.back() != L'/')
        out.push_back(L'\\');
    out.append(leaf);
    return out;
}

bool TsFileExists(const std::wstring& path)
{
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool TsNormalizeDir(const std::wstring& path, std::wstring& out)
{
    if (path.empty())
        return false;

    wchar_t buffer[32768];
    DWORD n = GetFullPathNameW(path.c_str(), (DWORD)_countof(buffer), buffer, nullptr);
    if (n == 0 || n >= _countof(buffer))
        return false;

    std::wstring full(buffer, n);
    while (full.size() > 3 && (full.back() == L'\\' || full.back() == L'/'))
        full.pop_back();

    out = full;
    return true;
}

bool TsIsDirectory(const std::wstring& path)
{
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool TsPathUnderDir(const std::wstring& image, const std::wstring& dir)
{
    if (dir.empty())
        return false;

    const bool dirIsRoot = dir.back() == L'\\' || dir.back() == L'/';

    auto under = [&](const std::wstring& path) -> bool
    {
        if (path.size() <= dir.size())
            return false;
        if (_wcsnicmp(path.c_str(), dir.c_str(), dir.size()) != 0)
            return false;
        if (dirIsRoot)
            return true;   // "D:\" already includes the separator
        wchar_t sep = path[dir.size()];
        return sep == L'\\' || sep == L'/';
    };

    if (under(image))
        return true;

    // The process may have been started through an 8.3 short name; compare the
    // long form as well (only worth doing when the path looks short).
    if (image.find(L'~') != std::wstring::npos)
    {
        wchar_t longPath[32768];
        DWORD n = GetLongPathNameW(image.c_str(), longPath, (DWORD)_countof(longPath));
        if (n > 0 && n < _countof(longPath))
        {
            std::wstring expanded(longPath, n);
            if (_wcsicmp(expanded.c_str(), image.c_str()) != 0 && under(expanded))
                return true;
        }
    }
    return false;
}

bool TsNormalizeExePath(const std::wstring& path, std::wstring& out)
{
    std::wstring full;
    if (!TsNormalizeDir(path, full) || !TsFileExists(full)) return false;
    if (full.size() < 4 || _wcsicmp(full.c_str() + full.size() - 4, L".exe") != 0)
        return false;
    HANDLE file = CreateFileW(full.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    wchar_t buffer[32768];
    DWORD n = GetFinalPathNameByHandleW(file, buffer, _countof(buffer), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(file);
    if (!n || n >= _countof(buffer)) return false;
    full.assign(buffer, n);
    if (full.compare(0, 8, L"\\\\?\\UNC\\") == 0) full = L"\\\\" + full.substr(8);
    else if (full.compare(0, 4, L"\\\\?\\") == 0) full.erase(0, 4);
    out = full;
    return true;
}

bool TsMatchesTarget(const std::wstring& image, const std::wstring& dir,
                     const std::vector<std::wstring>& files)
{
    if (files.empty()) return TsPathUnderDir(image, dir);
    for (const auto& file : files)
        if (_wcsicmp(image.c_str(), file.c_str()) == 0) return true;
    std::wstring normalized;
    if (!TsNormalizeExePath(image, normalized)) return false;
    for (const auto& file : files)
        if (_wcsicmp(normalized.c_str(), file.c_str()) == 0) return true;
    return false;
}

std::vector<std::wstring> TsSplitExeList(const std::wstring& text)
{
    std::vector<std::wstring> files;
    size_t start = 0;
    do {
        size_t end = text.find(L'|', start);
        std::wstring item = text.substr(start, end == std::wstring::npos ? end : end - start);
        size_t first = item.find_first_not_of(L" \t\r\n\"");
        if (first != std::wstring::npos)
            files.push_back(item.substr(first, item.find_last_not_of(L" \t\r\n\"") - first + 1));
        if (end == std::wstring::npos) break;
        start = end + 1;
    } while (start <= text.size());
    return files;
}

std::wstring TsJoinExeList(const std::vector<std::wstring>& files)
{
    std::wstring result;
    for (const auto& file : files) {
        if (!result.empty()) result += L" | ";
        result += file;
    }
    return result;
}

bool TsReadTextFileUtf8(const std::wstring& path, std::wstring& out)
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

bool TsWriteTextFileUtf8(const std::wstring& path, const std::wstring& text)
{
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0,
                                    nullptr, nullptr);
    if (bytes < 0)
        return false;

    std::string utf8((size_t)bytes, '\0');
    if (bytes > 0)
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &utf8[0], bytes,
                            nullptr, nullptr);

    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;

    DWORD written = 0;
    BOOL ok = WriteFile(file, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    CloseHandle(file);
    return ok && written == utf8.size();
}

bool TsResolveToolFile(HMODULE self, const wchar_t* fileName, std::wstring& out)
{
    std::wstring selfPath;
    if (!TsGetModulePath(self, selfPath))
    {
        out = fileName;
        return false;
    }

    std::wstring dir;
    if (!TsGetDirectoryOf(selfPath, dir))
        dir = L".";

    std::wstring candidate = TsJoinPath(dir, fileName);
    if (TsFileExists(candidate))
    {
        out = candidate;
        return true;
    }

    // <root>\bin\x64\...  ->  <root>\bin\x86\... and vice versa.
    std::wstring parent;
    if (TsGetDirectoryOf(dir, parent))
    {
        std::wstring leaf = TsBaseNameOf(dir);
        const wchar_t* sibling = nullptr;
        if (_wcsicmp(leaf.c_str(), L"x64") == 0)
            sibling = L"x86";
        else if (_wcsicmp(leaf.c_str(), L"x86") == 0)
            sibling = L"x64";

        if (sibling)
        {
            std::wstring alt = TsJoinPath(TsJoinPath(parent, sibling), fileName);
            if (TsFileExists(alt))
            {
                out = alt;
                return true;
            }
        }
        std::wstring alt2 = TsJoinPath(parent, fileName);
        if (TsFileExists(alt2))
        {
            out = alt2;
            return true;
        }
    }

    out = candidate;
    return false;
}
