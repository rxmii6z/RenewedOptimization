// ---- detailed shadows of vehicles --------------------------------------------------------------------------------------
// The outline of the shadow is a list of edges: an edge met twice is taken out. The game looks for each edge of the model by
// reading the list one edge at a time. Here 8 at a time: same list, same order.
constexpr uintptr_t ADDR_ToggleEdge = 0x70FA70;
bool g_fastShadows = true;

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
struct TriangleList { uint32_t unused[3]; int count; const float (*points)[3]; const TriangleList* next; };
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
bool __cdecl HookedTriangles(const uint32_t* rgba) {
    const uint32_t c = *rgba, colour = (c & 0xFF00FF00) | (c & 0xFF) << 16 | (c >> 16 & 0xFF);
    auto* const out = reinterpret_cast<ShadowVertex*>(0xC4D958);
    int& vertices = *reinterpret_cast<int*>(0xC4B950);
    vertices = *reinterpret_cast<int*>(0xC4B954) = 0;
    for (const TriangleList* list = *reinterpret_cast<const TriangleList**>(0xC6A16C); list; list = list->next) {
        const float (*p)[3] = list->points;
        for (int left = list->count / 3 * 3; left > 0;) {
            const int n = left >= 6 ? 6 : 3;
            if (vertices + n >= 0x800) DrawTriangles();
            ShadowVertex* v = out + vertices;
            for (int i = 0; i < n; ++i, ++v, ++p) { v->x = (*p)[0]; v->y = (*p)[1]; v->z = (*p)[2]; v->colour = colour; }
            vertices += n;
            left -= n;
        }
    }
    DrawTriangles();
    return true;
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
    if (HookCall(0x7114D8, &HookedTriangles, g_origTriangles, EXPECT_Triangles) && HookCall(0x71150E, &HookedTriangles, g_origTriangles, EXPECT_Triangles))
        Log("detailed shadows of vehicles: faster triangles");
}
