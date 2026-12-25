// ---- the colour filter of the time of day, in one pass ----------------------------------------------------------------
// The game copies the screen, then adds the copy to it twice, each time with another colour. One pass can add the same total,
// if its shader rounds like the blending of the graphics card, and cards do not all round the same way. So a test card is drawn
// once at the start, as the game does and with each shader: the shader that gives the same pixels is used, or none.
constexpr uintptr_t SITE_ColourFilter = 0x704D1E, FN_ColourFilter = 0x703650, END_ColourFilter = 0x7037BF;
using FilterFn = void(__cdecl*)(uint32_t, uint32_t);   // two colours: red, green, blue, strength
FilterFn g_origFilter = nullptr;
bool g_onePassColours = true;
IDirect3DPixelShader9* g_filterShader = nullptr;       // null: as the game does
// t = tex2D(screen, uv); a = t * colour0; b = t * colour1; return (floor(a * a.a * 255 + 0.5) + floor(b * b.a * 255 + 0.5)) / 255;
constexpr DWORD ROUND_ONCE[] = {
    0xFFFF0200, 0x05000051, 0xA00F0000, 0x437F0000, 0x3F000000, 0x3B808081, 0x00000000, 0x0200001F,
    0x80000000, 0xB0030000, 0x0200001F, 0x80000000, 0x900F0000, 0x0200001F, 0x80000000, 0x900F0001,
    0x0200001F, 0x90000000, 0xA00F0800, 0x03000042, 0x800F0000, 0xB0E40000, 0xA0E40800, 0x03000005,
    0x800F0001, 0x80E40000, 0x90E40000, 0x03000005, 0x800F0000, 0x80E40000, 0x90E40001, 0x03000005,
    0x800F0000, 0x80FF0000, 0x80E40000, 0x04000004, 0x800F0000, 0x80E40000, 0xA0000000, 0xA0550000,
    0x03000005, 0x800F0001, 0x80FF0001, 0x80E40001, 0x04000004, 0x800F0001, 0x80E40001, 0xA0000000,
    0xA0550000, 0x02000013, 0x800F0002, 0x80E40001, 0x03000002, 0x800F0001, 0x80E40001, 0x81E40002,
    0x02000013, 0x800F0002, 0x80E40000, 0x03000002, 0x800F0000, 0x80E40000, 0x81E40002, 0x03000002,
    0x800F0000, 0x80E40000, 0x80E40001, 0x03000005, 0x800F0000, 0x80E40000, 0xA0AA0000, 0x02000001,
    0x800F0800, 0x80E40000, 0x0000FFFF};
// t = tex2D(screen, uv) * 255; a = floor(t * colour0 + 0.5); b = floor(t * colour1 + 0.5);
// return (floor(a * a.a / 255 + 0.5) + floor(b * b.a / 255 + 0.5)) / 255;
constexpr DWORD ROUND_TWICE[] = {
    0xFFFF0200, 0x05000051, 0xA00F0000, 0x437F0000, 0x3F000000, 0x3B808081, 0x00000000, 0x0200001F,
    0x80000000, 0xB0030000, 0x0200001F, 0x80000000, 0x900F0000, 0x0200001F, 0x80000000, 0x900F0001,
    0x0200001F, 0x90000000, 0xA00F0800, 0x03000042, 0x800F0000, 0xB0E40000, 0xA0E40800, 0x03000005,
    0x800F0000, 0x80E40000, 0xA0000000, 0x04000004, 0x800F0001, 0x80E40000, 0x90E40000, 0xA0550000,
    0x04000004, 0x800F0000, 0x80E40000, 0x90E40001, 0xA0550000, 0x02000013, 0x800F0002, 0x80E40001,
    0x03000002, 0x800F0001, 0x80E40001, 0x81E40002, 0x03000005, 0x80010002, 0x80FF0001, 0xA0AA0000,
    0x04000004, 0x800F0001, 0x80E40001, 0x80000002, 0xA0550000, 0x02000013, 0x800F0002, 0x80E40001,
    0x03000002, 0x800F0001, 0x80E40001, 0x81E40002, 0x02000013, 0x800F0002, 0x80E40000, 0x03000002,
    0x800F0000, 0x80E40000, 0x81E40002, 0x03000005, 0x80010002, 0x80FF0000, 0xA0AA0000, 0x04000004,
    0x800F0000, 0x80E40000, 0x80000002, 0xA0550000, 0x02000013, 0x800F0002, 0x80E40000, 0x03000002,
    0x800F0000, 0x80E40000, 0x81E40002, 0x03000002, 0x800F0000, 0x80E40000, 0x80E40001, 0x03000005,
    0x800F0000, 0x80E40000, 0xA0AA0000, 0x02000001, 0x800F0800, 0x80E40000, 0x0000FFFF};

