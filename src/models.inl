// ---- models looked up by name ------------------------------------------------------------------------------------------
// When the collisions of an area are loaded, the game finds the model of each one by reading the whole list of models. Large
// maps have so many that the picture stops for 10 ms or more. A sorted list of the names gives the same answer at once.
constexpr uintptr_t SITE_FindModel = 0x53855F, EXPECT_FindModel = 0x4C5A20, ADDR_NameKey = 0x53CF30, SITE_ModelList = 0x4C5A40;
struct ModelInfo { void** vtable; uint32_t key; uint16_t uses; uint16_t textures; };   // textures: number of its texture file
using FindModelFn = ModelInfo*(__cdecl*)(const char*, int, int);
FindModelFn g_origFindModel = nullptr;
ModelInfo** g_models = nullptr;
std::vector<std::pair<uint32_t, int>> g_modelIndex;   // key of the name, id
int g_indexed = 0;                                    // ids below this one are in the index

bool g_indexModels = true, g_modelsVerify = false;
unsigned g_modelsChecked = 0;

void IndexModels(int count) {
    g_modelIndex.clear();
    for (int id = 0; id < count; ++id) if (const ModelInfo* m = g_models[id]) g_modelIndex.emplace_back(m->key, id);
    std::sort(g_modelIndex.begin(), g_modelIndex.end());
    g_indexed = count;
}
ModelInfo* __cdecl HookedFindModel(const char* name, int first, int last) {
    if (first < 0 || last < first) return g_origFindModel(name, first, last);
    if (last >= g_indexed) IndexModels(last + 1);
    const uint32_t key = reinterpret_cast<uint32_t(__cdecl*)(const char*)>(ADDR_NameKey)(name);
    for (auto it = std::lower_bound(g_modelIndex.begin(), g_modelIndex.end(), std::pair(key, first)); it != g_modelIndex.end() && it->first == key && it->second <= last; ++it)
        if (ModelInfo* const m = g_models[it->second]; m && m->key == key) {
            if (g_modelsVerify && g_origFindModel(name, first, last) != m) Log("model %s: wrong answer", name);
            return m;
        }
    // Not in the index: the game looks for itself. If it finds one, the list has changed since.
    ModelInfo* const m = g_origFindModel(name, first, last);
    if (m) g_indexed = 0;
    return m;
}

// The same search for any name (0x4C5940): upwards from the last model found, then downwards. Project Eagle reads the names of
// its groups of peds again in each region, a freeze of 20 ms.
constexpr uintptr_t ADDR_AnyModel = 0x4C5940;
using AnyModelFn = ModelInfo*(__cdecl*)(const char*, int*);
AnyModelFn g_origAnyModel = nullptr;
int* g_lastFound = nullptr;
int g_modelCount = 0;

ModelInfo* __cdecl HookedAnyModel(const char* name, int* id) {
    if (g_indexed < g_modelCount) IndexModels(g_modelCount);
    const uint32_t key = reinterpret_cast<uint32_t(__cdecl*)(const char*)>(ADDR_NameKey)(name);
    const int from = *g_lastFound;
    int found = -1;
    for (auto it = std::lower_bound(g_modelIndex.begin(), g_modelIndex.end(), std::pair(key, 0)); it != g_modelIndex.end() && it->first == key; ++it) {
        const ModelInfo* const m = g_models[it->second];
        if (!m || m->key != key) { found = -1; break; }   // the list has changed: the game looks for itself
        found = it->second;
        if (found >= from) break;
    }
    if (found < 0) {
        ModelInfo* const m = g_origAnyModel(name, id);
        if (m) g_indexed = 0;
        return m;
    }
    if (g_modelsVerify) {
        int same = -1;
        g_origAnyModel(name, &same);
        if (same != found) Log("model %s: wrong answer (%d, not %d)", name, found, same);
        if (++g_modelsChecked % 50 == 0) Log("%u names checked", g_modelsChecked);
    }
    if (id) *id = found;
    *g_lastFound = found;
    return g_models[found];
}
// Where the list of models is, and its size: read in the game's own searches, a limit adjuster changes them.
bool FindModelList() {
    if (g_models) return true;
    const auto* p = reinterpret_cast<const uint8_t*>(SITE_ModelList);
    const auto* count = reinterpret_cast<const uint8_t*>(0x4C5956);   // cmp ecx, count
    if (p[0] != 0x8B || p[1] != 0x04 || p[2] != 0x8D || count[0] != 0x81 || count[1] != 0xF9) return false;
    std::memcpy(&g_modelCount, count + 2, 4);
    std::memcpy(&g_models, p + 3, 4);
    return true;
}
void InstallModels() {
    if (!FindModelList()) { Log("models by name: the search was changed by another mod, skipped"); return; }
    if (HookCall(SITE_FindModel, &HookedFindModel, g_origFindModel, EXPECT_FindModel)) Log("models of collision files found with an index");
    static const uint8_t expect[6] = {0x8B, 0x44, 0x24, 0x04, 0x56, 0x50};
    static const uint8_t keep[2] = {0x89, 0x0D};                       // mov [last found], ecx
    if (std::memcmp(reinterpret_cast<const void*>(0x4C59A1), keep, 2) != 0) { Log("models by name: changed by another mod, skipped"); return; }
    std::memcpy(&g_lastFound, reinterpret_cast<const void*>(0x4C59A3), 4);
    // The first instructions of the game's search, then a jump to the rest of it.
    auto* const start = static_cast<uint8_t*>(VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!start) return;
    std::memcpy(start, expect, 6);
    start[6] = 0xE9;
    int32_t rel = static_cast<int32_t>(ADDR_AnyModel + 6 - (reinterpret_cast<uintptr_t>(start) + 11));
    std::memcpy(start + 7, &rel, 4);
    g_origAnyModel = reinterpret_cast<AnyModelFn>(start);
    uint8_t jump[6] = {0xE9, 0, 0, 0, 0, 0x90};
    rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HookedAnyModel) - (ADDR_AnyModel + 5));
    std::memcpy(jump + 1, &rel, 4);
    if (Patch(ADDR_AnyModel, expect, jump)) Log("models found by name with an index");
}
