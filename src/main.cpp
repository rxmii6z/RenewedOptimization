// RenewedOptimization: less work for the main thread of GTA San Andreas 1.0 US.
#include <windows.h>
#include <d3d9.h>
#include <emmintrin.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr wchar_t ModName[] = L"RenewedOptimization";
constexpr char ModVersion[] = "1.1.0";

HMODULE g_self = nullptr;
std::wstring g_base;   // full path of the .asi without its extension: the ini and the log sit next to it, wherever that is
bool g_log = true;

void Log(const char* fmt, ...) {
    if (!g_log) return;
    FILE* f = nullptr;
    if (_wfopen_s(&f, (g_base + L".log").c_str(), L"a") != 0 || !f) return;
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
    fputc('\n', f); fclose(f);
}
int IniInt(const wchar_t* key, int byDefault) {
    return static_cast<int>(GetPrivateProfileIntW(ModName, key, byDefault, (g_base + L".ini").c_str()));
}

// ---- patches: nothing is written before the code there has been recognised --------------------------------------------
// File name of the module holding this address, for the log.
std::string OwnerOf(uintptr_t at) {
    HMODULE m = nullptr;
    char path[MAX_PATH] = "code made in memory";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<const char*>(at), &m))
        GetModuleFileNameA(m, path, MAX_PATH);
    const char* const name = strrchr(path, '\\');
    return name ? name + 1 : path;
}
bool Write(uintptr_t at, const void* data, size_t size) {
    DWORD old;
    if (!VirtualProtect(reinterpret_cast<void*>(at), size, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(reinterpret_cast<void*>(at), data, size);
    VirtualProtect(reinterpret_cast<void*>(at), size, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), size);
    return true;
}
// Points a call of the game at our function. If another mod already did, orig is that mod's function: both run.
template <class Fn>
bool HookCall(uintptr_t site, Fn hook, Fn& orig, uintptr_t expected) {
    const auto* p = reinterpret_cast<const uint8_t*>(site);
    if (p[0] != 0xE8) { Log("hook %08X: no call there (%02X), changed by another mod: skipped", unsigned(site), p[0]); return false; }
    const uintptr_t target = site + 5 + *reinterpret_cast<const int32_t*>(p + 1);
    if (target != expected) Log("hook %08X: already used by %s, both will run", unsigned(site), OwnerOf(target).c_str());
    orig = reinterpret_cast<Fn>(target);
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(hook) - (site + 5));
    return Write(site + 1, &rel, 4);
}
// Replaces N bytes of code, only if they are still those of the game.
template <size_t N>
bool Patch(uintptr_t at, const uint8_t (&expected)[N], const uint8_t (&code)[N]) {
    if (std::memcmp(reinterpret_cast<const void*>(at), expected, N) != 0) {
        Log("patch %08X: not the game's code, changed by another mod: skipped", unsigned(at));
        return false;
    }
    return Write(at, code, N);
}

// Where a module keeps the address of a function it imports, or null.
uintptr_t* FindImport(HMODULE mod, const char* dll, const char* function) {
    auto* const base = reinterpret_cast<uint8_t*>(mod);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!imports) return nullptr;
    for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); d->Name; ++d) {
        if (_stricmp(reinterpret_cast<const char*>(base + d->Name), dll) != 0 || !d->OriginalFirstThunk) continue;
        auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
        auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
        for (; name->u1.AddressOfData; ++name, ++slot)
            if (!IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) &&
                std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name, function) == 0)
                return reinterpret_cast<uintptr_t*>(&slot->u1.Function);
    }
    return nullptr;
}

#include "radar.inl"
#include "files.inl"
#include "shadow.inl"
#include "d3d.inl"
#include "filter.inl"
#include "models.inl"
#include "textures.inl"
#include "names.inl"

// ---- once per tick of the simulation, not while paused ----------------------------------------------------------------
// The call to CTheScripts::Process INSIDE CGame::Process. The call to CGame::Process itself (0x53E981) also runs on the
// frames without a tick when Renewed120 is there and was loaded first.
constexpr uintptr_t SITE_Tick = 0x53BFC7, EXPECT_Tick = 0x46A000;
using VoidFn = void(__cdecl*)();
VoidFn g_origTick = nullptr;

