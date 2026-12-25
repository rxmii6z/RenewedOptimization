// ---- files read again and again on the main thread ---------------------------------------------------------------------
// Without the frame limiter, every turn of the main loop asks if the music has beats (dance contests), and the game opens
// and reads the file of the track each time. The answer is kept for a quarter of a second.
constexpr uintptr_t SITE_Beats = 0x748D78, EXPECT_Beats = 0x5071D0;
using BeatsFn = int(__fastcall*)(void*, void*);   // a method: "this" in ecx, nothing on the stack
BeatsFn g_origBeats = nullptr;
bool g_fewerFiles = true;
bool g_beatsKnown = false;

int __fastcall HookedBeats(void* audio, void*) {
    static DWORD at = 0;
    static int answer = 0;
    if (const DWORD now = GetTickCount(); !g_beatsKnown || now - at >= 250) { at = now; g_beatsKnown = true; answer = g_origBeats(audio, nullptr); }
    return answer;
}

// SanViveLuaHud looks at the date of hud.lua on every frame, to load it again when it is edited: twice a second is enough.
using AttributesFn = BOOL(WINAPI*)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
AttributesFn g_origAttributes = nullptr;
DWORD g_mainThread = 0;

BOOL WINAPI HookedAttributes(LPCWSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID out) {
    struct Known { std::wstring path; DWORD at, error; BOOL ok; WIN32_FILE_ATTRIBUTE_DATA data; };
    static Known known[4];
    static unsigned next = 0;
    if (!path || !out || level != GetFileExInfoStandard || GetCurrentThreadId() != g_mainThread) return g_origAttributes(path, level, out);
    const DWORD now = GetTickCount();
    Known* k = nullptr;
    for (Known& e : known) if (e.path == path) k = &e;
    if (!k || now - k->at >= 500) {
        if (!k) { k = &known[next++ % 4]; k->path = path; }
        k->at = now;
        k->data = {};
        k->ok = g_origAttributes(path, level, &k->data);
        k->error = k->ok ? 0 : GetLastError();
    }
    if (k->ok) *static_cast<WIN32_FILE_ATTRIBUTE_DATA*>(out) = k->data; else SetLastError(k->error);
    return k->ok;
}
void InstallFiles() {
    g_mainThread = GetCurrentThreadId();
    if (HookCall(SITE_Beats, &HookedBeats, g_origBeats, EXPECT_Beats)) Log("music beats asked 4 times a second instead of every frame");
    if (HMODULE hud = GetModuleHandleW(L"SanViveLuaHudSA.asi"))
        if (uintptr_t* slot = FindImport(hud, "kernel32.dll", "GetFileAttributesExW")) {
            g_origAttributes = reinterpret_cast<AttributesFn>(*slot);
            const auto hook = reinterpret_cast<uintptr_t>(&HookedAttributes);
            if (Write(reinterpret_cast<uintptr_t>(slot), &hook, sizeof hook)) Log("SanViveLuaHud: date of hud.lua read twice a second");
        }
}
