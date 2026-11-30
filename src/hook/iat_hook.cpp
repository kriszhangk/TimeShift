#include "iat_hook.h"
#include "hook_state.h"

#include <delayimp.h>
#include <psapi.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

namespace
{
typedef FARPROC (WINAPI* FnGetProcAddress)(HMODULE, LPCSTR);
typedef HMODULE (WINAPI* FnLoadLibraryW)(LPCWSTR);
typedef HMODULE (WINAPI* FnLoadLibraryA)(LPCSTR);
typedef HMODULE (WINAPI* FnLoadLibraryExW)(LPCWSTR, HANDLE, DWORD);
typedef HMODULE (WINAPI* FnLoadLibraryExA)(LPCSTR, HANDLE, DWORD);

HMODULE            g_self         = nullptr;
HMODULE            g_protected[8] = {};
size_t             g_protectedCount = 0;
const TsApiTarget* g_targets      = nullptr;
size_t             g_targetCount  = 0;

FnGetProcAddress  g_pGetProcAddress = nullptr;
FnLoadLibraryW    g_pLoadLibraryW   = nullptr;
FnLoadLibraryA    g_pLoadLibraryA   = nullptr;
FnLoadLibraryExW  g_pLoadLibraryExW = nullptr;
FnLoadLibraryExA  g_pLoadLibraryExA = nullptr;

SRWLOCK g_lock = SRWLOCK_INIT;

struct RealSlot { void* real; void* repl; };
RealSlot    g_realSlots[512];
LONG        g_realCount = 0;

struct NameSlot { const char* name; void* real; };
NameSlot    g_nameSlots[64];
LONG        g_nameCount = 0;

struct ModSlot { HMODULE mod; bool isTime; };
ModSlot     g_modSlots[128];
LONG        g_modCount = 0;

thread_local bool t_inSweep = false;
volatile LONG g_slotsPatched = 0;
bool g_firstSweepLogged = false;

void RecordRealLocked(const char* name, void* real, void* repl)
{
    if (!real || real == repl)
        return;
    for (LONG i = 0; i < g_realCount; ++i)
    {
        if (g_realSlots[i].real == real)
            return;
    }
    if (g_realCount >= (LONG)_countof(g_realSlots))
        return;
    g_realSlots[g_realCount].real = real;
    g_realSlots[g_realCount].repl = repl;
    ++g_realCount;

    if (name)
    {
        for (LONG i = 0; i < g_nameCount; ++i)
        {
            if (strcmp(g_nameSlots[i].name, name) == 0)
                return;
        }
        if (g_nameCount < (LONG)_countof(g_nameSlots))
        {
            g_nameSlots[g_nameCount].name = name;
            g_nameSlots[g_nameCount].real = real;
            ++g_nameCount;
        }
    }
}

void RefreshRealAddressesLocked()
{
    for (size_t i = 0; i < g_targetCount; ++i)
    {
        const TsApiTarget& t = g_targets[i];
        for (const wchar_t* const* d = t.dlls; *d; ++d)
        {
            HMODULE mod = GetModuleHandleW(*d);
            if (!mod)
                continue;
            FARPROC real = g_pGetProcAddress ? g_pGetProcAddress(mod, t.name)
                                             : ::GetProcAddress(mod, t.name);
            if (real)
                RecordRealLocked(t.name, (void*)real, t.replacement);
        }
    }
}

bool ComputeIsTimeModule(HMODULE mod)
{
    wchar_t path[512];
    DWORD n = GetModuleFileNameW(mod, path, (DWORD)_countof(path));
    if (n == 0 || n >= _countof(path))
        return false;

    const wchar_t* base = wcsrchr(path, L'\\');
    base = base ? base + 1 : path;

    static const wchar_t* const kNames[] = {
        L"kernel32.dll", L"kernelbase.dll", L"ntdll.dll",
        L"ucrtbase.dll", L"msvcrt.dll", L"ucrtbased.dll", L"msvcrtd.dll",
        L"api-ms-win-crt-time-l1-1-0.dll",
        L"api-ms-win-core-sysinfo-l1-1-0.dll"
    };
    for (size_t i = 0; i < _countof(kNames); ++i)
    {
        if (_wcsicmp(base, kNames[i]) == 0)
            return true;
    }
    if (_wcsnicmp(base, L"api-ms-win-crt-time", 19) == 0)
        return true;
    if (_wcsnicmp(base, L"api-ms-win-core-sysinfo", 24) == 0)
        return true;
    return false;
}

bool IsTimeModuleLocked(HMODULE mod)
{
    for (LONG i = 0; i < g_modCount; ++i)
    {
        if (g_modSlots[i].mod == mod)
            return g_modSlots[i].isTime;
    }

    bool isTime = ComputeIsTimeModule(mod);
    if (g_modCount < (LONG)_countof(g_modSlots))
    {
        g_modSlots[g_modCount].mod    = mod;
        g_modSlots[g_modCount].isTime = isTime;
        ++g_modCount;
    }
    return isTime;
}

void PatchSlotInPlace(void** slot)
{
    void* current = *slot;
    if (!current)
        return;

    void* replacement = nullptr;
    for (LONG i = 0; i < g_realCount; ++i)
    {
        if (g_realSlots[i].real == current)
        {
            replacement = g_realSlots[i].repl;
            break;
        }
    }
    if (!replacement || replacement == current)
        return;

    DWORD oldProtect = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProtect))
        return;
    *slot = replacement;
    VirtualProtect(slot, sizeof(void*), oldProtect, &oldProtect);
    ++g_slotsPatched;
}

