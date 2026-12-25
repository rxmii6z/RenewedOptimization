// ---- shader values sent again and again --------------------------------------------------------------------------------
// The render pipelines send every value of their shaders for each object drawn, and most are already there (94% on Project
// Eagle). A copy of what the device holds is kept, and a call that changes nothing is not made.
constexpr uintptr_t ADDR_Device = 0xC97C28;
using ConstantsFn = HRESULT(WINAPI*)(IDirect3DDevice9*, UINT, const float*, UINT);
struct Constants { ConstantsFn orig; float value[256][4]; bool known[256]; };
Constants g_constants[2];   // vertex shaders, pixel shaders
IDirect3DDevice9* g_device = nullptr;
bool g_skipSame = true, g_recording = false;
DWORD g_drawThread = 0;

void ForgetConstants() { for (Constants& c : g_constants) std::memset(c.known, 0, sizeof c.known); }

template <int Kind>
HRESULT WINAPI HookedConstants(IDirect3DDevice9* dev, UINT first, const float* values, UINT count) {
    Constants& c = g_constants[Kind];
    // Between BeginStateBlock and EndStateBlock the values are written down for later, not set.
    if (dev != g_device || g_recording) return c.orig(dev, first, values, count);
    if (!values || first >= 256 || count > 256 - first || GetCurrentThreadId() != g_drawThread) {
        std::memset(c.known, 0, sizeof c.known);
        return c.orig(dev, first, values, count);
    }
    UINT i = 0;
    for (; i < count; ++i) {
        const __m128i now = _mm_loadu_si128(reinterpret_cast<const __m128i*>(values + 4 * i));
        if (!c.known[first + i] || _mm_movemask_epi8(_mm_cmpeq_epi32(now, _mm_loadu_si128(reinterpret_cast<const __m128i*>(c.value[first + i])))) != 0xFFFF) break;
    }
    if (i == count) return D3D_OK;
    const HRESULT hr = c.orig(dev, first, values, count);
    for (; i < count; ++i) { std::memcpy(c.value[first + i], values + 4 * i, 16); c.known[first + i] = SUCCEEDED(hr); }
    if (FAILED(hr)) std::memset(c.known + first, 0, count);
    return hr;
}

template <class Fn>
bool HookMethod(void* object, int slot, Fn hook, Fn& orig) {
    auto* const at = *reinterpret_cast<uintptr_t**>(object) + slot;
    orig = reinterpret_cast<Fn>(*at);
    const auto to = reinterpret_cast<uintptr_t>(hook);
    return Write(reinterpret_cast<uintptr_t>(at), &to, sizeof to);
}
// The Direct3D of Windows writes the functions of the device again at a Reset and around a recorded state block. A hook
// returns only where the function it replaced is: anything else there is another mod, which may call ours.
template <class Fn>
void HookAgain(int slot, Fn hook, Fn& orig) {
    if ((*reinterpret_cast<uintptr_t**>(g_device))[slot] == reinterpret_cast<uintptr_t>(orig)) HookMethod(g_device, slot, hook, orig);
}
void HookDeviceAgain();

using ResetFn = HRESULT(WINAPI*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using BeginBlockFn = HRESULT(WINAPI*)(IDirect3DDevice9*);
using EndBlockFn = HRESULT(WINAPI*)(IDirect3DDevice9*, IDirect3DStateBlock9**);
using ApplyFn = HRESULT(WINAPI*)(IDirect3DStateBlock9*);
ResetFn g_origReset = nullptr;
BeginBlockFn g_origBeginBlock = nullptr;
EndBlockFn g_origEndBlock = nullptr;
ApplyFn g_origApply = nullptr;
HRESULT WINAPI HookedReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
    const HRESULT hr = g_origReset(dev, pp);
    if (dev == g_device) { g_recording = false; HookDeviceAgain(); }
    return hr;
}
HRESULT WINAPI HookedBeginBlock(IDirect3DDevice9* dev) {
    const HRESULT hr = g_origBeginBlock(dev);
    if (dev == g_device && SUCCEEDED(hr)) { g_recording = true; HookDeviceAgain(); }
    return hr;
}
HRESULT WINAPI HookedEndBlock(IDirect3DDevice9* dev, IDirect3DStateBlock9** out) {
    const HRESULT hr = g_origEndBlock(dev, out);
    if (dev == g_device && g_recording) { g_recording = false; HookDeviceAgain(); }
    return hr;
}
HRESULT WINAPI HookedApply(IDirect3DStateBlock9* block) { ForgetConstants(); return g_origApply(block); }
void HookDeviceAgain() {
    ForgetConstants();
    HookAgain(16, &HookedReset, g_origReset);
    HookAgain(60, &HookedBeginBlock, g_origBeginBlock);
    HookAgain(61, &HookedEndBlock, g_origEndBlock);
    HookAgain(94, &HookedConstants<0>, g_constants[0].orig);
    HookAgain(109, &HookedConstants<1>, g_constants[1].orig);
}

// DXVK answers to this interface (ID3D9VkInteropDevice), the Direct3D of Windows does not.
bool IsDxvk(IDirect3DDevice9* dev) {
    static const GUID interop = {0x2eaa4b89, 0x0107, 0x4bdb, {0x87, 0xf7, 0x0f, 0x54, 0x1c, 0x49, 0x3c, 0xe0}};
    IUnknown* found = nullptr;
    if (FAILED(dev->QueryInterface(interop, reinterpret_cast<void**>(&found))) || !found) return false;
    found->Release();
    return true;
}
void LogRenderer() {
    if (IDirect3DDevice9* dev = *reinterpret_cast<IDirect3DDevice9**>(ADDR_Device))
        Log("Direct3D 9: %s", IsDxvk(dev) ? "DXVK" : "DXVK not found (it is recommended, not required)");
}
void InstallD3D(IDirect3DDevice9* dev) {
    g_device = dev;
    g_drawThread = GetCurrentThreadId();
    IDirect3DStateBlock9* block = nullptr;
    if (!g_device || FAILED(g_device->CreateStateBlock(D3DSBT_VERTEXSTATE, &block)) || !block) { Log("shader values: no Direct3D device, skipped"); return; }
    const bool ok = HookMethod(block, 5, &HookedApply, g_origApply) && HookMethod(g_device, 16, &HookedReset, g_origReset) &&
                    HookMethod(g_device, 60, &HookedBeginBlock, g_origBeginBlock) && HookMethod(g_device, 61, &HookedEndBlock, g_origEndBlock);
    block->Release();
    if (ok && HookMethod(g_device, 94, &HookedConstants<0>, g_constants[0].orig) && HookMethod(g_device, 109, &HookedConstants<1>, g_constants[1].orig))
        Log("shader values that are already set are not sent again");
}
