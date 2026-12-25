// ---- detailed shadows of vehicles --------------------------------------------------------------------------------------
// The outline of the shadow is a list of edges: an edge met twice is taken out. The game looks for each edge of the model by
// reading the list one edge at a time. Here 8 at a time: same list, same order.
constexpr uintptr_t ADDR_ToggleEdge = 0x70FA70;
bool g_fastShadows = true, g_skipShadowColors = true;

void __cdecl ToggleEdge(uint32_t* edges, uint16_t* count, uint32_t a, uint32_t b) {
    const uint32_t n = *count, ab = (a & 0xFFFF) | b << 16, ba = (b & 0xFFFF) | a << 16;
    const __m128i x = _mm_set1_epi32(int(ab)), y = _mm_set1_epi32(int(ba));
    const auto same = [&](uint32_t i) {
        const __m128i e = _mm_loadu_si128(reinterpret_cast<const __m128i*>(edges + i));
        return _mm_or_si128(_mm_cmpeq_epi32(e, x), _mm_cmpeq_epi32(e, y));
    };
    uint32_t i = 0;
    while (i + 8 <= n && !_mm_movemask_epi8(_mm_or_si128(same(i), same(i + 4)))) i += 8;
    while (i < n && edges[i] != ab && edges[i] != ba) ++i;
    if (i < n) { edges[i] = edges[n - 1]; *count = uint16_t(n - 1); }
    else { edges[n] = ab; *count = uint16_t(n + 1); }
}
// The game passes the list in ecx, its size in edx, one end in edi and the other on the stack, and uses ecx again afterwards.
__declspec(naked) void ToggleEdgeEntry() {
    __asm {
        mov eax, [esp + 4]
        push ecx
        push edx
        push eax
        push edi
        push edx
        push ecx
        call ToggleEdge
        add esp, 16
        pop edx
        pop ecx
        ret
    }
}
// The triangles of the shadow, copied from the game's lists to its buffer of vertices (0x710D50). Same vertices, same order.
constexpr uintptr_t EXPECT_Triangles = 0x710D50;
struct TriangleList { uintptr_t entity; int16_t meshTriangles; uint16_t type; int room, count; const float (*points)[3]; const TriangleList* next; };
static_assert(sizeof(TriangleList) == 24);
struct ShadowVertex { float x, y, z, normal[3]; uint32_t colour; float u, v; };
static_assert(sizeof(ShadowVertex) == 36);
using TrianglesFn = bool(__cdecl*)(const uint32_t*);
TrianglesFn g_origTriangles = nullptr;

void DrawTriangles() {
    int& indices = *reinterpret_cast<int*>(0xC4B954);
    int& vertices = *reinterpret_cast<int*>(0xC4B950);
    auto* const index = reinterpret_cast<uint16_t*>(0xC4B958);
    if (vertices) {
        __m128i next = _mm_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7);
        for (int i = 0; i < vertices; i += 8, next = _mm_add_epi16(next, _mm_set1_epi16(8))) _mm_storeu_si128(reinterpret_cast<__m128i*>(index + i), next);
        indices = vertices;
        // RwRenderStateSet(texture, none), then RwIm3DTransform, RwIm3DRenderIndexedPrimitive and RwIm3DEnd
        (*reinterpret_cast<int(__cdecl**)(int, void*)>(*reinterpret_cast<uintptr_t*>(0xC97B24) + 0x20))(1, nullptr);
        reinterpret_cast<void(__cdecl*)()>(0x541330)();
        if (reinterpret_cast<void*(__cdecl*)(void*, int, void*, int)>(0x7EF450)(reinterpret_cast<void*>(0xC4D958), vertices, nullptr, 0x18)) {
            reinterpret_cast<int(__cdecl*)(int, uint16_t*, int)>(0x7EF550)(3, index, indices);
            reinterpret_cast<int(__cdecl*)()>(0x7EF520)();
        }
    }
    vertices = indices = 0;
}
// What to do with each shadow of the game's list, in the same order. Beyond the end of the array: as the game does.
enum ShadowWay : uint8_t { AsTheGame, FromOutside, NotOnScreen };
ShadowWay g_shadowWay[256];
void AddTriangles(const float (*p)[3], int count, uint32_t colour) {
    auto* const out = reinterpret_cast<ShadowVertex*>(0xC4D958);
    int& vertices = *reinterpret_cast<int*>(0xC4B950);
    for (int left = count / 3 * 3; left > 0;) {
        const int n = left >= 6 ? 6 : 3;
        if (vertices + n >= 0x800) DrawTriangles();
        ShadowVertex* v = out + vertices;
        for (int i = 0; i < n; ++i, ++v, ++p) { v->x = (*p)[0]; v->y = (*p)[1]; v->z = (*p)[2]; v->colour = colour; }
        vertices += n;
        left -= n;
    }
}
uint32_t ShadowColour(uint32_t c) {
    *reinterpret_cast<int*>(0xC4B950) = *reinterpret_cast<int*>(0xC4B954) = 0;
    return (c & 0xFF00FF00) | (c & 0xFF) << 16 | (c >> 16 & 0xFF);
}
void DrawShadows(const uint32_t* rgba, int way) {   // way: only the shadows of that kind, -1 = all of them
    const uint32_t colour = ShadowColour(*rgba);
    size_t k = 0;
    for (const TriangleList* list = *reinterpret_cast<const TriangleList**>(0xC6A16C); list; list = list->next, ++k)
        if (way < 0 || (k < std::size(g_shadowWay) ? g_shadowWay[k] : AsTheGame) == way) AddTriangles(list->points, list->count, colour);
    DrawTriangles();
}
bool __cdecl HookedTriangles(const uint32_t* rgba) { DrawShadows(rgba, -1); return true; }

