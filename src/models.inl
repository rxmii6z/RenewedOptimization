// ---- models looked up by name ------------------------------------------------------------------------------------------
// When the collisions of an area are loaded, the game finds the model of each one by reading the whole list of models. Large
// maps have so many that the picture stops for 10 ms or more. A sorted list of the names gives the same answer at once.
constexpr uintptr_t SITE_FindModel = 0x53855F, EXPECT_FindModel = 0x4C5A20, ADDR_NameKey = 0x53CF30, SITE_ModelList = 0x4C5A40;
struct ModelInfo { void* vtable; uint32_t key; };
using FindModelFn = ModelInfo*(__cdecl*)(const char*, int, int);
FindModelFn g_origFindModel = nullptr;
ModelInfo** g_models = nullptr;
std::vector<std::pair<uint32_t, int>> g_modelIndex;   // key of the name, id
int g_indexed = 0;                                    // ids below this one are in the index

bool g_indexModels = true, g_modelsVerify = false;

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
void InstallModels() {
    // A limit adjuster moves the list: its address is read in the game's own search.
    const auto* p = reinterpret_cast<const uint8_t*>(SITE_ModelList);
    if (p[0] != 0x8B || p[1] != 0x04 || p[2] != 0x8D) { Log("models by name: the search was changed by another mod, skipped"); return; }
    std::memcpy(&g_models, p + 3, 4);
    if (HookCall(SITE_FindModel, &HookedFindModel, g_origFindModel, EXPECT_FindModel)) Log("models of collision files found with an index");
}