// The same, but what is above a half is first cut to 1/32768. Found on an Intel UHD, where it gives every pixel of the game.
constexpr DWORD ROUND_CUT[] = {
    0xFFFF0200, 0x05000051, 0xA00F0000, 0xBF000000, 0x47000000, 0x38000000, 0x80000000, 0x05000051,
    0xA00F0001, 0x437F0000, 0x3F000000, 0x3B808081, 0x00000000, 0x0200001F, 0x80000000, 0xB0030000,
    0x0200001F, 0x80000000, 0x900F0000, 0x0200001F, 0x80000000, 0x900F0001, 0x0200001F, 0x90000000,
    0xA00F0800, 0x03000042, 0x800F0000, 0xB0E40000, 0xA0E40800, 0x03000005, 0x800F0001, 0x80E40000,
    0x90E40000, 0x03000005, 0x800F0001, 0x80E40001, 0xA0550000, 0x02000013, 0x800F0001, 0x80E40001,
    0x03000005, 0x800F0001, 0x80E40001, 0xA0AA0000, 0x04000004, 0x800F0002, 0x80E40000, 0x90E40000,
    0xA0000000, 0x04000058, 0x800F0001, 0x80E40002, 0x81E40001, 0xA0FF0000, 0x04000004, 0x800F0001,
    0x80E40000, 0x90E40000, 0x80E40001, 0x04000004, 0x800F0001, 0x80E40001, 0xA0000001, 0xA0550001,
    0x02000013, 0x800F0002, 0x80E40001, 0x03000002, 0x800F0001, 0x80E40001, 0x81E40002, 0x03000005,
    0x80010002, 0x80FF0001, 0xA0AA0001, 0x04000004, 0x800F0001, 0x80E40001, 0x80000002, 0xA1000000,
    0x02000013, 0x800F0002, 0x80E40001, 0x03000002, 0x800F0001, 0x80E40001, 0x81E40002, 0x03000005,
    0x800F0002, 0x80E40000, 0x90E40001, 0x03000005, 0x800F0002, 0x80E40002, 0xA0550000, 0x02000013,
    0x800F0002, 0x80E40002, 0x03000005, 0x800F0002, 0x80E40002, 0xA0AA0000, 0x04000004, 0x800F0003,
    0x80E40000, 0x90E40001, 0xA0000000, 0x04000058, 0x800F0002, 0x80E40003, 0x81E40002, 0xA0FF0000,
    0x04000004, 0x800F0000, 0x80E40000, 0x90E40001, 0x80E40002, 0x04000004, 0x800F0000, 0x80E40000,
    0xA0000001, 0xA0550001, 0x02000013, 0x800F0002, 0x80E40000, 0x03000002, 0x800F0000, 0x80E40000,
    0x81E40002, 0x03000005, 0x80010002, 0x80FF0000, 0xA0AA0001, 0x04000004, 0x800F0000, 0x80E40000,
    0x80000002, 0xA1000000, 0x02000013, 0x800F0002, 0x80E40000, 0x03000002, 0x800F0000, 0x80E40000,
    0x81E40002, 0x03000002, 0x800F0000, 0x80E40000, 0x80E40001, 0x03000005, 0x800F0000, 0x80E40000,
    0xA0AA0001, 0x02000001, 0x800F0800, 0x80E40000, 0x0000FFFF};

