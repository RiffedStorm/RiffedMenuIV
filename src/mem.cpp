#include "mem.h"
#include "log.h"
#include <windows.h>
#include <cstring>

namespace Mem {
namespace {

uint8_t* g_textBegin = nullptr;
uint8_t* g_textEnd = nullptr;

Pool**    g_pedPool = nullptr;      // addresses of the game's pool pointers
Pool**    g_vehPool = nullptr;
Pool**    g_camPool = nullptr;
uint32_t** g_globals = nullptr;     // rage::scrProgram::ms_pGlobals
uint32_t* g_globalsSize = nullptr;
#pragma pack(push, 1)
struct SysArrayPacked { uint32_t data; int16_t count; int16_t size; };
#pragma pack(pop)
SysArrayPacked* g_threads = nullptr;
uint8_t* g_weaponInfo = nullptr;
bool     g_inited = false;

// "8B 3D ? ? ? ? 8B F1": the one match in .text, or nullptr (logged) for none or several.
uint8_t* FindOne(const char* name, const char* pattern)
{
    uint8_t bytes[96]; bool any[96]; int n = 0;
    for (const char* p = pattern; *p && n < 96;) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (*p == '?') { any[n] = true; bytes[n++] = 0; ++p; continue; }
        char hex[3] = { p[0], p[1], 0 };
        any[n] = false; bytes[n++] = (uint8_t)strtoul(hex, nullptr, 16);
        p += 2;
    }
    uint8_t* found = nullptr;
    int count = 0;
    for (uint8_t* s = g_textBegin; s + n <= g_textEnd; ++s) {
        if (s[0] != bytes[0]) continue;
        int i = 1;
        while (i < n && (any[i] || s[i] == bytes[i])) ++i;
        if (i == n) { if (!count++) found = s; }
    }
    if (count != 1) { Log("Memory: pattern '%s' found %d times, feature off", name, count); return nullptr; }
    return found;
}

template <typename T> T ReadAt(uint8_t* p) { T v; memcpy(&v, p, sizeof(T)); return v; }

// thread layout (FusionFix comvars.ixx: rage::scrThread): vtable, Serialized (88 bytes: id, program,
// state, pc...), stack/count/arg pointers, abort reason, then the 24-character program name.
constexpr int kThreadId = 0x04, kThreadState = 0x0C, kThreadName = 0x70, kThreadOnMission = 0x94;

bool PrintableName(const char* s)
{
    int n = 0;
    for (; n < 24 && s[n]; ++n) if ((unsigned char)s[n] < 0x20 || (unsigned char)s[n] > 0x7E) return false;
    return n > 0 && n < 24;
}

} // namespace

uint8_t* Find(const char* name, const char* pattern) { return g_textBegin ? FindOne(name, pattern) : nullptr; }

bool Readable(const void* p, size_t n)
{
    if (!p || (uintptr_t)p < 0x10000) return false;
    // A tiny cache of the last region: most reads land in the same few.
    static thread_local MEMORY_BASIC_INFORMATION last{};
    uintptr_t a = (uintptr_t)p, b = a + n;
    auto ok = [&](const MEMORY_BASIC_INFORMATION& m) {
        uintptr_t lo = (uintptr_t)m.BaseAddress, hi = lo + m.RegionSize;
        if (m.State != MEM_COMMIT || (m.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !m.Protect) return false;
        return a >= lo && b <= hi;
    };
    if (last.RegionSize && ok(last)) return true;
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(p, &m, sizeof(m))) return false;
    last = m;
    return ok(m);
}

