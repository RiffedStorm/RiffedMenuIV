// ESP: corner boxes, health bars, distance and snap lines over the characters around the player,
// through walls. The script thread collects the people (ped pool) and the camera; the render thread
// projects their head and feet onto the screen with the camera's position, direction and field of
// view (the camera has no roll except when drunk, so "up" is taken from the world).
#include "game.h"
#include "features.h"
#include "log.h"
#include "mem.h"
#include "scripthook.h"
#include "theme.h"
#include "imgui.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <vector>

namespace Game::Esp {
namespace {

enum Kind { kEnemy, kCop, kOther, kFriend };

struct Person {
    float head[3], feet[3];
    float dist;
    float health;          // 0..1
    Kind  kind;
    bool  visible;
};

struct Frame {
    bool  ok = false;
    DWORD at = 0;           // when collected: stale frames (paused, loading) aren't drawn
    float pos[3]{}, fwd[3]{}, fov = 0;
    std::vector<Person> people;
};

SRWLOCK g_lock = SRWLOCK_INIT;
Frame   g_frame;            // read by Draw (render thread)

// Script thread only.
std::set<int> g_enemyBlips, g_friendBlips, g_enemyCars;
std::map<int, DWORD> g_attackers;
std::map<int, int> g_maxHealth;                       // first health seen per ped = its full health
std::map<int, std::pair<DWORD, bool>> g_seen;         // visibility cache

void RefreshBlips()
{
    static DWORD at = 0;
    DWORD now = GetTickCount();
    if (now - at < 500) return;
    at = now;
    std::vector<BlipInfo> blips;
    ScanBlips(blips);
    g_enemyBlips.clear(); g_friendBlips.clear(); g_enemyCars.clear();
    for (const BlipInfo& b : blips) {
        int ped = b.type == kBlipChar ? b.entity : 0;
        if (b.type == kBlipCar && b.entity && NATIVE(bool, DOES_VEHICLE_EXIST, b.entity)) {
            NATIVE(void, GET_DRIVER_OF_CAR, b.entity, &ped);
            if (!FriendlyBlipColour(b.colour) && b.colour != 5) g_enemyCars.insert(b.entity);
        }
        if (!ped) continue;
        if (FriendlyBlipColour(b.colour)) g_friendBlips.insert(ped);
        else if (b.colour != 5) g_enemyBlips.insert(ped);
    }
}

Kind Classify(int me, int ped, int group, bool inCar)
{
    if (g_friendBlips.count(ped) || IsBodyguard(ped) || (group && NATIVE(bool, IS_GROUP_MEMBER, ped, group))) return kFriend;
    DWORD now = GetTickCount();
    if (NATIVE(bool, HAS_CHAR_BEEN_DAMAGED_BY_CHAR, me, ped, false)) g_attackers[ped] = now;
    auto a = g_attackers.find(ped);
    int car = 0;
    if (inCar && !g_enemyCars.empty()) NATIVE(void, GET_CAR_CHAR_IS_USING, ped, &car);
    if (g_enemyBlips.count(ped) || (a != g_attackers.end() && now - a->second < 30000) || (car && g_enemyCars.count(car))) return kEnemy;
    unsigned type = 0;
    NATIVE(void, GET_PED_TYPE, ped, &type);
    return type == 6 ? kCop : kOther;
}

bool Wanted(Kind k)
{
    switch (k) {
    case kEnemy:  return g_toggles.espEnemies;
    case kCop:    return g_toggles.espCops;
    case kOther:  return g_toggles.espOthers;
    case kFriend: return g_toggles.espFriends;
    }
    return false;
}

bool Visible(int me, int ped)
{
    DWORD now = GetTickCount();
    auto it = g_seen.find(ped);
    if (it != g_seen.end() && now - it->second.first < 200) return it->second.second;
    bool vis = NATIVE(bool, HAS_CHAR_SPOTTED_CHAR, me, ped) || NATIVE(bool, HAS_CHAR_SPOTTED_CHAR, ped, me) ||
               (NATIVE(bool, IS_CHAR_IN_ANY_CAR, ped) && NATIVE(bool, IS_CHAR_ON_SCREEN, ped));
    g_seen[ped] = { now, vis };
    return vis;
}

ImU32 KindColour(Kind k, float alpha)
{
    int a = (int)(255 * alpha);
    switch (k) {
    case kEnemy:  return IM_COL32(255, 70, 70, a);
    case kCop:    return IM_COL32(80, 150, 255, a);
    case kFriend: return IM_COL32(90, 230, 120, a);
    default:      return IM_COL32(235, 235, 235, a);
    }
}

} // namespace

void Tick()
{
    Frame f;
    int me = g_toggles.esp ? PlayerPed() : 0;
    Mem::Pool* pool = Mem::PedPool();
    if (me && pool && Combat::GameView(f.pos, f.fwd, &f.fov)) {
        f.ok = true;
        f.at = GetTickCount();
        RefreshBlips();
        int group = 0;
        NATIVE(void, GET_PLAYER_GROUP, PlayerIndex(), &group);
        float range = std::clamp(g_toggles.espRange, 10.0f, 500.0f);
        for (int i = 0; i < pool->size; ++i) {
            if (!Mem::PoolSlot(pool, i)) continue;
            int ped = Mem::PoolHandle(pool, i);
            if (ped == me || !NATIVE(bool, DOES_CHAR_EXIST, ped) || NATIVE(bool, IS_CHAR_DEAD, ped)) continue;
            float c[3] = {};
            bool inCar = CharPosition(ped, c);
            float d[3] = { c[0] - f.pos[0], c[1] - f.pos[1], c[2] - f.pos[2] };
            float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (dist > range || dist < 0.5f) continue;
            if (d[0] * f.fwd[0] + d[1] * f.fwd[1] + d[2] * f.fwd[2] < 0) continue;     // behind the camera
            Kind k = Classify(me, ped, group, inCar);
            if (!Wanted(k)) continue;
            Person p{};
            float h[4] = {};
            NATIVE(void, GET_PED_BONE_POSITION, ped, 1205u, 0.0f, 0.0f, 0.0f, h);
            float hd = (h[0] - c[0]) * (h[0] - c[0]) + (h[1] - c[1]) * (h[1] - c[1]) + (h[2] - c[2]) * (h[2] - c[2]);
            bool headOk = hd < (inCar ? 36.0f : 4.0f) && (h[0] != 0 || h[1] != 0);
            if (!headOk) { h[0] = c[0]; h[1] = c[1]; h[2] = c[2] + (inCar ? 0.5f : 0.7f); }
            p.head[0] = h[0]; p.head[1] = h[1]; p.head[2] = h[2] + 0.18f;
            if (inCar) {        // seated: a shorter box from the head down to the seat
                p.feet[0] = h[0]; p.feet[1] = h[1]; p.feet[2] = h[2] - 0.75f;
            } else {
                p.feet[0] = c[0]; p.feet[1] = c[1]; p.feet[2] = c[2] - 1.0f;
            }
            // A lying character: the head is about as low as the body.
            if (p.head[2] - p.feet[2] < 0.6f) p.head[2] = p.feet[2] + 0.6f;
            unsigned hp = 0;
            NATIVE(void, GET_CHAR_HEALTH, ped, &hp);
            int& mx = g_maxHealth[ped];
            if ((int)hp > mx) mx = (int)hp;
            p.health = mx > 0 ? std::clamp((float)hp / mx, 0.0f, 1.0f) : 0.0f;
            p.dist = dist;
            p.kind = k;
            p.visible = dist > 120.0f ? false : Visible(me, ped);
            f.people.push_back(p);
        }
        // Nearest drawn last (on top).
        std::sort(f.people.begin(), f.people.end(), [](const Person& a, const Person& b) { return a.dist > b.dist; });
        if (g_maxHealth.size() > 512) g_maxHealth.clear();
        if (g_seen.size() > 512) g_seen.clear();
        if (g_attackers.size() > 256) g_attackers.clear();
    }
    AcquireSRWLockExclusive(&g_lock);
    g_frame = std::move(f);
    ReleaseSRWLockExclusive(&g_lock);
}

void Draw()
{
    if (!g_toggles.esp) return;
    Frame f;
    AcquireSRWLockShared(&g_lock);
    f = g_frame;
    ReleaseSRWLockShared(&g_lock);
    if (!f.ok || f.people.empty() || GetTickCount() - f.at > 300) return;

    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    // Camera basis: forward, right = forward x world up, up = right x forward.
    float* F = f.fwd;
    float R[3] = { F[1], -F[0], 0 };
    float rl = sqrtf(R[0] * R[0] + R[1] * R[1]);
    if (rl < 1e-3f) return;
    R[0] /= rl; R[1] /= rl;
    float U[3] = { R[1] * F[2] - R[2] * F[1], R[2] * F[0] - R[0] * F[2], R[0] * F[1] - R[1] * F[0] };
    float ty = tanf(f.fov * 0.5f * 0.0174532925f), tx = ty * ds.x / ds.y;
    auto project = [&](const float* w, ImVec2& out) {
        float d[3] = { w[0] - f.pos[0], w[1] - f.pos[1], w[2] - f.pos[2] };
        float z = d[0] * F[0] + d[1] * F[1] + d[2] * F[2];
        if (z < 0.2f) return false;
        float x = d[0] * R[0] + d[1] * R[1] + d[2] * R[2];
        float y = d[0] * U[0] + d[1] * U[1] + d[2] * U[2];
        out = ImVec2(ds.x * 0.5f * (1.0f + x / (z * tx)), ds.y * 0.5f * (1.0f - y / (z * ty)));
        return true;
    };

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const float th = Theme::S(1.5f);
    const ImU32 shadow = IM_COL32(0, 0, 0, 150);
    ImFont* font = Theme::Small ? Theme::Small : ImGui::GetFont();
    float fontSize = Theme::S(13.0f);
    for (const Person& p : f.people) {
        ImVec2 top, bot;
        if (!project(p.head, top) || !project(p.feet, bot)) continue;
        float h = bot.y - top.y;
        if (h < 4.0f) continue;
        float w = h * 0.42f, cx = (top.x + bot.x) * 0.5f;
        ImVec2 a(cx - w * 0.5f, top.y), b(cx + w * 0.5f, bot.y);
        if (b.x < 0 || a.x > ds.x || b.y < 0 || a.y > ds.y) continue;
        float alpha = p.visible ? 1.0f : 0.55f;
        ImU32 col = KindColour(p.kind, alpha);

        if (g_toggles.espLines) {
            ImVec2 from(ds.x * 0.5f, ds.y - Theme::S(4));
            dl->AddLine(from, ImVec2(cx, b.y), IM_COL32(0, 0, 0, (int)(90 * alpha)), th + Theme::S(1.5f));
            dl->AddLine(from, ImVec2(cx, b.y), KindColour(p.kind, alpha * 0.6f), th * 0.8f);
        }
        if (g_toggles.espBox) {
            float l = std::min(w, h) * 0.28f;
            auto corners = [&](ImU32 c, float t) {
                dl->AddLine(a, ImVec2(a.x + l, a.y), c, t); dl->AddLine(a, ImVec2(a.x, a.y + l), c, t);
                dl->AddLine(ImVec2(b.x, a.y), ImVec2(b.x - l, a.y), c, t); dl->AddLine(ImVec2(b.x, a.y), ImVec2(b.x, a.y + l), c, t);
                dl->AddLine(ImVec2(a.x, b.y), ImVec2(a.x + l, b.y), c, t); dl->AddLine(ImVec2(a.x, b.y), ImVec2(a.x, b.y - l), c, t);
                dl->AddLine(b, ImVec2(b.x - l, b.y), c, t); dl->AddLine(b, ImVec2(b.x, b.y - l), c, t);
            };
            corners(shadow, th + Theme::S(2));
            corners(col, th);
        }
        if (g_toggles.espHealth) {
            float bw = std::max(Theme::S(3), w * 0.06f), gap = Theme::S(3);
            ImVec2 p0(a.x - gap - bw, a.y), p1(a.x - gap, b.y);
            dl->AddRectFilled(ImVec2(p0.x - 1, p0.y - 1), ImVec2(p1.x + 1, p1.y + 1), IM_COL32(0, 0, 0, (int)(160 * alpha)));
            float fill = p.health;
            ImU32 hc = IM_COL32((int)(255 * std::min(1.0f, 2.0f - 2.0f * fill)), (int)(255 * std::min(1.0f, 2.0f * fill)), 60, (int)(255 * alpha));
            dl->AddRectFilled(ImVec2(p0.x, p1.y - (p1.y - p0.y) * fill), p1, hc);
        }
        if (g_toggles.espDistance) {
            char txt[16];
            snprintf(txt, sizeof(txt), "%.0f m", p.dist);
            ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, 0, txt);
            ImVec2 tp(cx - ts.x * 0.5f, b.y + Theme::S(2));
            dl->AddText(font, fontSize, ImVec2(tp.x + 1, tp.y + 1), shadow, txt);
            dl->AddText(font, fontSize, tp, IM_COL32(255, 255, 255, (int)(230 * alpha)), txt);
        }
    }
}

}