D3DCOLOR ToD3D(uint32_t c) { return (c & 0xFF00FF00) | (c & 0xFF) << 16 | (c >> 16 & 0xFF); }

// The colours go through the corners, like in the game: the card then blends them over the picture with the same tiny errors.
struct FilterPoint { float x, y, z, w; D3DCOLOR first, second; float u, v; };
constexpr DWORD FILTER_POINT = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1;
// One triangle twice as large as the screen, over the same pixels as the two triangles of the game. With two, an Intel UHD
// loses the picture under some pixels along their common edge.
void DrawFilter(IDirect3DDevice9* dev, float left, float top, float right, float bottom, float u, float v, float u2, float v2, uint32_t first, uint32_t second) {
    const D3DCOLOR a = ToD3D(first), b = ToD3D(second);
    const FilterPoint p[] = {{left, top, 0, 1, a, b, u, v}, {left, 2 * bottom - top, 0, 1, a, b, u, 2 * v2 - v}, {2 * right - left, top, 0, 1, a, b, 2 * u2 - u, v}};
    dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, p, sizeof(FilterPoint));
}

// ---- the test card
constexpr int CARD = 256, CARD_WAYS = 4;               // the game's way, then the three shaders
constexpr uint32_t CARD_COLOURS[][2] = {{0xFE777946, 0xFE14579F}, {0x80FFFFFF, 0x7F406080}, {0xFFC8A05A, 0x3C96C8FF}, {0x5B1F8DE3, 0xB7E9732B}, {0xFEA7E57D, 0xFF3B6D91}, {0xC5FDF1D3, 0x9D53C10B}};
constexpr int CARD_PAIRS = static_cast<int>(std::size(CARD_COLOURS));
struct CardTest {
    IDirect3DPixelShader9* shader[CARD_WAYS];
    IDirect3DSurface9* result[CARD_WAYS][CARD_PAIRS];
    bool drawn;
} g_card;

