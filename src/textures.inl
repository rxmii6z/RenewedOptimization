// ---- large texture files, a little at a time ---------------------------------------------------------------------------
// The game makes all the textures of a file in the frame where the file has been read. Mods have files with hundreds of them:
// the picture stops for 30 ms or more. Here they are made about 1 ms at a time, while the game believes that the file is still
// being read. If it needs the file at once, the rest is made at once, as before.
constexpr uintptr_t SITE_Channel = 0x15670CA, EXPECT_Channel = 0x40E170;    // CStreaming::LoadRequestedModels, once per tick
constexpr uintptr_t SITE_Status = 0x40E179, EXPECT_Status = 0x4063E0;       // has this file been read?
constexpr uintptr_t SITE_ReadDict = 0x731E09, EXPECT_ReadDict = 0x730FC0;   // makes the textures of a file
constexpr uintptr_t SITE_ReadHalf = 0x731969, EXPECT_ReadHalf = 0x731070;   // the same for the largest files: half of them, the rest later
constexpr uintptr_t SITE_Update = 0x53BF0B, EXPECT_Update = 0x40E670;      // CStreaming::Update
constexpr uintptr_t ADDR_LoadAll = 0x40EA10;                                // CStreaming::LoadAllRequestedModels
constexpr uint32_t LARGE_FILE = 1536 * 1024;
constexpr int STILL_READING = 0xFF;
bool g_splitTextures = true;

struct Channel { int ids[16]; int offsets[16]; int state; uint8_t rest[0x14]; };   // one of the two files being read
static_assert(sizeof(Channel) == 0x98);
struct MemoryBlock { const uint8_t* start; uint32_t size; };
struct TextureJob {
    const uint8_t* file = nullptr;
    void* dict = nullptr;
    int channel = 0, place = 0, id = 0;
    unsigned left = 0;              // textures not made yet
    bool given = false;             // the game is about to ask for the file: no more waiting
    bool failed = false;
    uint32_t stream[16] = {};
} g_job;
Channel* g_channels = nullptr;
uint8_t* const* g_buffers = nullptr;
bool g_offsetsKnown = false, g_mayWait = false, g_inUpdate = false, g_loadAll = false;
const uint8_t* g_flags = nullptr;       // of the files, 20 bytes apart
const int* g_requested = nullptr;       // number of files in the queue
int g_fileCount = 0;

using ChannelFn = bool(__cdecl*)(int);
using StatusFn = int(__cdecl*)(int);
using ReadDictFn = void*(__cdecl*)(void*);
using MakeDictFn = void*(__cdecl*)();
using AddTextureFn = void*(__cdecl*)(void*, void*);
ChannelFn g_origChannel = nullptr;
StatusFn g_origStatus = nullptr;
ReadDictFn g_origReadDict = nullptr, g_origReadHalf = nullptr, g_readTexture = nullptr;
MakeDictFn g_makeDict = nullptr;
AddTextureFn g_addTexture = nullptr;
void(__cdecl* g_origUpdate)() = nullptr;
void(__cdecl* g_origLoadAll)(bool) = nullptr;

