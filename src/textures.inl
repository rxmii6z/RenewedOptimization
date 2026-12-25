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
constexpr uint32_t LARGE = 1536 * 1024;       // together, the texture files of a channel
constexpr uint32_t SOON_DONE = 8 * 1024 * 1024;
constexpr int STILL_READING = 0xFF;
bool g_splitTextures = true;

struct Channel { int ids[16]; int offsets[16]; int state; uint8_t rest[0x14]; };   // one of the two files being read
static_assert(sizeof(Channel) == 0x98);
struct MemoryBlock { const uint8_t* start; uint32_t size; };
// The texture files of one channel, which are made one after the other.
struct TextureFile {
    const uint8_t* start = nullptr;   // null: not ours any more
    void* dict = nullptr;
    int place = 0, id = 0;
    unsigned size = 0;
    uint32_t end = 0;                 // where the reading of the file stopped
};
struct TextureJob {
    TextureFile files[16];
    int count = 0, current = 0;       // no job: count = 0
    unsigned textures = 0, left = 0;  // of the current file: all, and not made yet
    bool given = false;               // the game is about to ask for the files: no more waiting
    uint32_t stream[16] = {};
    bool Ready() const { return current >= count; }
} g_jobs[2];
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
void DropFile(TextureFile& f) {
    if (f.dict) reinterpret_cast<int(__cdecl*)(void*)>(0x7F36A0)(f.dict);   // RwTexDictionaryDestroy, with its textures
    f.dict = nullptr;
    f.start = nullptr;
}
void DropJob(TextureJob& job) {
    for (int i = 0; i < job.count; ++i) DropFile(job.files[i]);
    job.count = job.current = 0;
    job.given = false;
}
// Same steps as the game's own function (0x730FC0), up to the first texture.
bool StartFile(TextureJob& job, TextureFile& f) {
    const auto findChunk = reinterpret_cast<int(__cdecl*)(void*, uint32_t, uint32_t*, uint32_t*)>(0x7ED2D0);
    MemoryBlock block{f.start, f.size};
    reinterpret_cast<void*(__cdecl*)(void*, int, int, int, void*)>(0x7EC810)(job.stream, 0, 3, 1, &block);
    uint32_t size = 0;
    uint16_t header[2] = {};
    if (!findChunk(job.stream, 0x16, nullptr, nullptr) || !findChunk(job.stream, 1, &size, nullptr) || size != sizeof header ||
        reinterpret_cast<unsigned(__cdecl*)(void*, void*, unsigned)>(0x7EC9D0)(job.stream, header, size) != size) return false;
    f.dict = g_makeDict();
    job.textures = job.left = header[0];
    return f.dict != nullptr;
}
// Makes textures until this time, or (end = 0) all those of the current file. A file that is not as expected is left to the game.
void MakeTextures(TextureJob& job, int64_t end) {
    while (!job.Ready()) {
        TextureFile& f = job.files[job.current];
        if (f.start && !f.dict && !StartFile(job, f)) DropFile(f);
        while (f.start && job.left) {
            void* const texture = g_readTexture(job.stream);
            if (!texture) { DropFile(f); break; }
            g_addTexture(f.dict, texture);
            --job.left;
            if (end && Now() >= end) return;
        }
        f.end = job.stream[3];
        ++job.current;
        if (!end) return;
    }
}
// The game can give up a file while it waits.
void ForgetGoneFiles(int channel) {
    TextureJob& job = g_jobs[channel];
    const Channel& c = g_channels[channel];
    bool any = false;
    for (int i = 0; i < job.count; ++i) {
        TextureFile& f = job.files[i];
        if (!f.start) continue;
        if (job.given || c.state != 1 || c.ids[f.place] != f.id) DropFile(f); else any = true;
    }
    if (job.count && !any) DropJob(job);
}
void StartJob(int channel) {
    TextureJob& job = g_jobs[channel];
    const Channel& c = g_channels[channel];
    const uint8_t* const buffer = g_buffers[channel];
    uint32_t total = 0;
    for (int i = 0; buffer && i < (g_offsetsKnown ? 16 : 1); ++i) {
        if (c.ids[i] == -1) continue;
        const auto* head = reinterpret_cast<const uint32_t*>(buffer + (i ? c.offsets[i] * 2048 : 0));
        if (head[0] != 0x16 || head[1] > 0x10000000 || head[3] != 1) continue;
        TextureFile& f = job.files[job.count++];
        f = {};
        f.start = reinterpret_cast<const uint8_t*>(head);
        f.place = i;
        f.id = c.ids[i];
        f.size = head[1] + 12;
        total += f.size;
    }
    job.current = 0;
    job.given = false;
    if (total < LARGE) { job.count = 0; return; }
    static bool logged = false;
    if (!logged) { logged = true; Log("first large load of textures: %.1f MB, %d files", total / 1048576.0, job.count); }
}
// True: the texture files of this channel are not ready yet.
bool MustWait(int channel) {
    TextureJob& job = g_jobs[channel];
    if (!job.count) StartJob(channel);
    MakeTextures(job, Now() + SliceTicks());
    return !job.Ready();
}
unsigned BytesLeft(const TextureJob& job) {
    unsigned n = 0;
    for (int i = job.current; i < job.count; ++i) {
        const TextureFile& f = job.files[i];
        if (f.start) n += i == job.current && f.dict && job.textures ? unsigned(uint64_t(f.size) * job.left / job.textures) : f.size;
    }
    return n;
}
// Files of vehicles, peds and weapons never come later: the game makes these at once, sometimes without a flag on their files.
std::vector<bool> g_actorTextures;      // by the low 16 bits of the number of the texture file
bool IsActor(const ModelInfo* m) {
    const int type = reinterpret_cast<uint8_t(__thiscall*)(const ModelInfo*)>(m->vtable[4])(m);
    return type == 4 || type == 6 || type == 7;
}
void FindActorTextures() {
    g_actorTextures.assign(0x10000, false);
    for (int id = 0; id < g_modelCount; ++id)
        if (const ModelInfo* m = g_models[id]; m && IsActor(m)) g_actorTextures[m->textures] = true;
}
uint8_t FlagsOf(int id) { return g_flags[id * 20]; }
// Files that something requires have a flag (0x1E).
bool Required(int id) {
    if (FlagsOf(id) & 0x1E) return true;
    if (id < g_modelCount) return g_models[id] && IsActor(g_models[id]);
    return g_actorTextures[(id - g_modelCount) & 0xFFFF] && id < g_modelCount + 0x10000;
}
// "Load all that is in the queue now", from the streaming of the world or from the traffic: it wants a collision, a vehicle or a
// ped. Files that only the scenery uses can come later, the game draws the place without them until then.
bool CanComeLater(int channel) {
    for (const int id : g_channels[channel].ids) if (id != -1 && Required(id)) return false;
    return g_jobs[channel].count ? !g_jobs[channel].Ready() : MustWait(channel);   // no time spent again at each question
}
// Is a file that something requires still in the queue?
bool RequiredFileLeft() {
    if (*g_requested <= 0) return false;
    for (int id = 0; id < g_fileCount; ++id) if (g_flags[id * 20 + 10] == 2 && Required(id)) return true;   // its state, 2 = asked for
    return false;
}
bool Waiting(int channel) { return g_jobs[channel].count && !g_jobs[channel].Ready() && g_channels[channel].state == 1; }
void __cdecl HookedLoadAll(bool onlyPriority) {
    if (!g_inUpdate || g_loadAll) { g_origLoadAll(onlyPriority); return; }
    g_loadAll = true;
    g_origLoadAll(onlyPriority);
    // Files that wait hold a channel or both. If something required is still missing, those with a lot left to do are given up for
    // now and asked for again afterwards.
    std::vector<std::pair<int, uint8_t>> later;
    for (int again = 0; again < 3 && (Waiting(0) || Waiting(1)) && RequiredFileLeft(); ++again) {
        bool freed = false;
        for (int channel = 0; channel < 2; ++channel) {
            if (!Waiting(channel) || BytesLeft(g_jobs[channel]) < SOON_DONE) continue;
            DropJob(g_jobs[channel]);
            const Channel files = g_channels[channel];
            for (const int id : files.ids) {
                if (id == -1) continue;
                later.emplace_back(id, FlagsOf(id));
                reinterpret_cast<void(__cdecl*)(int)>(0x4089A0)(id);   // CStreaming::RemoveModel
            }
            freed = true;
        }
        if (!freed) break;
        g_origLoadAll(onlyPriority);
    }
    g_loadAll = false;
    if ((Waiting(0) || Waiting(1)) && RequiredFileLeft()) g_origLoadAll(onlyPriority);   // all of it, as before
    for (const auto& [id, flags] : later) reinterpret_cast<void(__cdecl*)(int, int)>(0x4087E0)(id, flags);   // CStreaming::RequestModel
}
void __cdecl HookedUpdate() {
    g_inUpdate = true;
    g_origUpdate();
    g_inUpdate = false;
}
// The traffic and the people in the streets: some mods load there the vehicle that they have chosen.
constexpr uintptr_t SITE_Cars = 0x53C1C1, EXPECT_Cars = 0x4341C0, SITE_Peds[] = {0x53C030, 0x53C054}, EXPECT_Peds = 0x616650;
void(__cdecl* g_origCars)() = nullptr;
void(__cdecl* g_origPeds[2])(int) = {};
void __cdecl HookedCars() {
    g_inUpdate = true;
    g_origCars();
    g_inUpdate = false;
}
template <int N>
void __cdecl HookedPeds(int generate) {
    g_inUpdate = true;
    g_origPeds[N](generate);
    g_inUpdate = false;
}
int __cdecl HookedStatus(int channel) {
    const int status = g_origStatus(channel);
    if (unsigned(channel) >= 2) return status;
    ForgetGoneFiles(channel);
    if (status == 0 && g_channels[channel].state == 1) {
        if (g_mayWait ? MustWait(channel) : g_loadAll && CanComeLater(channel)) return STILL_READING;
        g_jobs[channel].given = true;
    }
    return status;
}
bool __cdecl HookedChannel(int channel) {
    g_mayWait = true;
    const bool done = g_origChannel(channel);
    g_mayWait = false;
    return done;
}
// The textures made here, if the game now reads the same file. The file that was being made is finished at once.
TextureFile* TakeTextures(const void* stream, void*& dict) {
    const auto* const st = static_cast<const uint32_t*>(stream);   // over memory: what it reads begins at [5]
    if (st[0] != 3) return nullptr;
    for (TextureJob& job : g_jobs) for (int i = 0; i < job.count; ++i) {
        TextureFile& f = job.files[i];
        if (!f.start || reinterpret_cast<uintptr_t>(f.start) != st[5]) continue;
        if (i == job.current && f.dict) MakeTextures(job, 0);
        dict = i < job.current ? f.dict : nullptr;
        f.start = nullptr;
        if (!dict) return nullptr;      // not begun, or not as expected: the game reads it
        f.dict = nullptr;
        return &f;
    }
    return nullptr;
}
void* __cdecl HookedReadDict(void* stream) {
    void* dict = nullptr;
    return TakeTextures(stream, dict) ? dict : g_origReadDict(stream);
}
void* __cdecl HookedReadHalf(void* stream) {
    void* dict = nullptr;
    const TextureFile* const f = TakeTextures(stream, dict);
    if (!f) return g_origReadHalf(stream);
    *reinterpret_cast<int*>(0x8D6088) = 0;              // textures left for the second half
    *reinterpret_cast<uint32_t*>(0xC87FE8) = f->end;    // and where they begin
    return dict;
}
// Once per picture.
void ContinueTextures() {
    const int64_t end = Now() + SliceTicks();
    for (int channel = 0; channel < 2; ++channel) {
        if (!g_jobs[channel].count) continue;
        ForgetGoneFiles(channel);
        if (Now() < end) MakeTextures(g_jobs[channel], end);
    }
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
    // The place of each file in the buffer: another mod can have changed the first instructions, what follows is enough to know.
    static const uint8_t place[] = {0xC1, 0xE1, 0x0B, 0x03, 0xCA}, offset[] = {0x8B, 0x53, 0x40};
    const auto* flags = reinterpret_cast<const uint8_t*>(0x40C8E4);     // test byte ptr [ebx + flags], 0Eh
    const auto* requested = reinterpret_cast<const uint8_t*>(0x40EA2E); // mov eax, [requested]
    const auto* last = reinterpret_cast<const uint8_t*>(0x40E29B);      // cmp esi, end of the ipl files
    if (!InGame(SITE_Channel) || *reinterpret_cast<const uint8_t*>(SITE_Channel) != 0xE8 || ids[0] != 0x8D || ids[1] != 0x9D ||
        buffers[0] != 0x8B || buffers[1] != 0x3C || buffers[2] != 0xB5 || flags[0] != 0xF6 || flags[1] != 0x83 || requested[0] != 0xA1 ||
        last[0] != 0x81 || last[1] != 0xFE || !TargetOf(0x731004, g_makeDict) || !TargetOf(0x731026, g_readTexture) ||
        !TargetOf(0x731034, g_addTexture) || !FindModelList()) {
        Log("large texture files: the loader of this game is different, skipped");
        return false;
    }
    std::memcpy(&g_channels, ids + 2, 4);
    std::memcpy(&g_buffers, buffers + 3, 4);
    std::memcpy(&g_flags, flags + 2, 4);
    std::memcpy(&g_requested, requested + 1, 4);
    std::memcpy(&g_fileCount, last + 2, 4);
    g_fileCount += 805;   // animations, recordings and scripts come after
    FindActorTextures();
    g_offsetsKnown = std::memcmp(reinterpret_cast<const void*>(0x40E2BE), place, sizeof place) == 0 &&
                     std::memcmp(reinterpret_cast<const void*>(0x40E2E7), offset, sizeof offset) == 0;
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
        if (Patch(ADDR_LoadAll, expect, jump)) {
            HookCall(SITE_Cars, &HookedCars, g_origCars, EXPECT_Cars);
            HookCall(SITE_Peds[0], &HookedPeds<0>, g_origPeds[0], EXPECT_Peds);
            HookCall(SITE_Peds[1], &HookedPeds<1>, g_origPeds[1], EXPECT_Peds);
        }
    }
    Log("large texture files are made a little at a time");
    return true;
}
