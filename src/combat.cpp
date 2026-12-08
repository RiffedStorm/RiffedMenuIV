// Aimbot. Like the SA trainer's: while you aim, the camera turns onto the best target near the
// crosshair. IV has no native that turns the player's camera, so:
//
//  1. The view comes from the game camera's own matrix (camera pool, mem.h). Its position row is
//     found by comparing with GET_CAM_POS; the forward row is the one pointing at the player.
//  2. Calibration: the aiming camera keeps its heading and pitch in fields no native reaches. While
//     the player aims around, every float in the aiming camera object (and in objects it points to)
//     is compared with the heading/pitch of the view, in radians or degrees, either sign, with any
//     constant offset. A field that follows the view over a wide range of directions is it. The
//     result is saved (aimCalibration) so this happens once.
//  3. Aiming: the found fields are nudged by the angle between the view and the target.
#include "game.h"
#include "features.h"
#include "log.h"
#include "mem.h"
#include "scripthook.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <vector>

namespace Game::Combat {
namespace {

constexpr float kPi = 3.14159265f, kTwoPi = 6.2831853f, kDeg = 57.2957795f;

float Wrap(float a, float period) { a = fmodf(a, period); if (a > period * 0.5f) a -= period; if (a < -period * 0.5f) a += period; return a; }
float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
uintptr_t ExeBase() { static uintptr_t b = (uintptr_t)GetModuleHandleA(nullptr); return b; }

// ---------------------------------------------------------------------------------------------
// The view
// ---------------------------------------------------------------------------------------------
struct View { bool ok = false; float pos[3]{}, fwd[3]{}; float heading = 0, pitch = 0; };

int g_posOff = -1;       // offset of the matrix position row in the camera object
int g_fwdRow = -1;       // 0..2: which row (posOff - 0x30 + row*0x10) points forward

// The aiming camera's own matrix (same CCam layout: rows at +0x10, position row g_posOff). Falls back
// to the game camera's view if it doesn't look like a camera matrix.
View AimCamView(const View& game, uint8_t* cam)
{
    if (g_posOff < 0 || g_fwdRow < 0 || !cam) return game;
    const float* pos = (const float*)(cam + g_posOff);
    const float* f = (const float*)(cam + g_posOff - 0x30 + g_fwdRow * 0x10);
    float len = sqrtf(Dot(f, f));
    float d[3] = { pos[0] - game.pos[0], pos[1] - game.pos[1], pos[2] - game.pos[2] };
    float dist = sqrtf(Dot(d, d));
    bool ok = std::isfinite(len) && fabsf(len - 1.0f) < 0.05f && dist < 6.0f;
    static int logged = 0;
    DWORD now = GetTickCount();
    static DWORD lastLog = 0;
    if (logged < 6 && now - lastLog > 700) {
        ++logged; lastLog = now;
        Log("Aimbot: aiming camera %s: %.2f m from the game camera, forward %.1f degrees apart",
            ok ? "matrix used" : "matrix NOT usable", dist, acosf(std::clamp(Dot(f, game.fwd) / (len > 0 ? len : 1), -1.0f, 1.0f)) * kDeg);
    }
    if (!ok) return game;
    View v;
    memcpy(v.pos, pos, 12);
    for (int i = 0; i < 3; ++i) v.fwd[i] = f[i] / len;
    v.heading = atan2f(-v.fwd[0], v.fwd[1]);
    v.pitch = asinf(std::clamp(v.fwd[2], -1.0f, 1.0f));
    v.ok = true;
    return v;
}

uint8_t* CamObject(int handle)
{
    if (!handle) return nullptr;
    uint8_t* o = (uint8_t*)Mem::FromHandle(Mem::CamPool(), handle);
    Mem::Pool* p = Mem::CamPool();
    return (o && p && Mem::Readable(o, p->itemSize)) ? o : nullptr;
}

View ReadView(int me)
{
    View v;
    int cam = 0;
    NATIVE(void, GET_GAME_CAM, &cam);
    uint8_t* o = CamObject(cam);
    if (!o) return v;
    int size = std::min(Mem::CamPool()->itemSize, 0x400);
    float pos[3] = {};
    NATIVE(void, GET_CAM_POS, cam, &pos[0], &pos[1], &pos[2]);
    auto at = [&](int off) { return (float*)(o + off); };
    auto posMatches = [&](int off) {
        float* f = at(off);
        return fabsf(f[0] - pos[0]) < 0.05f && fabsf(f[1] - pos[1]) < 0.05f && fabsf(f[2] - pos[2]) < 0.05f;
    };
    if (g_posOff < 0 || g_posOff + 12 > size || !posMatches(g_posOff)) {
        g_posOff = -1;
        for (int off = 0x30; off + 12 <= size; off += 4) if (posMatches(off)) { g_posOff = off; break; }
        static int logged = 0;
        if (g_posOff >= 0 && logged++ < 3) Log("Aimbot: camera matrix position row at +0x%X", g_posOff);
        if (g_posOff < 0) return v;
        g_fwdRow = -1;
    }
    float me3[3] = {};
    NATIVE(void, GET_CHAR_COORDINATES, me, &me3[0], &me3[1], &me3[2]);
    float toMe[3] = { me3[0] - pos[0], me3[1] - pos[1], me3[2] - pos[2] };
    float len = sqrtf(Dot(toMe, toMe));
    if (g_fwdRow < 0 && len > 0.5f) {
        // The forward row is the unit row that points most at the player (behind whom the camera sits).
        float best = 0.3f;
        for (int r = 0; r < 3; ++r) {
            float* row = at(g_posOff - 0x30 + r * 0x10);
            float l = sqrtf(Dot(row, row));
            if (fabsf(l - 1.0f) > 0.05f) continue;
            float d = Dot(row, toMe) / len;
            if (d > best) { best = d; g_fwdRow = r; }
        }
        if (g_fwdRow >= 0) Log("Aimbot: camera forward is matrix row %d (%.2f towards the player)", g_fwdRow, best);
        else return v;
    }
    if (g_fwdRow < 0) return v;
    float* f = at(g_posOff - 0x30 + g_fwdRow * 0x10);
    memcpy(v.pos, pos, sizeof(pos));
    memcpy(v.fwd, f, sizeof(v.fwd));
    v.heading = atan2f(-f[0], f[1]);
    v.pitch = asinf(std::clamp(f[2], -1.0f, 1.0f));
    v.ok = true;
    return v;
}

// ---------------------------------------------------------------------------------------------
// Calibration
// ---------------------------------------------------------------------------------------------
// rel: bit 0 = negative, bit 1 = degrees.
struct Field { int16_t ptrOff; int16_t off; };   // ptrOff -1: in the camera object itself
struct Track { float d0 = 0; bool seeded = false; uint32_t hits = 0, misses = 0; uint64_t buckets = 0; };
struct CamType {
    std::vector<Field> fields;
    std::vector<Track> tracks;       // fields.size() * 8: [field][kind 0 heading / 1 pitch][rel 0..3]
    std::vector<int> cands[2];       // tracks worth a test, best first, per kind
    std::map<int, std::pair<int, int>> tests;   // track -> (moved the view, didn't)
    DWORD firstSeen = 0;
};
std::map<uint32_t, CamType> g_types;    // by vtable RVA
struct Found { bool ok = false; uint32_t vt = 0; Field f{}; int rel = 0; };
Found g_head, g_pitch;
int  g_state = kCalNone;
int  g_progress = 0;
bool g_loaded = false;
DWORD g_searchSince = 0;
float g_lastHeading = 0, g_lastPitch = 0;
// The test of one field: nudge it, then see whether the view turned by as much.
struct Probe { bool active = false; int track = -1, kind = 0, frames = 0; float amount = 0, ref0 = 0, best = 0, wrote = 0; };
Probe g_probe;
int  g_still = 0;                // aiming frames in a row without the view moving
int  g_probeSign = 1;
DWORD g_headAt = 0;              // when the heading field was found
float RelScale(int rel) { return (rel & 1 ? -1.0f : 1.0f) * (rel & 2 ? kDeg : 1.0f); }

float* FieldPtr(uint8_t* cam, const Field& f)
{
    uint8_t* base = cam;
    if (f.ptrOff >= 0) {
        base = *(uint8_t**)(cam + f.ptrOff);
        if (!Mem::Readable(base, f.off + 4)) return nullptr;
    }
    return (float*)(base + f.off);
}

bool InExe(uintptr_t p) { return p >= ExeBase() && p < ExeBase() + 0x2000000; }

void Enumerate(CamType& t, uint8_t* cam, int size)
{
    t.fields.clear();
    for (int off = 0x10; off + 4 <= size && off < 0x600; off += 4) t.fields.push_back({ -1, (int16_t)off });
    std::set<uintptr_t> seen;
    for (int off = 0x4; off + 4 <= size && off < 0x300; off += 4) {
        uintptr_t p = *(uintptr_t*)(cam + off);
        if (p < 0x10000 || (p & 3) || InExe(p) || p == (uintptr_t)cam || !seen.insert(p).second) continue;
        if (!Mem::Readable((void*)p, 0x100)) continue;
        for (int f = 0; f < 0x100; f += 4) t.fields.push_back({ (int16_t)off, (int16_t)f });
    }
    t.tracks.assign(t.fields.size() * 8, Track{});
}

int Popcount(uint64_t v) { int n = 0; while (v) { v &= v - 1; ++n; } return n; }

void SaveCalibration()
{
    snprintf(g_toggles.aimCal, sizeof(g_toggles.aimCal), "%X|%d,%d,%d|%d,%d,%d", g_head.vt, g_head.f.ptrOff, g_head.f.off, g_head.rel,
             g_pitch.ok ? g_pitch.f.ptrOff : -9, g_pitch.f.off, g_pitch.rel);
    Log("Aimbot: calibration saved (%s)", g_toggles.aimCal);
}

void LoadCalibration()
{
    g_loaded = true;
    unsigned vt = 0; int hp, ho, hr, pp, po, pr;
    // Built in: the Complete Edition's aiming camera (CCamAimWeapon, vtable +A9B4A8). AimFree
    // (0xA23BE0) adds the mouse to heading +0x21C and pitch +0x218 (radians, world, same convention as
    // ours) and builds the aim direction from them every frame (0x8D4E60). +0x304/+0x308, found by the
    // nudge test, only steer the zoom-in blend - the lock was lost once fully aimed.
    const char* kBuiltIn = "A9B4A8|-1,540,0|-1,536,0";
    const char* cal = g_toggles.aimCal[0] ? g_toggles.aimCal : kBuiltIn;
    if (sscanf(cal, "%X|%d,%d,%d|%d,%d,%d", &vt, &hp, &ho, &hr, &pp, &po, &pr) != 7 || !vt) return;
    if (vt == 0xA9B4A8 && cal != kBuiltIn) {      // an older saved setup for this camera: the built-in one is right
        g_toggles.aimCal[0] = 0;
        cal = kBuiltIn;
        sscanf(cal, "%X|%d,%d,%d|%d,%d,%d", &vt, &hp, &ho, &hr, &pp, &po, &pr);
    }
    if (!g_toggles.aimCal[0]) {
        g_head = { true, vt, { (int16_t)hp, (int16_t)ho }, hr };
        g_pitch = { true, vt, { (int16_t)pp, (int16_t)po }, pr };
        g_state = kCalReady;
        Log("Aimbot: using the built-in camera fields (%s)", cal);
        return;
    }
    g_head = { true, vt, { (int16_t)hp, (int16_t)ho }, hr };
    if (pp != -9) g_pitch = { true, vt, { (int16_t)pp, (int16_t)po }, pr };
    g_state = kCalReady;
    if (!g_pitch.ok) { g_state = kCalSearching; g_progress = 80; Log("Aimbot: saved calibration has no pitch - looking for it while you aim"); }
    Log("Aimbot: using the saved calibration (%s)", g_toggles.aimCal);
}

// One frame of searching. cam: the aiming camera object, size: its pool slot size.
//  - While the view moves: every field's value is compared with the view's angles. Fields that kept
//    up over a few directions become candidates.
//  - While the view holds still: the best candidate is nudged by 1.7 degrees (alternately left and
//    right) and the next frames show whether the view turned by as much. Three good answers = found.
void Calibrate(const View& v, uint8_t* cam, int size)
{
    uint32_t vt = (uint32_t)(*(uintptr_t*)cam - ExeBase());
    if (vt >= 0x2000000) return;
    CamType& t = g_types[vt];
    DWORD now = GetTickCount();
    if (!t.firstSeen) { t.firstSeen = now; Log("Aimbot: aiming camera type +%X (slot %d bytes)", vt, size); }
    if (t.fields.empty()) Enumerate(t, cam, size);

    float dh = Wrap(v.heading - g_lastHeading, kTwoPi), dp = v.pitch - g_lastPitch;
    bool headMoving = fabsf(dh) > 0.002f, pitchMoving = fabsf(dp) > 0.002f;
    g_lastHeading = v.heading; g_lastPitch = v.pitch;
    g_still = (headMoving || pitchMoving) ? 0 : g_still + 1;

    // A test running: watch the view for three frames.
    if (g_probe.active) {
        float d = g_probe.kind == 0 ? Wrap(v.heading - g_probe.ref0, kTwoPi) : v.pitch - g_probe.ref0;
        if (fabsf(d) > fabsf(g_probe.best)) g_probe.best = d;
        if (++g_probe.frames < 3) return;
        g_probe.active = false;
        g_still = -3;                                 // let it settle before the next one
        float r = g_probe.best / g_probe.amount;
        if (fabsf(g_probe.best) > 3.0f * fabsf(g_probe.amount)) {     // the player turned meanwhile: doesn't count
            if (float* p = FieldPtr(cam, t.fields[g_probe.track / 8])) *p -= g_probe.wrote;
            return;
        }
        bool moved = r > 0.4f && r < 1.6f;
        // Not the angle: take the nudge back, in case the field meant something else.
        if (!moved) if (float* p = FieldPtr(cam, t.fields[g_probe.track / 8])) *p -= g_probe.wrote;
        auto& tally = t.tests[g_probe.track];
        (moved ? tally.first : tally.second)++;
        const Field& f = t.fields[g_probe.track / 8];
        Log("Aimbot: test %s field ptr %d +0x%X rel %d: view moved %.0f%% of the nudge", g_probe.kind ? "pitch" : "heading", f.ptrOff, f.off, g_probe.track % 4, r * 100.0f);
        if (tally.first >= 3) {
            Found found{ true, vt, f, g_probe.track % 4 };
            if (g_probe.kind == 0 && !g_head.ok) { g_head = found; Log("Aimbot: heading field found"); }
            if (g_probe.kind == 1 && !g_pitch.ok) { g_pitch = found; Log("Aimbot: pitch field found"); }
        }
        return;
    }

    // Passive matching while the view moves.
    if (headMoving || pitchMoving) {
        int hb = std::clamp((int)((v.heading + kPi) / kTwoPi * 36.0f), 0, 35);
        int pb = std::clamp((int)((v.pitch + 0.8f) / 1.6f * 16.0f), 0, 15);
        std::vector<std::pair<float, int>> best[2];
        uint32_t topHits = 0;
        for (size_t i = 0; i < t.fields.size(); ++i) {
            float* p = FieldPtr(cam, t.fields[i]);
            if (!p) continue;
            float val = *p;
            if (!std::isfinite(val) || fabsf(val) > 1000.0f) continue;
            for (int kind = 0; kind < 2; ++kind) {
                if (kind == 0 ? !headMoving : !pitchMoving) continue;
                float ref = kind == 0 ? v.heading : v.pitch;
                for (int rel = 0; rel < 4; ++rel) {
                    float k = RelScale(rel), period = kTwoPi * fabsf(k);
                    float d = Wrap(val - k * ref, period);
                    int idx = (int)i * 8 + kind * 4 + rel;
                    Track& tr = t.tracks[idx];
                    if (!tr.seeded) { tr.d0 = d; tr.seeded = true; continue; }
                    if (fabsf(Wrap(d - tr.d0, period)) < 0.03f * fabsf(k)) { ++tr.hits; tr.buckets |= 1ull << (kind == 0 ? hb : pb); }
                    else if (++tr.misses > 20 && tr.misses > tr.hits) tr = Track{ d, true };
                    int dirs = Popcount(tr.buckets);
                    if (kind == 0 && tr.misses * 10 <= tr.hits) topHits = std::max(topHits, std::min<uint32_t>(tr.hits, 20) * std::min(dirs, 3) / 3);
                    if (tr.hits >= 20 && tr.misses * 10 <= tr.hits && dirs >= (kind == 0 ? 3 : 2)) {
                        auto tl = t.tests.find(idx);
                        if (tl != t.tests.end() && tl->second.second >= 2) continue;   // failed its tests
                        best[kind].push_back({ tr.hits * (float)dirs * (t.fields[i].ptrOff < 0 ? 1.5f : 1.0f), idx });
                    }
                }
            }
        }
        for (int kind = 0; kind < 2; ++kind) {
            if (best[kind].empty()) continue;
            std::sort(best[kind].rbegin(), best[kind].rend());
            t.cands[kind].clear();
            for (size_t j = 0; j < best[kind].size() && j < 8; ++j) t.cands[kind].push_back(best[kind][j].second);
        }
        g_progress = std::max(g_progress, t.cands[0].empty() ? (int)topHits * 45 / 20 : 50);
    }

    // Holding still with candidates: test the best untested one. For pitch, the fields next to the
    // heading field come first (cameras keep the two angles together).
    int kind = !g_head.ok ? 0 : (!g_pitch.ok ? 1 : -1);
    if (kind >= 0 && g_still >= 3) {
        std::vector<int> order;
        if (kind == 1 && g_head.vt == vt && g_head.f.ptrOff < 0)
            for (int d = 4; d <= 0x20; d += 4)
                for (int sgn = -1; sgn <= 1; sgn += 2) {
                    int off = g_head.f.off + sgn * d, i = (off - 0x10) / 4;
                    if (off < 0x10 || i >= (int)t.fields.size() || t.fields[i].ptrOff != -1 || t.fields[i].off != off) continue;
                    for (int rel = 0; rel < 4; ++rel) order.push_back(i * 8 + 4 + rel);
                }
        order.insert(order.end(), t.cands[kind].begin(), t.cands[kind].end());
        for (int idx : order) {
            auto& tally = t.tests[idx];
            if (tally.second >= 2 || tally.first >= 3) continue;
            float* p = FieldPtr(cam, t.fields[idx / 8]);
            if (!p || !std::isfinite(*p) || fabsf(*p) > 1000.0f) continue;
            g_probe = Probe{ true, idx, kind, 0, 0.03f * g_probeSign, kind == 0 ? v.heading : v.pitch, 0 };
            g_probeSign = -g_probeSign;
            g_probe.wrote = RelScale(idx % 4) * g_probe.amount;
            *p += g_probe.wrote;
            break;
        }
    }

    if (g_head.ok && !g_headAt) g_headAt = now;
    if (g_head.ok) g_progress = std::max(g_progress, g_pitch.ok ? 100 : 80);
    else if (!t.cands[0].empty()) {
        int done = 0;
        for (int idx : t.cands[0]) done = std::max(done, t.tests[idx].first);
        g_progress = std::max(g_progress, 50 + done * 10);
    }
    // Heading is enough to aim sideways; pitch gets 15 more seconds of aiming to show up.
    if (g_head.ok && (g_pitch.ok || now - g_headAt > 30000)) {
        g_state = kCalReady;
        g_progress = 100;
        SaveCalibration();
    }
    // Two minutes without a match: report the closest fields for the next build.
    static bool reported = false;
    if (!reported && !g_head.ok && now - g_searchSince > 120000) {
        reported = true;
        Log("Aimbot: no heading field after 2 minutes. Closest:");
        std::vector<std::pair<uint32_t, int>> top;
        for (size_t i = 0; i < t.tracks.size(); ++i) if (t.tracks[i].hits > 20) top.push_back({ t.tracks[i].hits, (int)i });
        std::sort(top.rbegin(), top.rend());
        for (size_t j = 0; j < top.size() && j < 12; ++j) {
            int i = top[j].second; const Track& tr = t.tracks[i]; const Field& f = t.fields[i / 8];
            auto tl = t.tests.count(i) ? t.tests[i] : std::pair<int, int>{ 0, 0 };
            Log("  ptr %d +0x%X kind %d rel %d: hits %u misses %u directions %d tests %d/%d", f.ptrOff, f.off, (i / 4) % 2, i % 4, tr.hits, tr.misses, Popcount(tr.buckets), tl.first, tl.second);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Targets
// ---------------------------------------------------------------------------------------------
struct Target { int ped; float x, y, z, dist, angle; };
std::set<int> g_enemyBlips, g_friendBlips;
DWORD g_blipsAt = 0;
std::map<int, DWORD> g_attackers;
std::map<int, std::pair<DWORD, bool>> g_seen;   // visibility cache
int g_locked = 0;

bool IsGunId(int id) { return (id >= 7 && id <= 18) || (id >= 21 && id <= 35); }

void RefreshBlips()
{
    DWORD now = GetTickCount();
    if (now - g_blipsAt < 500) return;
    g_blipsAt = now;
    std::vector<BlipInfo> blips;
    ScanBlips(blips);
    g_enemyBlips.clear(); g_friendBlips.clear();
    for (const BlipInfo& b : blips) {
        int ped = b.type == kBlipChar ? b.entity : 0;
        if (b.type == kBlipCar && b.entity && NATIVE(bool, DOES_VEHICLE_EXIST, b.entity)) NATIVE(void, GET_DRIVER_OF_CAR, b.entity, &ped);
        if (!ped) continue;
        if (FriendlyBlipColour(b.colour)) g_friendBlips.insert(ped);
        else if (b.colour != 5) g_enemyBlips.insert(ped);
    }
}

bool Allowed(int me, int ped)
{
    if (g_friendBlips.count(ped) || IsBodyguard(ped)) return false;
    int g = 0;
    NATIVE(void, GET_PLAYER_GROUP, PlayerIndex(), &g);
    if (g && NATIVE(bool, IS_GROUP_MEMBER, ped, g)) return false;
    DWORD now = GetTickCount();
    if (NATIVE(bool, HAS_CHAR_BEEN_DAMAGED_BY_CHAR, me, ped, false)) g_attackers[ped] = now;
    bool attacker = g_attackers.count(ped) && now - g_attackers[ped] < 30000;
    if (g_enemyBlips.count(ped) || attacker) return g_toggles.aimEnemies;
    unsigned type = 0;
    NATIVE(void, GET_PED_TYPE, ped, &type);
    if (type == 6) return g_toggles.aimCops;
    return g_toggles.aimOthers;
}

bool Visible(int me, int ped)
{
    DWORD now = GetTickCount();
    auto it = g_seen.find(ped);
    if (it != g_seen.end() && now - it->second.first < 150) return it->second.second;
    // The player's own "spotted" list isn't always kept up, so it also counts when they can see us.
    bool vis = NATIVE(bool, HAS_CHAR_SPOTTED_CHAR, me, ped) || NATIVE(bool, HAS_CHAR_SPOTTED_CHAR, ped, me);
    g_seen[ped] = { now, vis };
    return vis;
}

// The point to aim at: the head or chest bone, or a guess from the body position.
void AimPoint(int ped, float* out)
{
    float c[3] = {};
    NATIVE(void, GET_CHAR_COORDINATES, ped, &c[0], &c[1], &c[2]);
    float b[4] = {};
    NATIVE(void, GET_PED_BONE_POSITION, ped, g_toggles.aimBone == 0 ? 1205u : 1203u, 0.0f, 0.0f, 0.0f, b);
    float dx = b[0] - c[0], dy = b[1] - c[1], dz = b[2] - c[2];
    static int bonePath = -1;
    bool boneOk = dx * dx + dy * dy + dz * dz < 2.0f && (b[0] != 0 || b[1] != 0);
    if (bonePath != (int)boneOk) { bonePath = boneOk; Log("Aimbot: aiming at %s", boneOk ? "the bone position" : "a point above the body (no bone position)"); }
    if (boneOk) { memcpy(out, b, 12); return; }
    memcpy(out, c, 12);
    out[2] += g_toggles.aimBone == 0 ? 0.6f : 0.2f;
}

// Every aiming camera object gets steered, each from its own matrix: during the zoom-in the game blends
// two of them, and steering only GET_GAME_CAM_CHILD's lost the lock once the blend ended.
// Per camera: field = RelScale * view angle + offset, the offset measured on frames we didn't write.
struct Steering { float offset[2] = {}; bool ok[2] = {}; uint32_t wrote = 0; };
std::map<uint8_t*, Steering> g_steer;
uint32_t g_frame = 0;

void MeasureOffsets(Steering& st, const View& v, uint8_t* cam)
{
    const Found* fs[2] = { &g_head, &g_pitch };
    for (int i = 0; i < 2; ++i) {
        st.ok[i] = false;
        if (!fs[i]->ok) continue;
        float* p = FieldPtr(cam, fs[i]->f);
        if (!p) continue;
        float k = RelScale(fs[i]->rel);
        st.offset[i] = i == 0 ? Wrap(*p - k * v.heading, kTwoPi * fabsf(k)) : *p - k * v.pitch;
        st.ok[i] = true;
    }
}

// Turns one camera towards a world point (the reticle is the screen centre). Returns the wanted angles (for the log).
// The built-in fields (+0x21C heading, +0x218 pitch) are this frame's turn: AimFree adds the mouse to
// them, turns the aim by them and they read 0 again by the next script tick. So they get a turn, not
// an angle - like extra mouse movement. How far the view turns per unit written (and which way) is
// measured as it goes: gain = view change on the next frame / what we wrote.
struct TurnAxis { float gain = 1.0f; float wrote = 0; float lastView = 0; bool pending = false; };
TurnAxis g_turn[2];

bool IsTurnField(const Field& f) { return f.ptrOff < 0 && (f.off == 0x21C || f.off == 0x218); }

void SteerTurn(uint8_t* cam, const float* want, const float* view, float rate)
{
    const Found* fs[2] = { &g_head, &g_pitch };
    for (int i = 0; i < 2; ++i) {
        if (!fs[i]->ok) continue;
        float* p = FieldPtr(cam, fs[i]->f);
        if (!p) continue;
        TurnAxis& ax = g_turn[i];
        if (ax.pending && fabsf(ax.wrote) > 0.004f) {
            float moved = i == 0 ? Wrap(view[i] - ax.lastView, kTwoPi) : view[i] - ax.lastView;
            float sample = std::clamp(moved / ax.wrote, -60.0f, 60.0f);
            ax.gain += (sample - ax.gain) * 0.1f;
            if (fabsf(ax.gain) < 0.05f) ax.gain = ax.gain < 0 ? -0.05f : 0.05f;
        }
        float err = i == 0 ? Wrap(want[i] - view[i], kTwoPi) : want[i] - view[i];
        float w = err * rate / ax.gain;
        w = std::clamp(w, -0.3f, 0.3f);
        *p += w;
        ax.wrote = w;
        ax.lastView = view[i];
        ax.pending = true;
    }
}

void SteerCam(uint8_t* cam, const View& camView, const float* pt, float rate, float* outWant)
{
    if (g_head.ok && IsTurnField(g_head.f)) {
        float dx = pt[0] - camView.pos[0], dy = pt[1] - camView.pos[1], dz = pt[2] - camView.pos[2];
        float want[2] = { atan2f(-dx, dy), atan2f(dz, sqrtf(dx * dx + dy * dy)) };
        float view[2] = { camView.heading, camView.pitch };
        SteerTurn(cam, want, view, rate);
        if (outWant) { outWant[0] = want[0]; outWant[1] = want[1]; }
        return;
    }
    Steering& st = g_steer[cam];
    if (g_frame - st.wrote > 2) MeasureOffsets(st, camView, cam);
    float dx = pt[0] - camView.pos[0], dy = pt[1] - camView.pos[1], dz = pt[2] - camView.pos[2];
    float want[2] = { atan2f(-dx, dy), atan2f(dz, sqrtf(dx * dx + dy * dy)) };
    float view[2] = { camView.heading, camView.pitch };
    const Found* fs[2] = { &g_head, &g_pitch };
    for (int i = 0; i < 2; ++i) {
        if (!fs[i]->ok || !st.ok[i]) continue;
        float* p = FieldPtr(cam, fs[i]->f);
        if (!p) continue;
        float k = RelScale(fs[i]->rel);
        // Error left once the view settled feeds the offset, so it closes in over time.
        float err = i == 0 ? Wrap(want[i] - view[i], kTwoPi) : want[i] - view[i];
        if (fabsf(err) < 0.25f) st.offset[i] += k * err * 0.15f;
        float d = k * want[i] + st.offset[i] - *p;
        if (i == 0) d = Wrap(d, kTwoPi * fabsf(k));
        *p += d * rate;
    }
    st.wrote = g_frame;
    if (outWant) { outWant[0] = want[0]; outWant[1] = want[1]; }
}

// All aiming camera objects in the pool (same vtable as the calibrated one).
void AimCams(std::vector<uint8_t*>& out)
{
    out.clear();
    Mem::Pool* cp = Mem::CamPool();
    if (!cp) return;
    for (int i = 0; i < cp->size; ++i) {
        uint8_t* o = (uint8_t*)Mem::PoolSlot(cp, i);
        if (o && Mem::Readable(o, 0x400) && *(uintptr_t*)o - ExeBase() == g_head.vt) out.push_back(o);
    }
}

void Aim(int me, const View& v, uint8_t* cam)
{
    ++g_frame;
    RefreshBlips();
    Mem::Pool* pool = Mem::PedPool();
    if (!pool) return;
    float cosFov = cosf(std::clamp(g_toggles.aimFov, 1.0f, 90.0f) / kDeg);
    Target best{};
    int seen = 0, notAllowed = 0, hidden = 0;   // why nobody was picked, for the log
    float bestScore = 1e9f;
    bool lockedOk = false;
    for (int i = 0; i < pool->size; ++i) {
        if (!Mem::PoolSlot(pool, i)) continue;
        int ped = Mem::PoolHandle(pool, i);
        if (ped == me || !NATIVE(bool, DOES_CHAR_EXIST, ped) || NATIVE(bool, IS_CHAR_DEAD, ped) || NATIVE(bool, IS_CHAR_INJURED, ped)) continue;
        // Rough check on the body position first (cheap), then the exact aim point.
        float body[3] = {};
        NATIVE(void, GET_CHAR_COORDINATES, ped, &body[0], &body[1], &body[2]);
        float bd[3] = { body[0] - v.pos[0], body[1] - v.pos[1], body[2] - v.pos[2] };
        float bdist = sqrtf(Dot(bd, bd));
        if (bdist < 1.0f || bdist > g_toggles.aimDist + 2.0f || Dot(bd, v.fwd) / bdist < cosFov - 0.05f) continue;
        ++seen;
        if (!Allowed(me, ped)) { ++notAllowed; continue; }
        float p[3];
        AimPoint(ped, p);
        float d[3] = { p[0] - v.pos[0], p[1] - v.pos[1], p[2] - v.pos[2] };
        float dist = sqrtf(Dot(d, d));
        if (dist < 1.0f || dist > g_toggles.aimDist) continue;
        float c = Dot(d, v.fwd) / dist;
        if (c < cosFov) continue;
        if (g_toggles.aimVisible && !Visible(me, ped)) { ++hidden; continue; }
        float score = acosf(std::clamp(c, -1.0f, 1.0f));
        if (ped == g_locked) { best = { ped, p[0], p[1], p[2], dist, score }; lockedOk = true; break; }
        if (score < bestScore) { bestScore = score; best = { ped, p[0], p[1], p[2], dist, score }; }
    }
    if (!best.ped) {
        g_locked = 0;
        g_turn[0].pending = g_turn[1].pending = false;
        static DWORD lastWhy = 0;
        DWORD now = GetTickCount();
        if (seen && now - lastWhy > 5000) {
            lastWhy = now;
            Log("Aimbot: %d people near the crosshair, none picked (%d not in the chosen groups, %d not visible)", seen, notAllowed, hidden);
        }
        return;
    }
    if (!lockedOk && g_locked != best.ped) g_locked = best.ped;

    float k = 1.0f - std::clamp(g_toggles.aimSmooth, 0.0f, 0.95f);
    float pt[3] = { best.x, best.y, best.z };
    float want[2] = {};
    float* fh = FieldPtr(cam, g_head.f);
    float beforeH = fh ? *fh : 0;
    SteerCam(cam, v, pt, k, want);
    std::vector<uint8_t*> cams;
    AimCams(cams);
    for (uint8_t* o : cams) if (o != cam) SteerCam(o, AimCamView(v, o), pt, k, nullptr);
    float wantH = want[0], wantP = want[1];

    // One sample a second while locked on: what we want, what the view shows, what the fields hold.
    static DWORD lastSample = 0;
    DWORD nowMs = GetTickCount();
    if (nowMs - lastSample > 1000) {
        lastSample = nowMs;
        Log("Aimbot sample: target %d at %.1f m; want h %.2f p %.2f, view h %.2f p %.2f; field h %.3f->%.3f; turn gain h %.2f p %.2f",
            best.ped, best.dist, wantH * kDeg, wantP * kDeg, v.heading * kDeg, v.pitch * kDeg, beforeH, fh ? *fh : 0, g_turn[0].gain, g_turn[1].gain);
    }

    // How far off the view still is: logged now and then while testing.
    static float err = 0; static int n = 0;
    err += fabsf(Wrap(wantH - v.heading, kTwoPi)) + (g_pitch.ok ? fabsf(wantP - v.pitch) : 0.0f);
    if (++n == 120) { Log("Aimbot: average aim error %.1f degrees (pitch %s)", err / n * kDeg, g_pitch.ok ? "steered" : "not found"); n = 0; err = 0; }
}

} // namespace

int CalibrationState() { return g_state; }
int CalibrationProgress() { return g_progress; }

void ResetCalibration()
{
    g_head = Found{}; g_pitch = Found{};
    g_types.clear();
    g_probe = Probe{};
    g_still = 0;
    g_headAt = 0;
    g_toggles.aimCal[0] = 0;
    g_state = kCalNone;
    g_progress = 0;
    Log("Aimbot: calibration cleared");
}

void Tick()
{
    if (!g_loaded) LoadCalibration();
    if (!g_toggles.aimbot) return;
    int me = PlayerPed();
    if (!me || PlayerVehicle() || !Mem::CamPool() || !Mem::PedPool()) return;
    if (g_state == kCalNone) { g_state = kCalSearching; g_searchSince = GetTickCount(); Log("Aimbot: looking for the camera's angles - aim around for a few seconds"); }

    int weapon = 0;
    NATIVE(void, GET_CURRENT_CHAR_WEAPON, me, &weapon);
    bool aiming = GameFocused() && IsGunId(weapon) && (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
    if (!aiming) { g_locked = 0; g_turn[0].pending = g_turn[1].pending = false; return; }

    View v = ReadView(me);
    int child = 0;
    NATIVE(void, GET_GAME_CAM_CHILD, &child);
    uint8_t* cam = CamObject(child);
    static int reports = 0;
    if (reports < 2 && (!v.ok || !cam)) {
        ++reports;
        int game = 0;
        NATIVE(void, GET_GAME_CAM, &game);
        Mem::Pool* cp = Mem::CamPool();
        Log("Aimbot: aiming but %s (game cam %d, child %d, cam pool %d slots of %d bytes, matrix +0x%X row %d)",
            !v.ok ? "no camera view" : "no aiming camera object", game, child, cp ? cp->size : 0, cp ? cp->itemSize : 0, g_posOff, g_fwdRow);
    }
    if (!v.ok || !cam) return;
    // Aim from the aiming camera itself: once fully aimed it sits over the shoulder, away from the
    // game camera's position, and the same angle from another spot points elsewhere (the lock was
    // only right during the zoom-in).
    View av = AimCamView(v, cam);

    if (g_state == kCalSearching) { Calibrate(v, cam, std::min(Mem::CamPool()->itemSize, 0x800)); return; }
    if (g_state != kCalReady) return;
    uint32_t vt = (uint32_t)(*(uintptr_t*)cam - ExeBase());
    if (vt != g_head.vt) {
        static uint32_t warned = 0;
        if (warned != vt) { warned = vt; Log("Aimbot: aiming camera +%X isn't the calibrated one (+%X), not aiming", vt, g_head.vt); }
        return;
    }
    Aim(me, av, cam);
}

}