void Init()
{
    if (g_inited) return;
    g_inited = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    auto dos = (IMAGE_DOS_HEADER*)exe;
    auto nt = (IMAGE_NT_HEADERS*)((uint8_t*)exe + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        if (!memcmp(sec[i].Name, ".text", 5)) {
            g_textBegin = (uint8_t*)exe + sec[i].VirtualAddress;
            g_textEnd = g_textBegin + sec[i].Misc.VirtualSize;
        }
    if (!g_textBegin) { Log("Memory: no .text section, memory features off"); return; }
    DWORD t0 = GetTickCount();

    if (uint8_t* m = FindOne("ped pool", "8B 3D ? ? ? ? 8B F1 8B 47")) g_pedPool = ReadAt<Pool**>(m + 2);
    if (uint8_t* m = FindOne("vehicle pool", "8B 15 ? ? ? ? 46 3B 72 ? 7C ? 5E")) g_vehPool = ReadAt<Pool**>(m + 2);
    if (uint8_t* m = FindOne("camera pool", "8B 0D ? ? ? ? E8 ? ? ? ? 85 C0 74 ? 80 7C 24 ? ? 75")) g_camPool = ReadAt<Pool**>(m + 2);
    if (uint8_t* m = FindOne("script globals", "A3 ? ? ? ? A1 ? ? ? ? 33 DB F7 E7 0F 90 C3 6A 00")) {
        g_globals = ReadAt<uint32_t**>(m + 1);
        g_globalsSize = ReadAt<uint32_t*>(m + 6);
    }
    if (uint8_t* m = FindOne("script threads", "8B 15 ? ? ? ? 5E 85 D2 74 ? 8B 03")) g_threads = ReadAt<SysArrayPacked*>(m + 2);
    // Two separate places agree on the weapon table: the loader's loop and GetWeaponInfo.
    uint8_t* w1 = FindOne("weapon table", "81 C3 ? ? ? ? 89 03");
    uint8_t* w2 = FindOne("weapon lookup", "8B 44 24 04 83 F8 3C 7D ? 69 C0 10 01 00 00 05");
    if (w1 && w2 && ReadAt<uint8_t*>(w1 + 2) == ReadAt<uint8_t*>(w2 + 16)) g_weaponInfo = ReadAt<uint8_t*>(w1 + 2);
    else if (w1 || w2) Log("Memory: the two weapon table patterns disagree, weapon tuning off");

    HMODULE base = exe;
    auto rva = [base](const void* p) { return p ? (unsigned)((uintptr_t)p - (uintptr_t)base) : 0u; };
    Log("Memory: scanned in %lu ms. ped pool +%X, vehicle pool +%X, cam pool +%X, globals +%X (size +%X), threads +%X, weapons +%X",
        GetTickCount() - t0, rva(g_pedPool), rva(g_vehPool), rva(g_camPool), rva(g_globals), rva(g_globalsSize), rva(g_threads), rva(g_weaponInfo));
}

static Pool* Deref(Pool** pp)
{
    if (!pp) return nullptr;
    Pool* p = *pp;
    if (!Readable(p, sizeof(Pool)) || p->size <= 0 || p->size > 100000 || p->itemSize <= 0 || p->itemSize > 0x10000) return nullptr;
    return p;
}
Pool* PedPool() { return Deref(g_pedPool); }
Pool* VehiclePool() { return Deref(g_vehPool); }
Pool* CamPool() { return Deref(g_camPool); }

void* PoolSlot(Pool* p, int i)
{
    if (!p || i < 0 || i >= p->size || (p->flags[i] & 0x80)) return nullptr;
    return p->storage + (size_t)i * p->itemSize;
}

int PoolHandle(Pool* p, int i) { return (i << 8) | p->flags[i]; }

void* FromHandle(Pool* p, int handle)
{
    if (!p || handle <= 0) return nullptr;
    int i = handle >> 8;
    if (i >= p->size || p->flags[i] != (handle & 0xFF)) return nullptr;
    return p->storage + (size_t)i * p->itemSize;
}

bool Threads(std::vector<ScriptThread>& out)
{
    out.clear();
    if (!g_threads || !Readable(g_threads, sizeof(SysArrayPacked))) return false;
    uint8_t** data = (uint8_t**)(uintptr_t)g_threads->data;
    int count = g_threads->count;
    if (count <= 0 || count > 512 || !Readable(data, count * 4)) return false;
    for (int i = 0; i < count; ++i) {
        uint8_t* t = data[i];
        if (!Readable(t, kThreadOnMission + 1)) continue;
        uint32_t id = ReadAt<uint32_t>(t + kThreadId);
        if (!id) continue;                                   // an empty slot
        const char* name = (const char*)(t + kThreadName);
        if (!PrintableName(name)) continue;
        out.push_back({ std::string(name), id, ReadAt<int>(t + kThreadState), t[kThreadOnMission] != 0, t });
    }
    return true;
}

std::string MissionScript()
{
    std::vector<ScriptThread> v;
    if (!Threads(v)) return "";
    for (const ScriptThread& t : v) if (t.onMission && t.state != 2 && t.state != 3) return t.name;   // not aborted or halted
    return "";
}

uint32_t* Globals()
{
    if (!g_globals || !Readable(g_globals, 4)) return nullptr;
    uint32_t* g = *g_globals;
    return Readable(g, 4) ? g : nullptr;
}

uint32_t GlobalsCount()
{
    if (!g_globalsSize || !Readable(g_globalsSize, 4)) return 0;
    return *g_globalsSize;
}

// IV-SDK's CWeaponInfo: +0 type (= its own id), +0x86 clip size (u16), +0x94 reload time (ms).
bool WeaponInfoOk()
{
    if (!g_weaponInfo || !Readable(g_weaponInfo, 0x110 * kWeaponInfoCount)) return false;
    // Only weapons the game defines have their id written in; 6 and 8 don't exist.
    static const int kKnown[] = { 7, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18 };
    for (int id : kKnown)
        if (ReadAt<uint32_t>(g_weaponInfo + id * 0x110) != (uint32_t)id) return false;
    uint8_t* pistol = g_weaponInfo + 7 * 0x110;
    uint16_t clip = ReadAt<uint16_t>(pistol + 0x86);
    uint32_t reload = ReadAt<uint32_t>(pistol + 0x94);
    return clip > 0 && clip < 1000 && reload >= 100 && reload <= 20000;
}

uint8_t* WeaponInfo(int id)
{
    if (id < 0 || id >= kWeaponInfoCount || !WeaponInfoOk()) return nullptr;
    return g_weaponInfo + id * 0x110;
}

std::string Summary()
{
    std::string s;
    auto add = [&](const char* what, bool ok) { if (!s.empty()) s += ", "; s += what; s += ok ? " OK" : " missing"; };
    add("characters", PedPool() != nullptr);
    add("vehicles", VehiclePool() != nullptr);
    add("cameras", CamPool() != nullptr);
    std::vector<ScriptThread> t;
    add("scripts", Threads(t) && !t.empty());
    add("story variables", Globals() != nullptr);
    add("weapons", WeaponInfoOk());
    return s;
}

}