// In whole numbers: Direct3D lowers the precision of the processor's other numbers, too much for a clock.
int64_t Now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
int64_t SliceTicks() {
    static const int64_t ticks = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart / 1000; }();
    return ticks;
}
void DropJob() {
    if (g_job.dict) reinterpret_cast<int(__cdecl*)(void*)>(0x7F36A0)(g_job.dict);   // RwTexDictionaryDestroy, with its textures
    g_job.dict = nullptr;
    g_job.file = nullptr;
}
// Makes textures for 1 ms, or all that are left. False: the file is not as expected, the game will read it itself.
bool MakeTextures(bool all = false) {
    const int64_t end = Now() + SliceTicks();
    while (g_job.left) {
        void* const texture = g_readTexture(g_job.stream);
        if (!texture) { g_job.failed = true; DropJob(); return false; }
        g_addTexture(g_job.dict, texture);
        --g_job.left;
        if (!all && Now() >= end) break;
    }
    return true;
}
// Same steps as the game's own function (0x730FC0), up to the first texture.
bool StartJob(const uint8_t* file, int channel, int place) {
    const auto findChunk = reinterpret_cast<int(__cdecl*)(void*, uint32_t, uint32_t*, uint32_t*)>(0x7ED2D0);
    MemoryBlock block{file, *reinterpret_cast<const uint32_t*>(file + 4) + 12};
    reinterpret_cast<void*(__cdecl*)(void*, int, int, int, void*)>(0x7EC810)(g_job.stream, 0, 3, 1, &block);
    uint32_t size = 0;
    uint16_t header[2] = {};
    if (!findChunk(g_job.stream, 0x16, nullptr, nullptr) || !findChunk(g_job.stream, 1, &size, nullptr) || size != sizeof header ||
        reinterpret_cast<unsigned(__cdecl*)(void*, void*, unsigned)>(0x7EC9D0)(g_job.stream, header, size) != size) return false;
    g_job.dict = g_makeDict();
    if (!g_job.dict) return false;
    g_job.file = file; g_job.channel = channel; g_job.place = place; g_job.id = g_channels[channel].ids[place];
    g_job.left = header[0]; g_job.given = false; g_job.failed = false;
    static bool logged = false;
    if (!logged) { logged = true; Log("first large texture file: %.1f MB, %u textures", (block.size - 12) / 1048576.0, g_job.left); }
    return true;
}
bool JobIsCurrent() {
    const Channel& c = g_channels[g_job.channel];
    return !g_job.given && c.state == 1 && c.ids[g_job.place] == g_job.id;
}
// True: a large file of this channel is not ready yet.
bool MustWait(int channel) {
    if (g_job.file && g_job.channel != channel) return false;   // one at a time: the other channel goes the usual way
    const Channel& c = g_channels[channel];
    if (g_job.file) return MakeTextures() && g_job.left;
    if (g_job.failed) { g_job.failed = false; return false; }
    const uint8_t* const buffer = g_buffers[channel];
    for (int i = 0; buffer && i < (g_offsetsKnown ? 16 : 1); ++i) {
        if (c.ids[i] == -1) continue;
        const auto* head = reinterpret_cast<const uint32_t*>(buffer + (i ? c.offsets[i] * 2048 : 0));
        if (head[0] != 0x16 || head[1] < LARGE_FILE || head[1] > 0x10000000 || head[3] != 1) continue;
        return StartJob(reinterpret_cast<const uint8_t*>(head), channel, i) && MakeTextures() && g_job.left;
    }
    return false;
}
// "Load all that is in the queue now", from the streaming of the world: it wants a vehicle or a ped. A file that only the scenery
// uses can come later, the game draws the place without it until then. Files that something requires have a flag (0x1E).
bool CanComeLater(int channel) {
    if (!g_job.file) {
        if (g_job.failed) return false;
        MustWait(channel);
    }
    return g_job.file && g_job.channel == channel && !(g_flags[g_job.id * 20] & 0x1E);
}
// Is a file that something requires still in the queue?
bool RequiredFileLeft() {
    if (*g_requested <= 0) return false;
    for (const uint8_t *f = g_flags, *end = f + g_fileCount * 20; f != end; f += 20)
        if (f[10] == 2 && (*f & 0x1E)) return true;   // [10]: its state, 2 = asked for
    return false;
}
void __cdecl HookedLoadAll(bool onlyPriority) {
    const bool outer = g_inUpdate && !g_loadAll;
    if (outer) g_loadAll = true;
    g_origLoadAll(onlyPriority);
    if (!outer) return;
    g_loadAll = false;
    // The kept file holds one of the two channels. If something could not be loaded because of that, do it all as before.
    if (g_job.file && RequiredFileLeft()) g_origLoadAll(onlyPriority);
}
void __cdecl HookedUpdate() {
    g_inUpdate = true;
    g_origUpdate();
    g_inUpdate = false;
}
int __cdecl HookedStatus(int channel) {
    const int status = g_origStatus(channel);
    if (g_job.file && !JobIsCurrent()) DropJob();   // the game gave up this file
    if (status == 0 && unsigned(channel) < 2 && g_channels[channel].state == 1) {
        if (g_mayWait ? MustWait(channel) : g_loadAll && CanComeLater(channel)) return STILL_READING;
        if (g_job.file && g_job.channel == channel) g_job.given = true;
    }
    return status;
}
bool __cdecl HookedChannel(int channel) {
    g_mayWait = true;
    const bool done = g_origChannel(channel);
    g_mayWait = false;
    return done;
}
// The textures made here, if the game now reads the same file.
void* TakeTextures(const void* stream) {
    const auto* const st = static_cast<const uint32_t*>(stream);   // over memory: what it reads begins at [5]
    if (!g_job.file || st[0] != 3 || st[5] != reinterpret_cast<uintptr_t>(g_job.file) || !MakeTextures(true)) return nullptr;
    void* const dict = g_job.dict;
    g_job.dict = nullptr;
    g_job.file = nullptr;
    return dict;
}
void* __cdecl HookedReadDict(void* stream) {
    void* const dict = TakeTextures(stream);
    return dict ? dict : g_origReadDict(stream);
}
void* __cdecl HookedReadHalf(void* stream) {
    void* const dict = TakeTextures(stream);
    if (!dict) return g_origReadHalf(stream);
    *reinterpret_cast<int*>(0x8D6088) = 0;                      // textures left for the second half
    *reinterpret_cast<uint32_t*>(0xC87FE8) = g_job.stream[3];   // and where they begin
    return dict;
}
// Once per picture.
void ContinueTextures() {
    if (!g_job.file) return;
    if (!JobIsCurrent()) DropJob(); else MakeTextures();
}