// ---- detailed shadows: counted where they are seen ----------------------------------------------------------------------
// The volume of a shadow goes 5 m through the ground, and the game counts its hidden part: most of its pixels. The visible part
// gives the same count if the volume is closed and the camera is outside. A volume with a small hole gets a few triangles to close
// it. If not sure, the shadow is drawn as the game does.
bool g_visibleShadows = true, g_visibleReady = false;

// Closed: each edge of the model of the shadow is met as often in one direction as in the other. Points are compared by place.
bool ClosedMesh(const TriangleList* list) {
    if (!list->entity || list->count + 6 >= list->room) return false;   // no room left: the game may have cut the volume
    const uintptr_t model = reinterpret_cast<uintptr_t(__thiscall*)(uintptr_t)>(0x535300)(list->entity);
    const uintptr_t data = model ? *reinterpret_cast<const uintptr_t*>(model + 0x2C) : 0;
    if (!data || *reinterpret_cast<const int*>(data + 0x20) != list->meshTriangles) return false;
    const auto* const points = *reinterpret_cast<const uint16_t* const*>(data + 0x28);
    const auto* t = *reinterpret_cast<const uint16_t* const*>(data + 0x2C);
    if (!points || !t) return false;
    const auto place = [&](uint16_t i) {
        const uint16_t* p = points + 3 * i;
        uint32_t h = (p[0] | uint32_t(p[1]) << 16) * 0x9E3779B1u;
        h = (h ^ h >> 15 ^ p[2]) * 0x85EBCA77u;
        return h ^ h >> 13;
    };
    const auto edge = [](uint32_t a, uint32_t b) { uint32_t h = a * 0xC2B2AE3Du + b; h = (h ^ h >> 16) * 0x27D4EB2Fu; return h ^ h >> 15; };
    uint32_t sum = 0;
    for (int i = 0; i < list->meshTriangles; ++i, t += 4) {
        const uint32_t a = place(t[0]), b = place(t[1]), c = place(t[2]);
        sum += edge(a, b) - edge(b, a) + edge(b, c) - edge(c, b) + edge(c, a) - edge(a, c);
    }
    return sum == 0;
}
// Triangles that close the volumes with a hole (the foot of the telegraph poles, for example).
std::vector<std::array<float, 3>> g_plugs;
bool AddPlug(const TriangleList* list) {
    struct Edge { uint32_t a[3], b[3]; int times; };
    static Edge edges[4096];
    static uint16_t table[8192];
    const int n = list->count / 3 * 3;
    if (n > 4000) return false;
    std::memset(table, 0xFF, sizeof table);
    const auto* const p = reinterpret_cast<const uint32_t(*)[3]>(list->points);
    int count = 0;
    for (int i = 0; i < n; ++i) {
        const uint32_t *a = p[i], *b = p[i % 3 == 2 ? i - 2 : i + 1];
        const int order = std::memcmp(a, b, 12);
        if (!order) continue;
        if (order > 0) std::swap(a, b);
        uint32_t h = (((a[0] * 31 + a[1]) * 31 + a[2]) * 31 + b[0]) * 0x9E3779B1u ^ (b[1] * 31 + b[2]) * 0x85EBCA77u;
        for (h = (h ^ h >> 15) & 8191; table[h] != 0xFFFF; h = (h + 1) & 8191)
            if (!std::memcmp(edges[table[h]].a, a, 12) && !std::memcmp(edges[table[h]].b, b, 12)) break;
        if (table[h] == 0xFFFF) { table[h] = uint16_t(count); std::memcpy(edges[count].a, a, 12); std::memcpy(edges[count].b, b, 12); edges[count++].times = 0; }
        edges[table[h]].times += order < 0 ? 1 : -1;
    }
    std::array<float, 3> centre{};
    int open = 0;
    for (int i = 0; i < count; ++i) {
        if (!edges[i].times) continue;
        if (++open > 64 || std::abs(edges[i].times) > 4) return false;
        const auto *a = reinterpret_cast<const float*>(edges[i].a), *b = reinterpret_cast<const float*>(edges[i].b);
        for (int k = 0; k < 3; ++k) centre[k] += (a[k] + b[k]) / 2;
    }
    for (float& c : centre) c /= float(std::max(open, 1));
    for (int i = 0; i < count; ++i) for (int left = edges[i].times; left; left += left > 0 ? -1 : 1) {
        std::array<float, 3> a, b;
        std::memcpy(a.data(), edges[i].a, 12); std::memcpy(b.data(), edges[i].b, 12);
        if (left < 0) std::swap(a, b);
        g_plugs.insert(g_plugs.end(), {b, a, centre});   // the other way round: the edge is then closed
    }
    return true;
}
// Is the eye outside this closed set of triangles, with none of them closer than this distance? False if not sure.
struct Crossing { int sum = 0; bool sure = true; };
void Cross(const float (*p)[3], int n, const float* eye, float around, Crossing& out) {
    for (int i = 0; i + 2 < n && out.sure; i += 3, p += 3) {
        double v[3][3];
        for (int k = 0; k < 3; ++k) for (int c = 0; c < 3; ++c) v[k][c] = double(p[k][c]) - eye[c];
        const double nx = (v[1][1] - v[0][1]) * (v[2][2] - v[0][2]) - (v[1][2] - v[0][2]) * (v[2][1] - v[0][1]);
        const double ny = (v[1][2] - v[0][2]) * (v[2][0] - v[0][0]) - (v[1][0] - v[0][0]) * (v[2][2] - v[0][2]);
        const double nz = (v[1][0] - v[0][0]) * (v[2][1] - v[0][1]) - (v[1][1] - v[0][1]) * (v[2][0] - v[0][0]);
        const double plane = nx * v[0][0] + ny * v[0][1] + nz * v[0][2];
        if (plane * plane <= around * around * (nx * nx + ny * ny + nz * nz)) {   // close to its plane: is it close to its box too?
            bool away = false;
            for (int c = 0; c < 3; ++c) away |= std::min({v[0][c], v[1][c], v[2][c]}) > around || std::max({v[0][c], v[1][c], v[2][c]}) < -around;
            if (!away) { out.sure = false; return; }
        }
        // Does the vertical line above the eye go through it? Two triangles give opposite signs for their common edge.
        const double s0 = v[0][0] * v[1][1] - v[1][0] * v[0][1], s1 = v[1][0] * v[2][1] - v[2][0] * v[1][1], s2 = v[2][0] * v[0][1] - v[0][0] * v[2][1];
        if ((s0 > 0 || s1 > 0 || s2 > 0) && (s0 < 0 || s1 < 0 || s2 < 0)) continue;
        if (s0 == 0 || s1 == 0 || s2 == 0) { if (nz != 0 || (s0 == 0 && s1 == 0 && s2 == 0)) out.sure = false; continue; }
        if (plane / nz > 0) out.sum += nz > 0 ? 1 : -1;
    }
}
void ChooseWays() {
    const uintptr_t camera = *reinterpret_cast<const uintptr_t*>(0xC1703C), frame = camera ? *reinterpret_cast<const uintptr_t*>(camera + 4) : 0;
    std::memset(g_shadowWay, AsTheGame, sizeof g_shadowWay);
    g_plugs.clear();
    if (!frame) return;
    const float* const m = reinterpret_cast<const float*>(frame + 0x50);   // right, up, forward, place: 4 floats each
    const float* const view = reinterpret_cast<const float*>(camera + 0x68);   // half sizes at 1 m; +4,5: offset; +6: near plane
    const float* const eye = m + 12;
    const float nearest = view[6], around = nearest * (1 + view[0] + view[1]) + 0.1f;   // the near plane is inside this distance
    size_t k = 0;
    for (const TriangleList* list = *reinterpret_cast<const TriangleList**>(0xC6A16C); list && k < std::size(g_shadowWay); list = list->next, ++k) {
        const int n = list->count / 3 * 3;
        if (n <= 0) continue;
        const auto point = [&](int i) { const float* p = list->points[i]; return _mm_movelh_ps(_mm_loadl_pi(_mm_setzero_ps(), reinterpret_cast<const __m64*>(p)), _mm_load_ss(p + 2)); };
        __m128 lo = point(0), hi = lo;
        for (int i = 1; i < n; ++i) { const __m128 p = point(i); lo = _mm_min_ps(lo, p); hi = _mm_max_ps(hi, p); }
        float a[4], b[4], mid[3], half[3];
        _mm_storeu_ps(a, lo); _mm_storeu_ps(b, hi);
        for (int i = 0; i < 3; ++i) { mid[i] = (a[i] + b[i]) / 2 - eye[i]; half[i] = (b[i] - a[i]) / 2; }
        // Off the screen: the box is outside one of the sides of the view, or behind the near plane.
        const auto outside = [&](const float* side, float width) {
            for (const float sign : {-1.0f, 1.0f}) {
                float d = 0, r = 0;
                for (int i = 0; i < 3; ++i) { const float axis = m[8 + i] * width + (side ? sign * side[i] : 0); d += axis * mid[i]; r += std::fabs(axis) * half[i]; }
                if (d + r < (side ? -0.05f : nearest - 0.05f)) return true;
            }
            return false;
        };
        if (view[4] == 0 && view[5] == 0 && (outside(m, view[0]) || outside(m + 4, view[1]) || outside(nullptr, 1))) { g_shadowWay[k] = NotOnScreen; continue; }
        bool away = false;
        for (int i = 0; i < 3; ++i) away |= std::fabs(mid[i]) > half[i] + around;
        if (!away) {   // a second box, turned with the sun: much tighter in the evening
            const float* const sun = reinterpret_cast<const float*>(0x8D5244);
            const float flat = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1]);
            if (flat > 0.01f) {
                const float sx = sun[0] / flat, sy = sun[1] / flat;
                const float axes[2][3] = {{-sy, sx, 0}, {-sun[2] * sx, -sun[2] * sy, flat}};
                for (const auto& axis : axes) {
                    float least = 1e9f, most = -1e9f;
                    for (int i = 0; i < n; ++i) { const float* p = list->points[i]; const float d = p[0] * axis[0] + p[1] * axis[1] + p[2] * axis[2]; least = std::min(least, d); most = std::max(most, d); }
                    const float at = eye[0] * axis[0] + eye[1] * axis[1] + eye[2] * axis[2];
                    away |= at < least - around || at > most + around;
                }
            }
        }
        const size_t plugs = g_plugs.size();
        if (!ClosedMesh(list) && !AddPlug(list)) continue;
        if (!away) {   // the boxes are not enough: look at each triangle
            Crossing c;
            Cross(list->points, n, eye, around, c);
            Cross(reinterpret_cast<const float(*)[3]>(g_plugs.data() + plugs), int(g_plugs.size() - plugs), eye, around, c);
            away = c.sure && c.sum == 0;
        }
        if (away) g_shadowWay[k] = FromOutside;
        else g_plugs.resize(plugs);
    }
}
// Pass 0 draws the faces turned away from the camera, pass 1 the others.
void DrawVisible(const uint32_t* rgba, int pass) {
    const auto set = *reinterpret_cast<int(__cdecl**)(int, int)>(*reinterpret_cast<uintptr_t*>(0xC97B24) + 0x20);   // RwRenderStateSet
    enum { StencilZFail = 0x17, StencilPass = 0x18, Keep = 1, Up = 7, Down = 8 };
    if (pass == 0) ChooseWays();
    DrawShadows(rgba, AsTheGame);
    set(StencilZFail, Keep); set(StencilPass, pass == 0 ? Down : Up);
    DrawShadows(rgba, FromOutside);
    if (!g_plugs.empty()) {   // these count wherever they are, seen or hidden
        set(StencilZFail, pass == 0 ? Down : Up);
        const uint32_t colour = ShadowColour(*rgba);
        AddTriangles(reinterpret_cast<const float(*)[3]>(g_plugs.data()), int(g_plugs.size()), colour);
        DrawTriangles();
    }
    set(StencilPass, Keep); set(StencilZFail, pass == 0 ? Up : Down);
}
void InstallShadows() {
    static const uint8_t expect[5] = {0x53, 0x0F, 0xB7, 0x1A, 0x55};
    uint8_t jump[5] = {0xE9};
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&ToggleEdgeEntry) - (ADDR_ToggleEdge + 5));
    std::memcpy(jump + 1, &rel, 4);
    if (Patch(ADDR_ToggleEdge, expect, jump)) Log("detailed shadows of vehicles: faster outline");
    // A limit adjuster can move these lists: the game must still use the usual ones.
    if (*reinterpret_cast<const uint32_t*>(0x710D64) != 0xC6A16C || *reinterpret_cast<const uint32_t*>(0x711117) != 0xC4D958 ||
        *reinterpret_cast<const uint32_t*>(0x71112F) != 0xC4B958) { Log("triangles of shadows: changed by another mod, skipped"); return; }
    if (HookCall(0x7114D8, &HookedTriangles, g_origTriangles, EXPECT_Triangles) && HookCall(0x71150E, &HookedTriangles, g_origTriangles, EXPECT_Triangles)) {
        Log("detailed shadows of vehicles: faster triangles");
        // The game must still count as it did: faces turned away +1 where hidden, then the others -1.
        const auto* const a = reinterpret_cast<const uint8_t*>(0x7114AC);
        const auto* const b = reinterpret_cast<const uint8_t*>(0x7114E3);
        const uint8_t first[4] = {0x6A, 7, 0x6A, 0x17}, firstSide[4] = {0x6A, 3, 0x6A, 0x14}, second[4] = {0x6A, 8, 0x6A, 0x17}, secondSide[4] = {0x6A, 2, 0x6A, 0x14};
        g_visibleReady = g_visibleShadows && !std::memcmp(a, first, 4) && !std::memcmp(a + 13, firstSide, 4) && !std::memcmp(b, second, 4) && !std::memcmp(b + 12, secondSide, 4);
        if (g_visibleReady) Log("detailed shadows of vehicles: counted where they are seen, and not drawn off the screen");
    }
}