void PatchModuleInner(HMODULE mod)
{
    BYTE* base = (BYTE*)mod;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return;
    if (dos->e_lfanew <= 0 || dos->e_lfanew > 0x10000)
        return;

    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return;

#if defined(_WIN64)
    if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        return;
#else
    if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
        return;
#endif

    const IMAGE_DATA_DIRECTORY& importDir =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (importDir.VirtualAddress != 0 && importDir.Size != 0)
    {
        IMAGE_IMPORT_DESCRIPTOR* desc = (IMAGE_IMPORT_DESCRIPTOR*)(base + importDir.VirtualAddress);
        for (; desc->Name != 0; ++desc)
        {
            IMAGE_THUNK_DATA* thunk = (IMAGE_THUNK_DATA*)(base + (desc->OriginalFirstThunk
                                                                     ? desc->OriginalFirstThunk
                                                                     : desc->FirstThunk));
            void** iat = (void**)(base + desc->FirstThunk);
            for (; thunk->u1.Function != 0; ++thunk, ++iat)
            {
                if (IMAGE_SNAP_BY_ORDINAL(thunk->u1.Ordinal))
                    continue;
                PatchSlotInPlace(iat);
            }
        }
    }

    const IMAGE_DATA_DIRECTORY& delayDir =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
    if (delayDir.VirtualAddress != 0 && delayDir.Size != 0)
    {
        ImgDelayDescr* desc = (ImgDelayDescr*)(base + delayDir.VirtualAddress);
        for (; desc->rvaDLLName != 0; ++desc)
        {
            if ((desc->grAttrs & 1) == 0)   // dlattrRva
                continue;
            void** iat = (void**)(base + desc->rvaIAT);
            for (; *iat != nullptr; ++iat)
                PatchSlotInPlace(iat);
        }
    }
}

void PatchModuleSafe(HMODULE mod)
{
    __try
    {
        PatchModuleInner(mod);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        // A module that vanished or has a corrupt image: ignore it.
    }
}
} // namespace

void TsIatInit(HMODULE self, const TsApiTarget* targets, size_t count)
{
    g_self        = self;
    g_targets     = targets;
    g_targetCount = count;

    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    if (!k32)
        return;

    // Never patch the modules that implement these APIs: their internal calls
    // go through their own IAT and would bounce straight back into our hooks.
    g_protectedCount = 0;
    g_protected[g_protectedCount++] = k32;
    if (HMODULE kb = GetModuleHandleW(L"kernelbase.dll"))
        g_protected[g_protectedCount++] = kb;
    if (HMODULE nt = GetModuleHandleW(L"ntdll.dll"))
        g_protected[g_protectedCount++] = nt;

    g_pGetProcAddress = (FnGetProcAddress)::GetProcAddress(k32, "GetProcAddress");
    g_pLoadLibraryW   = (FnLoadLibraryW)::GetProcAddress(k32, "LoadLibraryW");
    g_pLoadLibraryA   = (FnLoadLibraryA)::GetProcAddress(k32, "LoadLibraryA");
    g_pLoadLibraryExW = (FnLoadLibraryExW)::GetProcAddress(k32, "LoadLibraryExW");
    g_pLoadLibraryExA = (FnLoadLibraryExA)::GetProcAddress(k32, "LoadLibraryExA");

    AcquireSRWLockExclusive(&g_lock);
    RefreshRealAddressesLocked();
    ReleaseSRWLockExclusive(&g_lock);
}

