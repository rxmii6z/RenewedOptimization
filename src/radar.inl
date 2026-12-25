// ---- gang areas on the radar -------------------------------------------------------------------------------------------
// CRadar::DrawAreaOnRadar is called for every gang area of the map. On a large map with a HUD mod (Project Eagle: 280
// areas, a Lua call for each corner) most of the HUD's time goes to areas far outside the radar: these are skipped.
constexpr uintptr_t SITE_Area = 0x58685B, EXPECT_Area = 0x5853D0, SITE_Hud = 0x53E4FF, EXPECT_Hud = 0x58FAE0;
struct Vec2 { float x, y; };
struct Rect { float x0, y0, x1, y1; };
using AreaFn = void(__cdecl*)(const Rect*, const void*, bool);
using HudFn = void(__cdecl*)();
AreaFn g_origArea = nullptr;
HudFn g_origHud = nullptr;
bool g_cullAreas = true, g_inHud = false;   // the map of the pause menu is drawn outside the HUD, and left alone
unsigned g_hudFrames = 0, g_areas = 0, g_skipped = 0;

// Further than 3 times the range of the radar: out of sight even when a HUD mod tilts the map.
bool FarFromRadar(const Rect& r) {
    const auto& centre = *reinterpret_cast<const Vec2*>(0xBAA248);
    const float range = *reinterpret_cast<const float*>(0xBA8314);
    const float dx = std::max({std::min(r.x0, r.x1) - centre.x, centre.x - std::max(r.x0, r.x1), 0.0f});
    const float dy = std::max({std::min(r.y0, r.y1) - centre.y, centre.y - std::max(r.y0, r.y1), 0.0f});
    return range > 1.0f && dx * dx + dy * dy > 9.0f * range * range;
}
void __cdecl HookedArea(const Rect* rect, const void* colour, bool inMenu) {
    ++g_areas;
    if (g_inHud && FarFromRadar(*rect)) { ++g_skipped; return; }
    g_origArea(rect, colour, inMenu);
}
void ContinueTextures();
void __cdecl HookedHud() {
    ContinueTextures();
    g_areas = g_skipped = 0;
    g_inHud = true;
    g_origHud();
    g_inHud = false;
    if (++g_hudFrames == 600 && g_cullAreas) Log("gang areas: %u of %u skipped in this frame", g_skipped, g_areas);
}
void InstallRadar() {
    if (HookCall(SITE_Hud, &HookedHud, g_origHud, EXPECT_Hud) && g_cullAreas && HookCall(SITE_Area, &HookedArea, g_origArea, EXPECT_Area))
        Log("gang areas far from the radar are skipped");
}