// Every asi is loaded and has made its changes by now: the place to look for the other mods.
void FirstTick() {
    LogRenderer();
    const bool split = g_splitTextures && InstallTextures();
    if (g_cullAreas || split) InstallRadar();
    if (g_fewerFiles) InstallFiles();
    if (g_fastShadows) InstallShadows();
    if (g_skipShadowColors || g_visibleReady) InstallShadowColors();
    if (g_skipSame) InstallD3D(*reinterpret_cast<IDirect3DDevice9**>(ADDR_Device));
    if (g_onePassColours) InstallFilter();
    if (g_indexModels) InstallModels();
    if (g_fastNames) InstallNames();
    Log("first tick");
}
void __cdecl HookedTick() {
    g_origTick();
    static bool first = true;
    if (first) { first = false; FirstTick(); }
}

// ---- start ------------------------------------------------------------------------------------------------------------
// Every address here is for gta_sa.exe 1.0 US, which has 0x94BF at 0x82457C.
uint32_t ExeSignature() {
    __try { return *reinterpret_cast<const uint32_t*>(0x82457C); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void FindOurPath() {
    std::wstring path(MAX_PATH, L'\0');
    DWORD n;
    while ((n = GetModuleFileNameW(g_self, path.data(), static_cast<DWORD>(path.size()))) >= path.size()) path.resize(path.size() * 2);
    path.resize(n);
    const size_t dot = path.find_last_of(L'.'), slash = path.find_last_of(L'\\');
    if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash)) path.resize(dot);
    g_base = path;
}
void Init() {
    FindOurPath();
    g_log = IniInt(L"Log", 1) != 0;
    if (g_log) { FILE* f = nullptr; if (_wfopen_s(&f, (g_base + L".log").c_str(), L"w") == 0 && f) fclose(f); }
    Log("%ls %s", ModName, ModVersion);
    if (const uint32_t sig = ExeSignature(); sig != 0x94BF) {
        Log("this gta_sa.exe is not version 1.0 US (0x82457C = %08X): the mod does nothing", unsigned(sig));
        // Before the game opens its window, so it cannot end up behind a fullscreen picture.
        MessageBoxW(nullptr, L"This mod needs GTA San Andreas version 1.0 US.\n\nThis gta_sa.exe is another version: the game will "
            L"start without the mod.", ModName, MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
        return;
    }
    if (!IniInt(L"Enabled", 1)) { Log("off (Enabled=0)"); return; }
    g_cullAreas = IniInt(L"SkipFarGangAreas", 1) != 0;
    g_fewerFiles = IniInt(L"FewerFileReads", 1) != 0;
    g_fastShadows = IniInt(L"FastCarShadows", 1) != 0;
    g_visibleShadows = IniInt(L"CountVisibleShadows", 1) != 0;
    g_skipShadowColors = IniInt(L"SkipShadowColors", 1) != 0;
    g_onePassColours = IniInt(L"OnePassColours", 1) != 0;
    g_skipSame = IniInt(L"SkipSameShaderValues", 1) != 0;
    g_indexModels = IniInt(L"IndexModels", 1) != 0;
    g_splitTextures = IniInt(L"SplitTextureFiles", 1) != 0;
    g_fastNames = IniInt(L"FastNameKeys", 1) != 0;
    g_modelsVerify = IniInt(L"VerifyModels", 0) != 0;
    const bool tick = HookCall(SITE_Tick, &HookedTick, g_origTick, EXPECT_Tick);
    Log("ready (tick hook %s)", tick ? "on" : "FAILED");
}
void StartOnce() {
    static bool done = false;
    if (done) return;
    done = true;
    Init();
}

// Most ASI loaders only load the file, and little is allowed inside DllMain. The game's WinMain begins with
// SystemParametersInfoA(SPI_SETFOREGROUNDLOCKTIMEOUT): the mod starts there, whatever loaded it.
using SysParamsFn = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT);
SysParamsFn g_origSysParams = nullptr;
BOOL WINAPI HookedSysParams(UINT action, UINT param, PVOID data, UINT flags) {
    if (action == SPI_SETFOREGROUNDLOCKTIMEOUT) StartOnce();
    return g_origSysParams(action, param, data, flags);
}
void HookGameStart() {
    if (uintptr_t* slot = FindImport(GetModuleHandleW(nullptr), "user32.dll", "SystemParametersInfoA")) {
        g_origSysParams = reinterpret_cast<SysParamsFn>(*slot);
        const auto hook = reinterpret_cast<uintptr_t>(&HookedSysParams);
        Write(reinterpret_cast<uintptr_t>(slot), &hook, sizeof hook);
    }
}

}  // namespace

// Called by Ultimate ASI Loader, before the game's own code.
extern "C" __declspec(dllexport) void InitializeASI() { StartOnce(); }

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_self = mod; DisableThreadLibraryCalls(mod); HookGameStart(); }
    return TRUE;
}