// ---- detailed shadows of vehicles: no colour while they are only marked ------------------------------------------------
// Two passes mark the shadow in the stencil. The game blends them as 0 x new + 1 x old: the graphics card reads and writes the
// colour of every pixel to change nothing. Colour writes are off during these passes: same picture, less work.
TrianglesFn g_origMark[2];

template <int Pass>
bool __cdecl HookedMark(const uint32_t* rgba) {
    IDirect3DDevice9* const dev = *reinterpret_cast<IDirect3DDevice9**>(0xC97C28);
    DWORD old = 0;
    const bool off = g_skipShadowColors && dev && SUCCEEDED(dev->GetRenderState(D3DRS_COLORWRITEENABLE, &old)) && SUCCEEDED(dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0));
    bool drawn = true;
    if (g_visibleReady && g_origMark[Pass] == &HookedTriangles) DrawVisible(rgba, Pass);
    else drawn = g_origMark[Pass](rgba);
    if (off) dev->SetRenderState(D3DRS_COLORWRITEENABLE, old);
    return drawn;
}
void InstallShadowColors() {
    // The blend must still be the one that changes nothing: blending on, source x 0, destination x 1.
    struct { uintptr_t at; uint8_t code[4]; } const expect[] = {{0x71141B, {0x6A, 1, 0x6A, 12}}, {0x711428, {0x6A, 1, 0x6A, 10}}, {0x711434, {0x6A, 2, 0x6A, 11}}};
    for (const auto& e : expect)
        if (std::memcmp(reinterpret_cast<const void*>(e.at), e.code, 4) != 0) { Log("colours of the shadow passes: changed by another mod, skipped"); g_skipShadowColors = false; break; }
    // FastCarShadows may already be there: its function is then the one that draws.
    const uintptr_t draws = g_origTriangles ? reinterpret_cast<uintptr_t>(&HookedTriangles) : EXPECT_Triangles;
    const bool first = HookCall(0x7114D8, &HookedMark<0>, g_origMark[0], draws), second = HookCall(0x71150E, &HookedMark<1>, g_origMark[1], draws);
    if (first && second && g_skipShadowColors) Log("detailed shadows of vehicles: no colour written while they are marked");
}