void ReleaseCard() {
    for (auto& way : g_card.result) for (auto& r : way) if (r) r->Release();
    for (auto* s : g_card.shader) if (s && s != g_filterShader) s->Release();
    g_card = {};
}
constexpr float CARD_FROM = -0.5f, CARD_TO = CARD - 0.5f;   // half a pixel back: every sample of the first row is covered too
void DrawCard(IDirect3DDevice9* dev, uint32_t colour) {     // two triangles, like the game
    const D3DCOLOR c = ToD3D(colour);
    constexpr float o = CARD_FROM, n = CARD_TO;
    constexpr uint16_t order[] = {0, 1, 2, 0, 2, 3};
    const FilterPoint p[] = {{o, o, 0, 1, c, 0, 0, 0}, {o, n, 0, 1, c, 0, 0, 1}, {n, n, 0, 1, c, 0, 1, 1}, {n, o, 0, 1, c, 0, 1, 0}};
    dev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 4, 2, order, D3DFMT_INDEX16, p, sizeof(FilterPoint));
}
// Every level of red with many of green, blue and alpha. On a picture of the same kind as the screen.
bool DrawCards(IDirect3DDevice9* dev, const D3DSURFACE_DESC& screen) {
    IDirect3DTexture9 *made = nullptr, *card = nullptr;
    IDirect3DSurface9 *target = nullptr, *flat = nullptr;
    D3DLOCKED_RECT l{};
    bool ok = SUCCEEDED(dev->CreateTexture(CARD, CARD, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &made, nullptr)) &&
              SUCCEEDED(dev->CreateTexture(CARD, CARD, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &card, nullptr)) &&
              SUCCEEDED(dev->CreateRenderTarget(CARD, CARD, screen.Format, screen.MultiSampleType, screen.MultiSampleQuality, FALSE, &target, nullptr)) &&
              SUCCEEDED(dev->CreateRenderTarget(CARD, CARD, screen.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &flat, nullptr)) &&
              SUCCEEDED(made->LockRect(0, &l, nullptr, 0));
    if (ok) {
        for (uint32_t y = 0; y < CARD; ++y) for (uint32_t x = 0; x < CARD; ++x)
            reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(l.pBits) + y * l.Pitch)[x] = (y < 128 ? 255 : y) << 24 | x << 16 | (x * 7 + y & 255) << 8 | (x ^ y);
        made->UnlockRect(0);
        ok = SUCCEEDED(dev->UpdateTexture(made, card)) && SUCCEEDED(dev->SetDepthStencilSurface(nullptr)) && SUCCEEDED(dev->SetRenderTarget(0, target));
    }
    if (ok) {
        const D3DVIEWPORT9 view = {0, 0, CARD, CARD, 0, 1};
        dev->SetViewport(&view);
        dev->SetVertexShader(nullptr);
        dev->SetFVF(FILTER_POINT);
        dev->SetTexture(0, card);
        for (const auto& [state, value] : {std::pair{D3DRS_ZENABLE, 0ul}, {D3DRS_ZWRITEENABLE, 0ul}, {D3DRS_ALPHATESTENABLE, 0ul}, {D3DRS_STENCILENABLE, 0ul}, {D3DRS_FOGENABLE, 0ul},
                 {D3DRS_CULLMODE, DWORD(D3DCULL_NONE)}, {D3DRS_LIGHTING, 0ul}, {D3DRS_SCISSORTESTENABLE, 0ul}, {D3DRS_COLORWRITEENABLE, 15ul}, {D3DRS_SRGBWRITEENABLE, 0ul},
                 {D3DRS_SEPARATEALPHABLENDENABLE, 0ul}, {D3DRS_BLENDOP, DWORD(D3DBLENDOP_ADD)}, {D3DRS_DESTBLEND, DWORD(D3DBLEND_ONE)}, {D3DRS_SHADEMODE, DWORD(D3DSHADE_GOURAUD)}, {D3DRS_SPECULARENABLE, 0ul}})
            dev->SetRenderState(state, value);
        for (const auto& [state, value] : {std::pair{D3DTSS_COLOROP, DWORD(D3DTOP_MODULATE)}, {D3DTSS_COLORARG1, DWORD(D3DTA_TEXTURE)}, {D3DTSS_COLORARG2, DWORD(D3DTA_DIFFUSE)},
                 {D3DTSS_ALPHAOP, DWORD(D3DTOP_MODULATE)}, {D3DTSS_ALPHAARG1, DWORD(D3DTA_TEXTURE)}, {D3DTSS_ALPHAARG2, DWORD(D3DTA_DIFFUSE)}, {D3DTSS_TEXCOORDINDEX, 0ul},
                 {D3DTSS_TEXTURETRANSFORMFLAGS, 0ul}})
            dev->SetTextureStageState(0, state, value);
        dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        dev->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        for (const auto state : {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER}) dev->SetSamplerState(0, state, D3DTEXF_POINT);
        dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, 0);
    }
    for (int way = 0; ok && way < CARD_WAYS; ++way) for (int pair = 0; ok && pair < CARD_PAIRS; ++pair) {
        const uint32_t(&c)[2] = CARD_COLOURS[pair];
        dev->SetPixelShader(nullptr);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        DrawCard(dev, pair % 2 == 0 ? 0xFFFFFFFF : 0);   // over the picture itself, or over black: nothing gets too bright to compare
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        dev->SetRenderState(D3DRS_SRCBLEND, way == 0 ? D3DBLEND_SRCALPHA : D3DBLEND_ONE);
        if (way == 0) for (const uint32_t one : c) DrawCard(dev, one);
        else { dev->SetPixelShader(g_card.shader[way]); DrawFilter(dev, CARD_FROM, CARD_FROM, CARD_TO, CARD_TO, 0, 0, 1, 1, c[0], c[1]); }
        ok = SUCCEEDED(dev->StretchRect(target, nullptr, flat, nullptr, D3DTEXF_NONE)) &&
             SUCCEEDED(dev->CreateOffscreenPlainSurface(CARD, CARD, screen.Format, D3DPOOL_SYSTEMMEM, &g_card.result[way][pair], nullptr)) &&
             SUCCEEDED(dev->GetRenderTargetData(flat, g_card.result[way][pair]));
    }
    for (IUnknown* one : {static_cast<IUnknown*>(made), static_cast<IUnknown*>(card), static_cast<IUnknown*>(target), static_cast<IUnknown*>(flat)}) if (one) one->Release();
    return g_card.drawn = ok;
}
bool StartCard(IDirect3DDevice9* dev) {
    IDirect3DSurface9 *screen = nullptr, *depth = nullptr;
    IDirect3DStateBlock9* states = nullptr;
    D3DVIEWPORT9 view{};
    D3DSURFACE_DESC d{};
    if (FAILED(dev->GetRenderTarget(0, &screen)) || !screen) return false;
    screen->GetDesc(&d);
    dev->GetDepthStencilSurface(&depth);
    dev->GetViewport(&view);
    bool ok = (d.Format == D3DFMT_A8R8G8B8 || d.Format == D3DFMT_X8R8G8B8) && SUCCEEDED(dev->CreateStateBlock(D3DSBT_ALL, &states)) &&
              SUCCEEDED(dev->CreatePixelShader(ROUND_TWICE, &g_card.shader[1])) &&
              SUCCEEDED(dev->CreatePixelShader(ROUND_ONCE, &g_card.shader[2])) && SUCCEEDED(dev->CreatePixelShader(ROUND_CUT, &g_card.shader[3]));
    if (ok) {
        const bool scene = SUCCEEDED(dev->BeginScene());   // fails if the game is already drawing, and that is fine
        ok = DrawCards(dev, d);
        dev->SetRenderTarget(0, screen);
        dev->SetDepthStencilSurface(depth);
        dev->SetViewport(&view);
        states->Apply();
        if (scene) dev->EndScene();
    }
    if (states) states->Release();
    if (depth) depth->Release();
    screen->Release();
    return ok;
}
// Reads the results once the card has drawn them. Never waits.
void ReadCard() {
    if (!g_card.drawn) return;
    D3DLOCKED_RECT last;
    IDirect3DSurface9* const end = g_card.result[CARD_WAYS - 1][CARD_PAIRS - 1];
    const HRESULT hr = end->LockRect(&last, nullptr, D3DLOCK_READONLY | D3DLOCK_DONOTWAIT);
    if (hr == D3DERR_WASSTILLDRAWING) return;
    if (SUCCEEDED(hr)) end->UnlockRect();
    unsigned different[CARD_WAYS] = {};
    for (int way = 1; way < CARD_WAYS; ++way) for (int pair = 0; pair < CARD_PAIRS; ++pair) {
        D3DLOCKED_RECT a, b;
        if (FAILED(g_card.result[0][pair]->LockRect(&a, nullptr, D3DLOCK_READONLY))) { different[way] = ~0u; break; }
        if (SUCCEEDED(g_card.result[way][pair]->LockRect(&b, nullptr, D3DLOCK_READONLY))) {
            for (int y = 0; y < CARD; ++y) for (int x = 0; x < CARD; ++x)
                different[way] += reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(a.pBits) + y * a.Pitch)[x] !=
                                  reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(b.pBits) + y * b.Pitch)[x];
            g_card.result[way][pair]->UnlockRect();
        } else different[way] = ~0u;
        g_card.result[0][pair]->UnlockRect();
        if (different[way] == ~0u) break;
    }
    int way = CARD_WAYS - 1;
    while (way && different[way]) --way;
    if (way) { g_filterShader = g_card.shader[way]; Log("colour filter: one pass instead of two (rounding %d)", way); }
    else Log("colour filter: as the game does, this card rounds in another way (%u, %u and %u pixels of %d)", different[1], different[2], different[3], CARD * CARD * CARD_PAIRS);
    ReleaseCard();
}

