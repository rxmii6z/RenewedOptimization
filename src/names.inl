// ---- keys of names -----------------------------------------------------------------------------------------------------
// The game compares names (animations, models...) by a key. To make it, each letter goes through a slow function of the C
// library, and some scripts ask for thousands of keys in one frame. Same key here, without that function.
constexpr uintptr_t ADDR_UppercaseKey = 0x53CF30;
bool g_fastNames = true;
const uint32_t* g_keyTable = nullptr;

uint32_t __cdecl UppercaseKey(const char* name) {
    uint32_t key = 0xFFFFFFFF;
    for (auto* p = reinterpret_cast<const uint8_t*>(name); *p; ++p) {
        const uint8_t c = *p >= 'a' && *p <= 'z' ? uint8_t(*p - 32) : *p;
        key = g_keyTable[(c ^ key) & 0xFF] ^ (key >> 8);
    }
    return key;
}
void InstallNames() {
    const auto* table = reinterpret_cast<const uint8_t*>(0x53CF50);   // mov ecx, [eax*4 + table]
    if (table[0] != 0x8B || table[1] != 0x0C || table[2] != 0x85) { Log("keys of names: changed by another mod, skipped"); return; }
    std::memcpy(&g_keyTable, table + 3, 4);
    static const uint8_t expect[6] = {0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C};
    uint8_t jump[6] = {0xE9, 0, 0, 0, 0, 0x90};
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&UppercaseKey) - (ADDR_UppercaseKey + 5));
    std::memcpy(jump + 1, &rel, 4);
    if (Patch(ADDR_UppercaseKey, expect, jump)) Log("keys of names: faster");
}