// The function that a call of the game goes to now: another mod's when it has changed it.
template <class Fn>
bool TargetOf(uintptr_t site, Fn& out) {
    if (*reinterpret_cast<const uint8_t*>(site) != 0xE8) return false;
    out = reinterpret_cast<Fn>(site + 5 + *reinterpret_cast<const int32_t*>(site + 1));
    return true;
}
bool InGame(uintptr_t at) {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return at + 16 < base + nt->OptionalHeader.SizeOfImage;
}
bool InstallTextures() {
    // Where the lists are: read in the game's code, a limit adjuster can move them.
    const auto* ids = reinterpret_cast<const uint8_t*>(0x40E1DA);       // lea ebx, [ebp + ids]
    const auto* buffers = reinterpret_cast<const uint8_t*>(0x40E1B0);   // mov edi, [esi*4 + buffers]
    static const uint8_t offsets[] = {0x8B, 0x44, 0x24, 0x1C, 0x8B, 0x4B, 0x40};
    const auto* flags = reinterpret_cast<const uint8_t*>(0x40C8E4);     // test byte ptr [ebx + flags], 0Eh
    const auto* requested = reinterpret_cast<const uint8_t*>(0x40EA2E); // mov eax, [requested]
    const auto* last = reinterpret_cast<const uint8_t*>(0x40E29B);      // cmp esi, end of the ipl files
    if (!InGame(SITE_Channel) || *reinterpret_cast<const uint8_t*>(SITE_Channel) != 0xE8 || ids[0] != 0x8D || ids[1] != 0x9D ||
        buffers[0] != 0x8B || buffers[1] != 0x3C || buffers[2] != 0xB5 || flags[0] != 0xF6 || flags[1] != 0x83 || requested[0] != 0xA1 ||
        last[0] != 0x81 || last[1] != 0xFE || !TargetOf(0x731004, g_makeDict) || !TargetOf(0x731026, g_readTexture) ||
        !TargetOf(0x731034, g_addTexture)) {
        Log("large texture files: the loader of this game is different, skipped");
        return false;
    }
    std::memcpy(&g_channels, ids + 2, 4);
    std::memcpy(&g_buffers, buffers + 3, 4);
    std::memcpy(&g_flags, flags + 2, 4);
    std::memcpy(&g_requested, requested + 1, 4);
    std::memcpy(&g_fileCount, last + 2, 4);
    g_fileCount += 805;   // animations, recordings and scripts come after
    g_offsetsKnown = std::memcmp(reinterpret_cast<const void*>(0x40E2AF), offsets, sizeof offsets) == 0;
    if (!HookCall(SITE_ReadDict, &HookedReadDict, g_origReadDict, EXPECT_ReadDict) ||
        !HookCall(SITE_ReadHalf, &HookedReadHalf, g_origReadHalf, EXPECT_ReadHalf) || !HookCall(SITE_Status, &HookedStatus, g_origStatus, EXPECT_Status) ||
        !HookCall(SITE_Channel, &HookedChannel, g_origChannel, EXPECT_Channel)) return false;
    // The function begins with a jump in this version of the game.
    auto* const entry = reinterpret_cast<uint8_t*>(ADDR_LoadAll);
    if (entry[0] == 0xE9 && HookCall(SITE_Update, &HookedUpdate, g_origUpdate, EXPECT_Update)) {
        uint8_t expect[5], jump[5] = {0xE9};
        std::memcpy(expect, entry, 5);
        g_origLoadAll = reinterpret_cast<void(__cdecl*)(bool)>(ADDR_LoadAll + 5 + *reinterpret_cast<const int32_t*>(entry + 1));
        const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HookedLoadAll) - (ADDR_LoadAll + 5));
        std::memcpy(jump + 1, &rel, 4);
        Patch(ADDR_LoadAll, expect, jump);
    }
    Log("large texture files are made a little at a time");
    return true;
}