bool FilterInOnePass(uint32_t first, uint32_t second) {
    IDirect3DDevice9* const dev = *reinterpret_cast<IDirect3DDevice9**>(ADDR_Device);
    if (!dev || !g_filterShader) return false;

    enum { Raster = 1, ZTest = 6, ZWrite = 8, Filter = 9, SrcBlend = 10, DestBlend = 11, Alpha = 12, Fog = 14 };   // of RenderWare
    const auto device = *reinterpret_cast<const uintptr_t*>(0xC97B24);
    const auto set = *reinterpret_cast<int(__cdecl* const*)(int, uintptr_t)>(device + 0x20);
    const auto draw = *reinterpret_cast<int(__cdecl* const*)(int, void*, int, const uint16_t*, int)>(device + 0x34);
    auto* const quad = reinterpret_cast<uint8_t*>(0xC400D8);
    set(Filter, 1); set(Fog, 0); set(ZTest, 0); set(ZWrite, 0);
    set(Raster, *reinterpret_cast<const uintptr_t*>(0xC402D8));
    set(Alpha, 1); set(SrcBlend, 2); set(DestBlend, 2);
    const D3DCOLOR last = ToD3D(second);   // the colour the game leaves there
    for (int i = 0; i < 4; ++i) std::memcpy(quad + 28 * i + 16, &last, 4);
    // An empty triangle: RenderWare sends its states to the card then.
    static const uint16_t nothing[] = {0, 0, 0};
    draw(3, quad, 4, nothing, 3);
    // RenderWare remembers what it has set: everything is put back.
    IDirect3DPixelShader9* shader = nullptr;
    IDirect3DVertexDeclaration9* layout = nullptr;
    IDirect3DVertexBuffer9* points = nullptr;
    IDirect3DIndexBuffer9* order = nullptr;
    UINT offset = 0, stride = 0;
    dev->GetPixelShader(&shader); dev->GetVertexDeclaration(&layout); dev->GetStreamSource(0, &points, &offset, &stride); dev->GetIndices(&order);
    dev->SetPixelShader(g_filterShader);
    dev->SetFVF(FILTER_POINT);
    const auto corner = [&](int i) { return reinterpret_cast<const float*>(quad + 28 * i); };
    const float *from = corner(0), *to = corner(2);
    DrawFilter(dev, from[0], from[1], to[0], to[1], from[5], from[6], to[5], to[6], first, second);
    dev->SetPixelShader(shader); dev->SetVertexDeclaration(layout); dev->SetStreamSource(0, points, offset, stride); dev->SetIndices(order);
    for (IUnknown* one : {static_cast<IUnknown*>(shader), static_cast<IUnknown*>(layout), static_cast<IUnknown*>(points), static_cast<IUnknown*>(order)}) if (one) one->Release();
    set(Filter, 2); set(ZTest, 1); set(ZWrite, 1); set(Raster, 0); set(SrcBlend, 5); set(DestBlend, 6);   // as the game leaves them
    return true;
}
void __cdecl HookedFilter(uint32_t first, uint32_t second) {
    ReadCard();
    if (!FilterInOnePass(first, second)) g_origFilter(first, second);
}
void InstallFilter() {
    IDirect3DDevice9* const dev = *reinterpret_cast<IDirect3DDevice9**>(ADDR_Device);
    uint32_t sum = 2166136261u;
    for (uintptr_t p = FN_ColourFilter; p < END_ColourFilter; ++p) sum = (sum ^ *reinterpret_cast<const uint8_t*>(p)) * 16777619u;
    const auto* const call = reinterpret_cast<const uint8_t*>(SITE_ColourFilter);
    if (sum != 0x418D244C || *call != 0xE8 || SITE_ColourFilter + 5 + *reinterpret_cast<const int32_t*>(call + 1) != FN_ColourFilter) {
        Log("colour filter: changed by another mod, left alone");
        return;
    }
    if (!dev || !StartCard(dev)) { ReleaseCard(); Log("colour filter: the test card cannot be drawn, left alone"); return; }
    HookCall(SITE_ColourFilter, &HookedFilter, g_origFilter, FN_ColourFilter);
}