void TsIatPatchAll()
{
    if (!g_targets || g_targetCount == 0)
        return;
    if (t_inSweep)
        return;

    t_inSweep = true;
    AcquireSRWLockExclusive(&g_lock);
    RefreshRealAddressesLocked();

    HMODULE modules[1024];
    DWORD needed = 0;
    bool sawSelf = false;
    if (K32EnumProcessModules(GetCurrentProcess(), modules, (DWORD)sizeof(modules), &needed))
    {
        size_t count = needed / sizeof(HMODULE);
        if (count > _countof(modules))
            count = _countof(modules);
        for (size_t i = 0; i < count; ++i)
        {
            if (!modules[i])
                continue;
            if (modules[i] == g_self)
            {
                sawSelf = true;
                continue;
            }
            bool isProtected = false;
            for (size_t p = 0; p < g_protectedCount; ++p)
            {
                if (modules[i] == g_protected[p])
                {
                    isProtected = true;
                    break;
                }
            }
            if (isProtected)
                continue;
            PatchModuleSafe(modules[i]);
        }

        if (!g_firstSweepLogged)
        {
            g_firstSweepLogged = true;
            TsHookLog(L"first sweep: modules=%zu self=%p sawSelf=%d slotsPatched=%ld",
                      count, (void*)g_self, sawSelf ? 1 : 0, g_slotsPatched);
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    t_inSweep = false;
}

void* TsIatRealAddress(const char* name)
{
    if (!name)
        return nullptr;
    AcquireSRWLockShared(&g_lock);
    void* result = nullptr;
    for (LONG i = 0; i < g_nameCount; ++i)
    {
        if (strcmp(g_nameSlots[i].name, name) == 0)
        {
            result = g_nameSlots[i].real;
            break;
        }
    }
    ReleaseSRWLockShared(&g_lock);
    return result;
}

const TsApiTarget* TsIatSelfTargets(size_t* count)
{
    static const wchar_t* const kKernel[] = { L"kernelbase.dll", L"kernel32.dll", nullptr };
    static const TsApiTarget kTargets[] = {
        { "GetProcAddress",   (void*)&TsIatHookGetProcAddress,  kKernel },
        { "LoadLibraryW",     (void*)&TsIatHookLoadLibraryW,    kKernel },
        { "LoadLibraryA",     (void*)&TsIatHookLoadLibraryA,    kKernel },
        { "LoadLibraryExW",   (void*)&TsIatHookLoadLibraryExW,  kKernel },
        { "LoadLibraryExA",   (void*)&TsIatHookLoadLibraryExA,  kKernel },
    };
    if (count)
        *count = _countof(kTargets);
    return kTargets;
}

FARPROC WINAPI TsIatHookGetProcAddress(HMODULE module, LPCSTR name)
{
    TsRecursionGuard guard("GetProcAddress");
    if (!guard.ok())
        return g_pGetProcAddress ? g_pGetProcAddress(module, name)
                                 : ::GetProcAddress(module, name);

    FARPROC result = g_pGetProcAddress ? g_pGetProcAddress(module, name)
                                       : ::GetProcAddress(module, name);
    if (!result || !name || IS_INTRESOURCE(name) || !g_targets)
        return result;

    FARPROC replacement = nullptr;
    AcquireSRWLockShared(&g_lock);
    if (IsTimeModuleLocked(module))
    {
        for (size_t i = 0; i < g_targetCount; ++i)
        {
            if (strcmp(g_targets[i].name, name) == 0)
            {
                replacement = (FARPROC)g_targets[i].replacement;
                break;
            }
        }
    }
    ReleaseSRWLockShared(&g_lock);
    return replacement ? replacement : result;
}

namespace
{
void SweepAfterLoad()
{
    if (!t_inSweep)
        TsIatPatchAll();
}
} // namespace

HMODULE WINAPI TsIatHookLoadLibraryW(LPCWSTR name)
{
    TsRecursionGuard guard("LoadLibraryW");
    HMODULE mod = g_pLoadLibraryW ? g_pLoadLibraryW(name) : ::LoadLibraryW(name);
    if (mod && guard.ok())
        SweepAfterLoad();
    return mod;
}

HMODULE WINAPI TsIatHookLoadLibraryA(LPCSTR name)
{
    TsRecursionGuard guard("LoadLibraryA");
    HMODULE mod = g_pLoadLibraryA ? g_pLoadLibraryA(name) : ::LoadLibraryA(name);
    if (mod && guard.ok())
        SweepAfterLoad();
    return mod;
}

HMODULE WINAPI TsIatHookLoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags)
{
    TsRecursionGuard guard("LoadLibraryExW");
    HMODULE mod = g_pLoadLibraryExW ? g_pLoadLibraryExW(name, file, flags)
                                    : ::LoadLibraryExW(name, file, flags);
    if (mod && guard.ok())
        SweepAfterLoad();
    return mod;
}

HMODULE WINAPI TsIatHookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags)
{
    TsRecursionGuard guard("LoadLibraryExA");
    HMODULE mod = g_pLoadLibraryExA ? g_pLoadLibraryExA(name, file, flags)
                                    : ::LoadLibraryExA(name, file, flags);
    if (mod && guard.ok())
        SweepAfterLoad();
    return mod;
}
