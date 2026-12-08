#include "menu.h"
#include "blur.h"
#include "config.h"
#include "features.h"
#include "game.h"
#include "i18n.h"
#include "icons.h"
#include "locations.h"
#include "log.h"
#include "mem.h"
#include "scripthook.h"
#include "theme.h"
#include "update.h"
#include "version.h"
#include "widgets.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

static bool g_open = false;
using Theme::S;

// ---------------------------------------------------------------------------
// Toasts: slide in at the bottom right, stack upwards, fade out. The game thread can raise
// them too, so new ones wait in a locked list until the next menu frame picks them up.
// ---------------------------------------------------------------------------
struct Toast { std::string text; int state; double start; float y; };   // state: -1 message, 0 off, 1 on
static std::deque<Toast> g_toasts;
static const double kToastLife = 2.8;
static SRWLOCK g_pendingLock = SRWLOCK_INIT;
static std::vector<std::pair<std::string, int>> g_pending;

static void QueueToast(const std::string& text, int state)
{
    AcquireSRWLockExclusive(&g_pendingLock);
    if (g_pending.size() < 16) g_pending.emplace_back(text, state);
    ReleaseSRWLockExclusive(&g_pendingLock);
}

static void PushToast(const std::string& text, int state)
{
    double now = ImGui::GetTime();
    // Flipping the same option again replaces its toast instead of stacking a new one.
    for (auto it = g_toasts.begin(); it != g_toasts.end(); ++it)
        if (it->text == text && (state >= 0 || it->state < 0)) { it->state = state; it->start = now - 0.3; return; }
    g_toasts.push_back({ text, state, now, -1.0f });
    if (g_toasts.size() > 5) g_toasts.pop_front();
}

static void Notify(const char* fmt, ...)
{
    char buf[256];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
    PushToast(buf, -1);
}

static void NotifyToggle(const char* label, bool on) { PushToast(label, on ? 1 : 0); }

void Features::NotifyPush(const char* text) { QueueToast(text, -1); }
void Features::NotifyToggle(const char* label, bool on) { QueueToast(label, on ? 1 : 0); }

static void DrawToasts()
{
    using namespace Theme;
    {
        std::vector<std::pair<std::string, int>> in;
        AcquireSRWLockExclusive(&g_pendingLock);
        in.swap(g_pending);
        ReleaseSRWLockExclusive(&g_pendingLock);
        for (auto& p : in) PushToast(p.first, p.second);
    }
    double now = ImGui::GetTime();
    while (!g_toasts.empty() && now - g_toasts.front().start > kToastLife + 0.35) g_toasts.pop_front();
    if (g_toasts.empty()) return;

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const float h = S(46), gap = S(8), maxW = std::min(S(420), ds.x * 0.4f);
    float slot = 0;
    for (int i = (int)g_toasts.size() - 1; i >= 0; --i) {
        Toast& t = g_toasts[i];
        float age = (float)(now - t.start), life = (float)kToastLife;
        float in = UI::AnimationsOn() ? std::clamp(age / 0.28f, 0.0f, 1.0f) : 1.0f;
        float out = std::clamp((life + 0.35f - age) / 0.35f, 0.0f, 1.0f);
        in = 1.0f - powf(1.0f - in, 3.0f);
        if (t.y < 0) t.y = slot;
        UI::Ease(t.y, slot, 12.0f);
        slot += h + gap;

        const char* pill = t.state < 0 ? nullptr : t.state ? T("ON") : T("OFF");
        float pillW = pill ? ImGui::CalcTextSize(pill).x + S(18) : 0;
        float textW = std::min(ImGui::CalcTextSize(t.text.c_str()).x, maxW - S(56) - pillW);
        float w = textW + S(56) + pillW;
        float x1 = ds.x - S(22) + (1.0f - in) * (w + S(40)), x0 = x1 - w;
        float y1 = ds.y - S(26) - t.y, y0 = y1 - h;
        float a = std::min(in, out);
        auto C = [&](const ImVec4& c, float k = 1.0f) { return ImGui::GetColorU32(Alpha(c, k * a)); };

        for (int k = 1; k <= 4; ++k) dl->AddRect(ImVec2(x0 - k, y0 - k + S(3)), ImVec2(x1 + k, y1 + k + S(3)), C(P.shadow, 0.10f), S(12) + k, 0, S(2));
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), C(ImVec4(0.07f, 0.078f, 0.09f, 0.95f)), S(12));
        dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), C(ImVec4(1, 1, 1, 0.08f)), S(12), 0, 1.0f);
        ImVec4 mark = t.state == 0 ? P.textDim : P.accent;
        dl->AddRectFilled(ImVec2(x0 + S(10), y0 + S(12)), ImVec2(x0 + S(13), y1 - S(12)), C(mark), S(2));
        Icons::Draw(dl, t.state < 0 ? Icons::Bell : Icons::Check, ImVec2(x0 + S(29), (y0 + y1) * 0.5f), S(16), C(mark));
        UI::TextFit(dl, ImVec2(x0 + S(44), (y0 + y1) * 0.5f - ImGui::GetFontSize() * 0.5f), C(P.text), t.text.c_str(), nullptr, textW);
        if (pill) {
            ImVec2 pa(x1 - pillW - S(10), y0 + S(12)), pb(x1 - S(10), y1 - S(12));
            dl->AddRectFilled(pa, pb, C(t.state ? P.accent : ImVec4(1, 1, 1, 0.12f)), (pb.y - pa.y) * 0.5f);
            ImGui::PushFont(Small);
            ImVec2 ts = ImGui::CalcTextSize(pill);
            dl->AddText(ImVec2((pa.x + pb.x - ts.x) * 0.5f, (pa.y + pb.y - ts.y) * 0.5f), C(t.state ? P.onAccent : P.textMuted), pill);
            ImGui::PopFont();
        }
    }
}

// ---------------------------------------------------------------------------
// Helpers shared by the pages
// ---------------------------------------------------------------------------
static void SectionTitle(const char* text) { UI::Section(text); }

static bool Toggle(const char* label, bool* v, const char* hint = nullptr)
{
    bool changed = UI::Checkbox(label, v, hint);
    if (changed) NotifyToggle(label, *v);
    return changed;
}

static bool ContainsI(const char* hay, const char* needle)
{
    if (!*needle) return true;
    for (const char* h = hay; *h; ++h) {
        const char* a = h; const char* b = needle;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
        if (!*b) return true;
    }
    return false;
}

static bool StarButton(bool on)
{
    float h = ImGui::GetTextLineHeight();
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##star", ImVec2(h, h));
    bool hot = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 c(p.x + h * 0.5f, p.y + h * 0.5f), pts[10];
    float R = h * 0.46f, r = R * 0.42f;
    for (int i = 0; i < 10; ++i) {
        float a = -1.5707963f + i * 0.6283185f, l = i % 2 ? r : R;
        pts[i] = ImVec2(c.x + cosf(a) * l, c.y + sinf(a) * l);
    }
    ImU32 col = on ? Theme::Col(Theme::P.accent) : hot ? Theme::Col(Theme::P.text) : Theme::Col(Theme::P.textDim);
    if (on) dl->AddConcavePolyFilled(pts, 10, col);
    else dl->AddPolyline(pts, 10, col, ImDrawFlags_Closed, S(1.3f));
    return clicked;
}

// Click the chip, then press the key to bind. Escape cancels.
static bool Keybind(const char* label, int* vk, bool allowNone = false)
{
    char name[48] = "";
    if (*vk == 0) snprintf(name, sizeof(name), "%s", T("None"));
    else if (*vk == VK_XBUTTON1) snprintf(name, sizeof(name), "%s", T("Mouse side button 1"));
    else if (*vk == VK_XBUTTON2) snprintf(name, sizeof(name), "%s", T("Mouse side button 2"));
    else if (*vk == VK_MBUTTON) snprintf(name, sizeof(name), "%s", T("Middle mouse button"));
    else {
        UINT sc = MapVirtualKeyA(*vk, MAPVK_VK_TO_VSC);
        LONG lp = sc << 16;
        if (*vk == VK_INSERT || *vk == VK_DELETE || *vk == VK_HOME || *vk == VK_END || *vk == VK_PRIOR || *vk == VK_NEXT) lp |= 1 << 24;
        if (!GetKeyNameTextA(lp, name, sizeof(name))) snprintf(name, sizeof(name), "#%d", *vk);
    }
    return UI::KeyChip(label, vk, T("Press a key..."), name, allowNone);
}

static float HalfWidth() { return (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f; }
static void SliderF(const char* id, float* v, float lo, float hi, const char* fmt) { ImGui::SetNextItemWidth(-1); UI::SliderFloat(id, v, lo, hi, fmt); }

// The menu draws every frame, the game tick runs on its own thread: read its snapshot once per frame.
static LiveState g_live;

// ---------------------------------------------------------------------------
// Player
// ---------------------------------------------------------------------------
// A small rounded chip: a weapon with a cross that removes it, or a "+" that adds one.
static bool Chip(const char* id, const char* label, bool plus)
{
    const float h = ImGui::GetFrameHeight(), icon = h * 0.34f;
    const float w = plus ? h * 1.4f : ImGui::CalcTextSize(label).x + S(12) + icon + S(12);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 b(p.x + w, p.y + h);
    dl->AddRectFilled(p, b, Theme::Col(hov ? Theme::P.fieldHover : Theme::P.field), S(8));
    dl->AddRect(p, b, Theme::Col(hov ? Theme::P.accentLo : Theme::P.cardBorder), S(8));
    if (plus) {
        ImVec2 c(p.x + w * 0.5f, p.y + h * 0.5f);
        float r = h * 0.2f;
        ImU32 col = Theme::Col(hov ? Theme::P.accentHi : Theme::P.accent);
        dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), col, S(1.8f));
        dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), col, S(1.8f));
    } else {
        dl->AddText(ImVec2(p.x + S(12), p.y + (h - ImGui::GetFontSize()) * 0.5f), Theme::Col(Theme::P.text), label);
        Icons::Draw(dl, Icons::Close, ImVec2(b.x - S(10) - icon * 0.5f, p.y + h * 0.5f), icon, Theme::Col(hov ? Theme::P.danger : Theme::P.textMuted));
    }
    return clicked;
}

// The bodyguard weapons that exist in this episode, in the order picked.
static std::vector<int> GuardWeaponsHere(int episode)
{
    std::vector<int> out;
    for (int id : g_toggles.guardWeapons)
        for (int i = 0; i < Game::kWeaponCount; ++i)
            if (Game::kWeapons[i].id == id && (Game::kWeapons[i].episode < 0 || Game::kWeapons[i].episode == episode)) { out.push_back(i); break; }
    return out;
}

static void Bodyguards()
{
    SectionTitle(T("Bodyguards"));
    // Who: the Outfit tab's characters for this episode.
    static std::vector<int> skins;
    skins.clear();
    for (int i = 0; i < Game::kSkinCount; ++i)
        if (Game::kSkins[i].episode < 0 || Game::kSkins[i].episode == g_live.episode) skins.push_back(i);
    uint32_t model = g_toggles.guardModel ? (uint32_t)g_toggles.guardModel : Game::Hash("M_Y_Swat");
    int skinSel = 0;
    for (int i = 0; i < (int)skins.size(); ++i) if (Game::Hash(Game::kSkins[skins[i]].model) == model) skinSel = i;
    auto skinName = [](void*, int i) -> const char* { return T(Game::kSkins[skins[i]].name); };
    ImGui::SetNextItemWidth(-1);
    if (UI::Combo("##guardskin", &skinSel, skinName, nullptr, (int)skins.size(), 12) && !skins.empty())
        g_toggles.guardModel = (int)Game::Hash(Game::kSkins[skins[skinSel]].model);
    UI::Register(T("Bodyguard character"));

    // Weapons: chips (click to remove) and a "+" to add. One per type, like the player.
    std::vector<int> chosen = GuardWeaponsHere(g_live.episode);
    const float maxX = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(T("Weapons:"));
    UI::Register(T("Bodyguard weapons"));
    int removeId = 0;
    for (int i : chosen) {
        const Game::WeaponEntry& w = Game::kWeapons[i];
        const char* name = T(w.name);
        float cw = ImGui::CalcTextSize(name).x + S(24) + ImGui::GetFrameHeight() * 0.34f;
        ImGui::SameLine();
        if (ImGui::GetCursorScreenPos().x + cw > maxX) ImGui::NewLine();
        ImGui::PushID(w.id);
        if (Chip("##chip", name, false)) removeId = w.id;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", T("Click to remove"));
        ImGui::PopID();
    }
    ImGui::SameLine();
    if (ImGui::GetCursorScreenPos().x + ImGui::GetFrameHeight() * 1.4f > maxX) ImGui::NewLine();
    if (Chip("##addweapon", nullptr, true)) ImGui::OpenPopup("##guardweaponpick");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", T("Add a weapon. A bodyguard carries one of each type: a new one replaces the one of the same type."));
    if (removeId) {
        auto& v = g_toggles.guardWeapons;
        v.erase(std::remove(v.begin(), v.end(), removeId), v.end());
    }
    if (ImGui::BeginPopup("##guardweaponpick")) {
        for (int c = Game::kHandgun; c <= Game::kHeavy; ++c) {
            bool header = false;
            for (int i = 0; i < Game::kWeaponCount; ++i) {
                const Game::WeaponEntry& w = Game::kWeapons[i];
                if (w.cat != c || (w.episode >= 0 && w.episode != g_live.episode)) continue;
                if (std::find(chosen.begin(), chosen.end(), i) != chosen.end()) continue;
                if (!header) { header = true; ImGui::TextDisabled("%s", T(Game::kWeaponCategories[c])); }
                ImGui::PushID(i);
                if (ImGui::Selectable(T(w.name))) {
                    // Same type already there: the new one takes its place.
                    auto& v = g_toggles.guardWeapons;
                    for (int j : chosen) if (Game::kWeapons[j].cat == c) v.erase(std::remove(v.begin(), v.end(), Game::kWeapons[j].id), v.end());
                    v.push_back(w.id);
                }
                ImGui::PopID();
            }
        }
        ImGui::EndPopup();
    }
    if (chosen.empty()) ImGui::TextDisabled("%s", T("No weapons: they'll fight with their fists."));

    Toggle(T("Invincible bodyguards"), &g_toggles.guardGod, T("Your bodyguards can't be hurt."));

    ImGui::BeginDisabled(!g_live.inGame || g_live.guards >= Game::kMaxBodyguards);
    if (UI::Button(T("Add bodyguard"), ImVec2(HalfWidth(), 0))) {
        uint32_t m = g_toggles.guardModel ? (uint32_t)g_toggles.guardModel : Game::Hash("M_Y_Swat");
        std::vector<int> ids;
        for (int i : chosen) ids.push_back(Game::kWeapons[i].id);
        Features::Queue([m, ids] { Game::AddBodyguard(m, ids); });
    }
    UI::Hint(T("Spawns an armed bodyguard who follows you, gets in your car and fights for you. They leave when a mission starts."));
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(g_live.guards == 0);
    if (UI::Button(T("Dismiss all"), ImVec2(-1, 0))) Features::Queue(Game::DismissBodyguards);
    ImGui::EndDisabled();
    ImGui::TextDisabled(T("Bodyguards: %d / %d"), g_live.guards, Game::kMaxBodyguards);
}

static void TabPlayer()
{
    SectionTitle(T("Toggles"));
    if (ImGui::BeginTable("##ptoggles", 2)) {
        ImGui::TableNextColumn(); Toggle(T("God mode"), &g_toggles.godMode, T("Bullet, fire, explosion, collision and melee proof, and health stays full."));
        ImGui::TableNextColumn(); Toggle(T("Never wanted"), &g_toggles.neverWanted, T("The police never chase you: any wanted level is cleared at once."));
        ImGui::TableNextColumn(); Toggle(T("Infinite armour"), &g_toggles.infiniteArmour, T("Your armour stays full."));
        ImGui::TableNextColumn(); Toggle(T("Unlimited sprint"), &g_toggles.neverTired, T("You never get tired from running or swimming."));
        ImGui::TableNextColumn(); Toggle(T("Seatbelt"), &g_toggles.seatbelt, T("You never fly through the windscreen in a crash."));
        ImGui::TableNextColumn(); Toggle(T("Stay on bikes"), &g_toggles.stayOnBike, T("You can't be knocked off a motorbike or bicycle."));
        ImGui::TableNextColumn(); Toggle(T("Ignored by police"), &g_toggles.ignoredByAll, T("The police ignore you, even when you shoot. People may still run away."));
        ImGui::TableNextColumn(); Toggle(T("Invisible"), &g_toggles.invisible, T("Your character isn't drawn. People and the police still know where you are."));
        ImGui::TableNextColumn(); Toggle(T("Can't drown"), &g_toggles.noDrown, T("You don't drown in deep water or in a sinking vehicle."));
        ImGui::EndTable();
    }
    ImGui::BeginDisabled(!g_live.inGame || g_live.inVehicle);
    if (UI::Button(T("Fall over"), ImVec2(-1, 0))) Features::Queue(Game::Ragdoll);
    UI::Hint(T("You go limp and fall over (ragdoll), then get back up after a few seconds. On foot only."));
    ImGui::EndDisabled();

    SectionTitle(T("Health & armour"));
    char ov[48];
    snprintf(ov, sizeof(ov), T("Health %d / 200"), g_live.health);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.85f, 0.27f, 0.27f, 1));
    UI::ProgressBar(std::clamp(g_live.health / 200.0f, 0.0f, 1.0f), ImVec2(HalfWidth(), 0), ov);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    snprintf(ov, sizeof(ov), T("Armour %d"), g_live.armour);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.35f, 0.6f, 0.95f, 1));
    UI::ProgressBar(std::clamp(g_live.armour / 100.0f, 0.0f, 1.0f), ImVec2(-1, 0), ov);
    ImGui::PopStyleColor();
    if (UI::Button(T("Full health"), ImVec2(HalfWidth(), 0))) { Features::Queue(Game::FullHealth); Notify("%s", T("Health refilled")); }
    ImGui::SameLine();
    if (UI::Button(T("Full armour"), ImVec2(-1, 0))) { Features::Queue(Game::FullArmour); Notify("%s", T("Armour refilled")); }

    SectionTitle(T("Noclip"));
    Toggle(T("Noclip"), &g_toggles.noclip, T("Fly through anything: W A S D to move where the camera looks, Space up, Ctrl down, Shift faster. It has its own key in Settings."));
    ImGui::SetNextItemWidth(-1);
    UI::SliderFloat("##ncspeed", &g_toggles.noclipSpeed, 1.0f, 100.0f, T("Speed %.0f"));
    UI::Register(T("Noclip speed"));

    SectionTitle(T("Drunk"));
    Toggle(T("Drunk"), &g_toggles.drunk, T("The swaying camera from a night out. Turns off by itself when you restart the game."));
    UI::BeginSub(g_toggles.drunk);
    Toggle(T("Stumble when walking"), &g_toggles.drunkWalk, T("On foot you stagger and sometimes fall, and steer yourself like after a date. Off: only the camera sways."));
    ImGui::SetNextItemWidth(-1);
    float drunkPct = g_toggles.drunkLevel * 100.0f;
    if (UI::SliderFloat("##drunklevel", &drunkPct, 10.0f, 100.0f, T("Camera sway %.0f%%"))) g_toggles.drunkLevel = drunkPct / 100.0f;
    UI::Register(T("Camera sway"));
    UI::EndSub();

    SectionTitle(T("Regeneration"));
    if (ImGui::BeginTable("##regen", 2)) {
        ImGui::TableNextColumn(); Toggle(T("Health regeneration"), &g_toggles.regenHealth, T("Slowly refills your health."));
        ImGui::TableNextColumn(); Toggle(T("Armour regeneration"), &g_toggles.regenArmour, T("Slowly refills your armour."));
        ImGui::EndTable();
    }
    ImGui::BeginDisabled(!g_toggles.regenHealth && !g_toggles.regenArmour);
    ImGui::SetNextItemWidth(-1);
    UI::SliderInt("##regenrate", &g_toggles.regenRate, 1, 50, T("%d per second"));
    UI::Register(T("Regeneration speed"));
    ImGui::EndDisabled();

    SectionTitle(T("Money"));
    ImGui::Text(T("Cash: $%d"), g_live.money);
    static char moneyBuf[16] = "";
    float tw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3;
    ImGui::SetNextItemWidth(tw);
    bool enter = UI::InputTextWithHint("##money", T("Amount"), moneyBuf, sizeof(moneyBuf),
                                       ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (UI::Button(T("Set money"), ImVec2(tw, 0)) || enter) {
        long long v = atoll(moneyBuf);
        int amount = (int)std::clamp(v, 0LL, (long long)Game::kMaxMoney);
        Features::Queue([amount] { Game::SetMoney(amount); });
        Notify(T("Money set to $%d"), amount);
    }
    ImGui::SameLine();
    if (UI::Button(T("Max money"), ImVec2(-1, 0))) {
        Features::Queue([] { Game::SetMoney(Game::kMaxMoney); });
        Notify(T("Money set to $%d"), Game::kMaxMoney);
    }

    SectionTitle(T("Wanted level"));
    int wanted = g_live.wanted;
    ImGui::BeginDisabled(g_toggles.neverWanted);
    ImGui::SetNextItemWidth(-1);
    if (UI::SliderInt("##wanted", &wanted, 0, 6, T("%d stars"))) {
        g_toggles.wantedLevel = wanted;
        Features::Queue([wanted] { Game::SetWanted(wanted); });
    }
    UI::Register(T("Wanted level"));
    float w = HalfWidth();
    if (UI::Button(T("Clear wanted level"), ImVec2(w, 0))) { Features::Queue([] { Game::SetWanted(0); }); Notify("%s", T("Wanted level cleared")); }
    ImGui::SameLine();
    if (UI::Button(T("Six stars"), ImVec2(-1, 0))) Features::Queue([] { Game::SetWanted(6); });
    Toggle(T("Freeze wanted level"), &g_toggles.freezeWanted, T("Your wanted level stays where it is: it can't rise or drop."));
    ImGui::EndDisabled();
    if (g_toggles.neverWanted) ImGui::TextDisabled("%s", T("Turn off Never wanted to change your wanted level."));

    Bodyguards();
}

// ---------------------------------------------------------------------------
// Vehicle
// ---------------------------------------------------------------------------
static void Spawn(const Game::VehicleEntry& v)
{
    std::string model = v.model;
    bool inside = g_toggles.spawnInside;
    Features::Queue([model, inside] { Game::SpawnVehicle(model.c_str(), inside); });
    Notify(T("Spawning %s"), v.name);
}

// The game's paint palette as chips; clicking one paints the chosen part of the current vehicle.
static void CarColours()
{
    using namespace Theme;
    if (!g_live.inVehicle) { ImGui::TextDisabled("%s", T("Get in a vehicle to change its colours.")); return; }
    static int slot = 0;
    const char* slots[] = { T("Primary"), T("Secondary"), T("Accent 1"), T("Accent 2") };
    UI::Segmented("##colslot", &slot, slots, 4);
    UI::Register(T("Colours"));
    UI::Hint(T("Accents colour extra parts such as the roof, stripes or trim - which ones depends on the vehicle."));
    const auto& pal = Game::CarPalette();
    const int cur4[4] = { g_live.colour1, g_live.colour2, g_live.colour3, g_live.colour4 };
    int current = cur4[slot];
    float d = S(24), gap = S(6);
    int perRow = std::max(1, (int)((ImGui::GetContentRegionAvail().x + gap) / (d + gap)));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < (int)pal.size(); ++i) {
        if (i % perRow) ImGui::SameLine(0, gap);
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        bool click = ImGui::InvisibleButton("##chip", ImVec2(d, d));
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (click) { int s = slot, c = i; Features::Queue([s, c] { Game::SetCarColour(s, c); }); }
        if (hov) ImGui::SetTooltip(T("Colour %d"), i);
        const Game::CarColour& c = pal[i];
        ImVec2 q(p.x + d, p.y + d);
        dl->AddRectFilled(p, q, IM_COL32(c.r, c.g, c.b, (int)(255 * ImGui::GetStyle().Alpha)), S(5));
        bool cur = i == current;
        if (cur || hov) dl->AddRect(ImVec2(p.x - S(2), p.y - S(2)), ImVec2(q.x + S(2), q.y + S(2)), Col(cur ? P.accent : P.textDim), S(6), 0, S(2));
        if (cur) {
            bool light = c.r * 0.3f + c.g * 0.59f + c.b * 0.11f > 140;
            Icons::Draw(dl, Icons::Check, ImVec2(p.x + d * 0.5f, p.y + d * 0.5f), d * 0.55f, light ? IM_COL32(16, 18, 22, 230) : IM_COL32(240, 240, 240, 230));
        }
    }
}

static void TabVehicle()
{
    SectionTitle(T("Current vehicle"));
    if (g_live.inVehicle) {
        const Game::VehicleEntry* e = Game::VehicleByHash(g_live.vehModel);
        char ov[96];
        if (e) snprintf(ov, sizeof(ov), T("%s  -  body %d / 1000"), e->name, g_live.vehHealth);
        else snprintf(ov, sizeof(ov), T("Vehicle  -  body %d / 1000"), g_live.vehHealth);
        UI::ProgressBar(std::clamp(g_live.vehHealth / 1000.0f, 0.0f, 1.0f), ImVec2(-1, 0), ov);
    } else {
        ImGui::TextDisabled("%s", T("Not in a vehicle"));
        ImGui::BeginDisabled(!g_live.inGame);
        if (UI::Button(T("Get into the nearest vehicle"), ImVec2(-1, 0))) Features::Queue(Game::EnterNearestVehicle);
        UI::Hint(T("Puts you in the driver's seat of the closest vehicle (within 50 m). A driver is pulled out."));
        ImGui::EndDisabled();
    }
    if (ImGui::BeginTable("##vtoggles", 2)) {
        ImGui::TableNextColumn(); Toggle(T("Indestructible vehicle"), &g_toggles.vehicleGod, T("The vehicle you're in takes no damage, its tyres can't burst, and any damage is repaired."));
        ImGui::TableNextColumn(); Toggle(T("Auto repair"), &g_toggles.autoRepair, T("Repairs the vehicle you're in as soon as it gets damaged."));
        ImGui::TableNextColumn(); Toggle(T("Auto flip"), &g_toggles.autoFlip, T("Puts the vehicle you're in back on its wheels when it lands on its roof."));
        ImGui::TableNextColumn(); Toggle(T("Keep clean"), &g_toggles.keepClean, T("The vehicle you're in never gets dirty."));
        ImGui::TableNextColumn(); Toggle(T("Boost key"), &g_toggles.boostKeyOn, T("Boost with a key (G by default, change it in Settings). Hold it for a steady boost."));
        ImGui::EndTable();
    }
    ImGui::BeginDisabled(!g_live.inVehicle);
    float vw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3;
    if (UI::Button(T("Repair"), ImVec2(vw, 0))) { Features::Queue(Game::RepairVehicle); Notify("%s", T("Vehicle repaired")); }
    ImGui::SameLine();
    if (UI::Button(T("Clean"), ImVec2(vw, 0))) Features::Queue(Game::CleanVehicle);
    UI::Hint(T("Washes off dirt, like the car wash."));
    ImGui::SameLine();
    if (UI::Button(T("Flip upright"), ImVec2(-1, 0))) Features::Queue(Game::FlipVehicle);
    if (UI::Button(T("Boost"), ImVec2(-1, 0))) Features::Queue(Game::BoostVehicle);
    UI::Hint(T("A push forward for the vehicle you're in."));
    ImGui::EndDisabled();

    SectionTitle(T("Doors, tyres & lights"));
    ImGui::BeginDisabled(!g_live.inVehicle);
    if (UI::Button(T("Open all doors"), ImVec2(HalfWidth(), 0))) Features::Queue([] { Game::SetDoors(true); });
    UI::Hint(T("Opens the doors, the bonnet and the boot."));
    ImGui::SameLine();
    if (UI::Button(T("Close all doors"), ImVec2(-1, 0))) Features::Queue([] { Game::SetDoors(false); });
    if (UI::Button(T("Burst tyres"), ImVec2(HalfWidth(), 0))) Features::Queue([] { Game::SetTyres(true); });
    ImGui::SameLine();
    if (UI::Button(T("Fix tyres"), ImVec2(-1, 0))) Features::Queue([] { Game::SetTyres(false); });
    bool locked = g_live.doorLock >= 2;
    if (Toggle(T("Doors locked"), &locked, T("Nobody can open the doors from outside, so nobody can pull you out.")))
        Features::Queue([locked] { Game::LockVehicle(locked); });
    ImGui::EndDisabled();
    {
        float startX = ImGui::GetCursorPosX();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(T("Headlights"));
        UI::Register(T("Headlights"));
        const char* modes[] = { T("Automatic"), T("Always off"), T("Always on") };
        float lw = ImGui::CalcTextSize(T("Headlights")).x + ImGui::GetStyle().ItemSpacing.x * 2;
        float bw = (ImGui::GetContentRegionAvail().x - lw - ImGui::GetStyle().ItemSpacing.x * 2) / 3;
        for (int m = 0; m < 3; ++m) {
            ImGui::SameLine(m == 0 ? startX + lw : 0.0f);
            ImGui::PushID(m);
            if (UI::Button(modes[m], ImVec2(m == 2 ? -1 : bw, 0), g_toggles.headlights == m ? UI::Primary : UI::Secondary)) g_toggles.headlights = m;
            ImGui::PopID();
        }
        SliderF("##lightboost", &g_toggles.lightBoost, 1.0f, 5.0f, T("Headlight brightness %.1fx"));
    }

    SectionTitle(T("Colours"));
    CarColours();

    SectionTitle(T("Spawner"));
    static char filter[64] = "";
    static int category = 0;      // 0 All, 1 Favorites, 2+ category n-2
    static int selected = -1;
    ImGui::SetNextItemWidth(HalfWidth());
    UI::SearchBox("##vfilter", T("Search vehicles..."), filter, sizeof(filter));
    ImGui::SameLine();
    {
        auto catName = [](int i) { return i == 0 ? T("All") : i == 1 ? T("Favorites") : T(Game::kVehicleCategories[i - 2]); };
        std::vector<const char*> names;
        for (int i = 0; i < Game::kVehicleCategoryCount + 2; ++i) names.push_back(catName(i));
        ImGui::SetNextItemWidth(-1);
        UI::Combo("##vcat", &category, names.data(), (int)names.size());
    }
    Toggle(T("Spawn inside"), &g_toggles.spawnInside, T("Puts you in the driver's seat of the new vehicle."));

    auto& favs = g_toggles.favorites;
    auto isFav = [&](const char* m) { return std::find(favs.begin(), favs.end(), m) != favs.end(); };
    auto matches = [&](const Game::VehicleEntry& v) {
        if (category >= 2 && v.category != category - 2) return false;
        return ContainsI(v.name, filter) || ContainsI(v.model, filter);
    };
    // Starred vehicles first, in the user's order, then the rest of the list.
    std::vector<int> rows;
    for (const std::string& m : favs)
        for (int i = 0; i < Game::kVehicleCount; ++i)
            if (m == Game::kVehicles[i].model && matches(Game::kVehicles[i])) rows.push_back(i);
    size_t favRows = rows.size();
    if (category != 1)
        for (int i = 0; i < Game::kVehicleCount; ++i)
            if (!isFav(Game::kVehicles[i].model) && matches(Game::kVehicles[i])) rows.push_back(i);

    float footer = ImGui::GetFrameHeightWithSpacing();
    int toggleFav = -1;
    if (UI::BeginChild("##vlist", ImVec2(0, std::max(S(160), ImGui::GetContentRegionAvail().y - footer)), ImGuiChildFlags_Borders)) {
        ImGuiListClipper clip;
        clip.Begin((int)rows.size());
        while (clip.Step()) {
            for (int r = clip.DisplayStart; r < clip.DisplayEnd; ++r) {
                int i = rows[r];
                const Game::VehicleEntry& v = Game::kVehicles[i];
                ImGui::PushID(i);
                if (StarButton((size_t)r < favRows)) toggleFav = i;
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", T("Add to or remove from favorites"));
                ImGui::SameLine();
                const char* cat = T(Game::kVehicleCategories[v.category]);
                ImGui::PushFont(Theme::Small);
                float catW = std::min(ImGui::CalcTextSize(cat).x, ImGui::GetContentRegionAvail().x * 0.45f);
                ImGui::PopFont();
                char label[96];
                snprintf(label, sizeof(label), "%s##row", v.name);
                ImVec2 rowPos = ImGui::GetCursorScreenPos();
                if (UI::Selectable(label, selected == i, ImGuiSelectableFlags_AllowDoubleClick | ImGuiSelectableFlags_AllowOverlap,
                                   ImVec2(ImGui::GetContentRegionAvail().x - catW - S(10), 0))) {
                    selected = i;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) Spawn(v);
                }
                ImGui::PushFont(Theme::Small);
                float x = rowPos.x + ImGui::GetContentRegionAvail().x + (ImGui::GetCursorScreenPos().x - rowPos.x) - catW;
                UI::TextFit(ImGui::GetWindowDrawList(), ImVec2(x, rowPos.y + (ImGui::GetTextLineHeight() - ImGui::GetFontSize()) * 0.5f + S(1)),
                            Theme::Col(Theme::P.textDim), cat, nullptr, catW, Theme::Small);
                ImGui::PopFont();
                ImGui::PopID();
            }
        }
        if (rows.empty()) ImGui::TextDisabled("%s", category == 1 && favs.empty() ? T("No favorites yet - click a star to add one.") : T("No vehicles match."));
    }
    UI::EndChild();
    if (toggleFav >= 0) {
        std::string m = Game::kVehicles[toggleFav].model;
        auto it = std::find(favs.begin(), favs.end(), m);
        if (it == favs.end()) favs.push_back(m); else favs.erase(it);
    }
    ImGui::BeginDisabled(selected < 0);
    char btn[96];
    snprintf(btn, sizeof(btn), "%s###spawnbtn", selected >= 0 ? Game::kVehicles[selected].name : T("Pick a vehicle"));
    if (UI::Button(selected >= 0 ? btn : T("Pick a vehicle"), ImVec2(-1, 0), UI::Primary) && selected >= 0) Spawn(Game::kVehicles[selected]);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", T("Spawn the selected vehicle (or double-click it in the list)."));
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------
static bool g_cfgDirty = true, g_resetLayout = false;
static std::string g_cfgSelected;

static void ConfigSection()
{
    SectionTitle(T("Settings files"));
    if (UI::Checkbox(T("Save settings automatically"), &Config::AutoSaveEnabled())) Config::SaveMeta();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", T("Saves when you close the menu."));
    if (UI::Checkbox(T("Use multiple configs"), &Config::MultiEnabled())) Config::SaveMeta();
    if (!Config::MultiEnabled()) {
        if (Config::AutoSaveEnabled()) ImGui::TextDisabled("%s", T("Your settings save automatically when you close the menu."));
        else {
            if (UI::Button(T("Save settings"), ImVec2(-1, 0))) { Config::SaveDefault(); Notify("%s", T("Settings saved")); }
            ImGui::TextDisabled("%s", T("Changes are lost when you quit unless you save them."));
        }
        return;
    }
    static char name[48] = "";
    std::string& selected = g_cfgSelected;
    bool& dirty = g_cfgDirty;
    static std::vector<std::string> list;
    if (dirty) { list = Config::List(); dirty = false; }

    ImGui::SetNextItemWidth(-ImGui::CalcTextSize(T("Save")).x - ImGui::GetStyle().FramePadding.x * 2 - ImGui::GetStyle().ItemSpacing.x);
    UI::InputTextWithHint("##cfgname", T("New config name"), name, sizeof(name));
    ImGui::SameLine();
    if (UI::Button(T("Save"))) {
        std::string n = Config::Sanitize(name);
        if (n.empty()) Notify("%s", T("Type a name first"));
        else if (Config::Save(n)) { Notify(T("Saved '%s'"), n.c_str()); selected = n; name[0] = 0; dirty = true; }
    }
    float h = ImGui::GetTextLineHeightWithSpacing() * 6;
    auto load = [](const std::string& n) { if (Config::Load(n)) Notify(T("Loaded '%s'"), n.c_str()); };
    if (UI::BeginChild("##cfglist", ImVec2(0, h), ImGuiChildFlags_Borders)) {
        for (const std::string& n : list) {
            ImGui::PushID(n.c_str());
            if (UI::Selectable(n.c_str(), selected == n, ImGuiSelectableFlags_AllowDoubleClick)) {
                selected = n;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) load(n);
            }
            bool isAuto = Config::Autoload() == n;
            if (isAuto || Config::Current() == n) {
                const char* tag = isAuto ? T("AUTOLOAD") : T("loaded");
                float w = ImGui::CalcTextSize(tag).x;
                ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - w - 4);
                ImGui::TextColored(isAuto ? Theme::P.accent : ImVec4(0.55f, 0.58f, 0.62f, 1), "%s", tag);
            }
            ImGui::PopID();
        }
        if (list.empty()) ImGui::TextDisabled("%s", T("No configs yet."));
    }
    UI::EndChild();
    bool has = !selected.empty();
    ImGui::BeginDisabled(!has);
    float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 3) / 4;
    if (UI::Button(T("Load"), ImVec2(w, 0))) load(selected);
    ImGui::SameLine();
    if (UI::Button(T("Overwrite"), ImVec2(w, 0))) { if (Config::Save(selected)) Notify(T("Saved '%s'"), selected.c_str()); }
    ImGui::SameLine();
    bool isAuto = has && Config::Autoload() == selected;
    if (UI::Button(isAuto ? T("No autoload") : T("Autoload"), ImVec2(w, 0))) Config::SetAutoload(isAuto ? "" : selected);
    ImGui::SameLine();
    if (UI::Button(T("Delete"), ImVec2(-1, 0))) { if (Config::Delete(selected)) { selected.clear(); dirty = true; } }
    ImGui::EndDisabled();
}

// Accent presets as round swatches; the chosen one gets a ring and a check mark.
static void AccentPicker()
{
    using namespace Theme;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(T("Accent colour"));
    float d = ImGui::GetFrameHeight();
    for (int i = 0; i < PresetCount(); ++i) {
        ImGui::SameLine(0, i ? S(10) : S(16));
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##accent", ImVec2(d, d))) g_toggles.accent = i;
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (hov) ImGui::SetTooltip("%s", T(PresetAt(i).name));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 c(p.x + d * 0.5f, p.y + d * 0.5f);
        bool cur = g_toggles.accent == i;
        if (cur || hov) dl->AddCircle(c, d * 0.5f, Col(cur ? P.text : P.textDim), 24, S(1.5f));
        dl->AddCircleFilled(c, d * 0.36f, Col(PresetAt(i).colour), 24);
        if (cur) Icons::Draw(dl, Icons::Check, c, d * 0.36f, IM_COL32(16, 18, 22, 230));
    }
    ImGui::SameLine(0, S(14));
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", T(PresetAt(g_toggles.accent).name));
}

// ---------------------------------------------------------------------------
// Weapons
// ---------------------------------------------------------------------------
static void TabWeapons()
{
    SectionTitle(T("Ammo"));
    Toggle(T("Infinite ammo"), &g_toggles.infiniteAmmo, T("Keeps the magazine and the reserve of the weapon in your hands full - no reloading."));
    Toggle(T("Keep weapons when busted"), &g_toggles.keepWeaponsBusted, T("The police don't take your weapons and ammo when you're arrested."));
    if (UI::Button(T("Refill ammo"), ImVec2(HalfWidth(), 0))) { Features::Queue(Game::RefillAmmo); Notify("%s", T("Ammo refilled")); }
    ImGui::SameLine();
    if (UI::Button(T("Remove all weapons"), ImVec2(-1, 0), UI::Danger)) { Features::Queue(Game::RemoveAllWeapons); Notify("%s", T("All weapons removed")); }

    SectionTitle(T("Weapon tuning"));
    bool tuneOk = Mem::WeaponInfoOk();
    ImGui::BeginDisabled(!tuneOk);
    if (ImGui::BeginTable("##tune", 2)) {
        ImGui::TableNextColumn(); Toggle(T("Rapid fire"), &g_toggles.rapidFire, T("Guns fire about three times as fast."));
        ImGui::TableNextColumn(); Toggle(T("Perfect accuracy"), &g_toggles.perfectAim, T("No bullet spread for you: shots land where the crosshair points. Other people's aim is unchanged."));
        ImGui::TableNextColumn(); Toggle(T("Exploding bullets"), &g_toggles.explodingBullets, T("Your bullets explode where they hit. Not closer than 4 m to you, and not every bullet with rapid fire."));
        ImGui::EndTable();
    }
    ImGui::SetNextItemWidth(-1);
    UI::SliderFloat("##dmgmult", &g_toggles.damageMult, 1.0f, 10.0f, T("Damage %.1fx"));
    UI::Register(T("Damage multiplier"));
    ImGui::EndDisabled();
    if (tuneOk) ImGui::TextWrapped("%s", T("These change the weapons themselves, so other people's guns change too."));
    else ImGui::TextDisabled("%s", T("Not available: the game's weapon data wasn't found."));

    SectionTitle(T("Packs"));
    if (UI::Button(T("Gangster pack"), ImVec2(HalfWidth(), 0))) { Features::Queue([] { Game::GivePack(0); }); Notify(T("Got %s"), T("Gangster pack")); }
    UI::Hint(T("Baseball bat, pistol, micro SMG, pump shotgun, assault rifle, combat sniper and molotov cocktails."));
    ImGui::SameLine();
    if (UI::Button(T("Military pack"), ImVec2(-1, 0))) { Features::Queue([] { Game::GivePack(1); }); Notify(T("Got %s"), T("Military pack")); }
    UI::Hint(T("Knife, combat pistol, combat shotgun, SMG, carbine rifle, sniper rifle, rocket launcher and grenades."));

    // One section per type; only weapons of the episode being played. Owned ones are highlighted.
    for (int cat = 0; cat < Game::kWeaponCatCount; ++cat) {
        int shown = 0;
        for (int i = 0; i < Game::kWeaponCount; ++i) {
            const Game::WeaponEntry& w = Game::kWeapons[i];
            if (w.cat != cat || (w.episode >= 0 && w.episode != g_live.episode)) continue;
            if (shown == 0) SectionTitle(T(Game::kWeaponCategories[cat]));
            if (shown % 2) ImGui::SameLine();
            bool owned = (g_live.weapons >> w.id) & 1;
            ImGui::PushID(i);
            if (UI::Button(T(w.name), ImVec2(shown % 2 ? -1 : HalfWidth(), 0), owned ? UI::Primary : UI::Secondary)) {
                int id = w.id;
                Features::Queue([id] { Game::GiveWeapon(id, true); });
                Notify(T("Got %s"), T(w.name));
            }
            ImGui::PopID();
            ++shown;
        }
        if (shown && cat == Game::kMelee) UI::Hint(T("You carry one weapon of each type: a new one replaces the one you have of the same type."));
    }
}

// ---------------------------------------------------------------------------
// Outfit
// ---------------------------------------------------------------------------
// "<  3 / 7  >": steps through 0..count-1 and wraps. Returns true when *v changed.
static bool Stepper(const char* id, int* v, int count, float width)
{
    ImGui::PushID(id);
    float bw = ImGui::GetFrameHeight();
    bool changed = false;
    ImGui::BeginDisabled(count <= 1);
    if (UI::Button("<", ImVec2(bw, 0))) { *v = (*v + count - 1) % count; changed = true; }
    ImGui::SameLine(0, S(4));
    char text[24];
    snprintf(text, sizeof(text), "%d / %d", *v + 1, std::max(count, 1));
    float mid = width - 2 * bw - 2 * S(4);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(mid, ImGui::GetFrameHeight()));
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + (mid - ts.x) * 0.5f, p.y + (ImGui::GetFrameHeight() - ts.y) * 0.5f),
                                        ImGui::GetColorU32(ImGuiCol_Text), text);
    ImGui::SameLine(0, S(4));
    if (UI::Button(">", ImVec2(bw, 0))) { *v = (*v + 1) % count; changed = true; }
    ImGui::EndDisabled();
    ImGui::PopID();
    return changed;
}

// Story characters keep their names in every language.
static const char* SkinName(const Game::SkinEntry& s) { return s.cat == 0 ? s.name : T(s.name); }
static const char* PlayerName(int episode) { return episode == 1 ? "Johnny Klebitz" : episode == 2 ? "Luis Lopez" : "Niko Bellic"; }

static void TabOutfit()
{
    bool isPlayer = g_live.pedModel == Game::Hash("player");
    const Game::SkinEntry* skin = Game::SkinByHash(g_live.pedModel);

    SectionTitle(T("Clothes"));
    int shown = 0;
    if (ImGui::BeginTable("##outfit", 3, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("##part", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn(T("Style"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn(T("Colour"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        for (int c = 0; c < Game::kComponentCount; ++c) {
            const LiveState::Component& k = g_live.comps[c];
            if (k.drawables <= 1 && k.textures <= 1) continue;   // nothing to choose
            if (shown++ == 0) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(1); ImGui::TextDisabled("%s", T("Style"));
                ImGui::TableSetColumnIndex(2); ImGui::TextDisabled("%s", T("Colour"));
            }
            ImGui::TableNextRow();
            ImGui::PushID(c);
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(T(Game::kComponentNames[c]));
            ImGui::TableSetColumnIndex(1);
            int d = k.drawable;
            if (Stepper("d", &d, k.drawables, ImGui::GetContentRegionAvail().x))
                Features::Queue([c, d] { Game::SetComponent(c, d, 0); });   // colours differ per style: start at the first
            ImGui::TableSetColumnIndex(2);
            int t = k.texture;
            if (Stepper("t", &t, k.textures, ImGui::GetContentRegionAvail().x)) {
                int dd = k.drawable;
                Features::Queue([c, dd, t] { Game::SetComponent(c, dd, t); });
            }
            ImGui::PopID();
        }
        // Hat and glasses: "None" or 1..N; N is only known once the game refused the next one.
        static const char* const kPropNames[2] = { "Hat", "Glasses" };
        for (int a = 0; a < 2; ++a) {
            int cur = g_live.prop[a], count = g_live.propCount[a];
            if (count == 0) continue;
            ImGui::TableNextRow();
            ImGui::PushID(100 + a);
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(T(kPropNames[a]));
            ImGui::TableSetColumnIndex(1);
            float w = ImGui::GetContentRegionAvail().x, bw = ImGui::GetFrameHeight();
            int next = -2;
            if (UI::Button("<", ImVec2(bw, 0))) next = cur < 0 ? (count > 0 ? count - 1 : -1) : cur - 1;
            ImGui::SameLine(0, S(4));
            char text[32];
            if (cur < 0) snprintf(text, sizeof(text), "%s", T("None"));
            else if (count > 0) snprintf(text, sizeof(text), "%d / %d", cur + 1, count);
            else snprintf(text, sizeof(text), "%d", cur + 1);
            float mid = w - 2 * bw - 2 * S(4);
            ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(mid, ImGui::GetFrameHeight()));
            ImVec2 ts = ImGui::CalcTextSize(text);
            ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + (mid - ts.x) * 0.5f, p.y + (ImGui::GetFrameHeight() - ts.y) * 0.5f),
                                                ImGui::GetColorU32(ImGuiCol_Text), text);
            ImGui::SameLine(0, S(4));
            if (UI::Button(">", ImVec2(bw, 0))) next = (count > 0 && cur + 1 >= count) ? -1 : cur + 1;
            if (next != -2) Features::Queue([a, next] { Game::SetPedProp(a, next); });
            ImGui::PopID();
            ++shown;
        }
        ImGui::EndTable();
    }
    if (!shown) ImGui::TextDisabled("%s", T("This character has no clothes to change."));
    if (UI::Button(T("Random outfit"), ImVec2(HalfWidth(), 0))) Features::Queue(Game::RandomOutfit);
    ImGui::SameLine();
    if (UI::Button(T("Default outfit"), ImVec2(-1, 0))) Features::Queue(Game::DefaultOutfit);
    UI::Hint(T("The character's standard clothes."));

    SectionTitle(T("Character"));
    {
        char who[96];
        const char* name = isPlayer ? PlayerName(g_live.episode) : skin ? SkinName(*skin) : T("Other character");
        snprintf(who, sizeof(who), T("Playing as: %s"), name);
        ImGui::TextUnformatted(who);
    }
    ImGui::BeginDisabled(isPlayer);
    char back[96];
    snprintf(back, sizeof(back), T("Back to %s"), PlayerName(g_live.episode));
    if (UI::Button(back, ImVec2(-1, 0), UI::Primary)) Features::Queue([] { Game::ChangeModel(nullptr); });
    ImGui::EndDisabled();
    if (g_live.inVehicle) ImGui::TextDisabled("%s", T("The change happens once you're out of the vehicle."));
    Toggle(T("Main character for missions"), &g_toggles.safeModel,
           T("Switches back to the main character when a mission or cutscene starts - the game crashes in cutscenes with other characters."));

    static char filter[64] = "";
    static int category = 0;      // 0 All, 1 Favorites, 2+ category n-2
    static int selected = -1;
    ImGui::SetNextItemWidth(HalfWidth());
    UI::SearchBox("##sfilter", T("Search characters..."), filter, sizeof(filter));
    ImGui::SameLine();
    {
        std::vector<const char*> names{ T("All"), T("Favorites") };
        for (int i = 0; i < Game::kSkinCategoryCount; ++i) names.push_back(T(Game::kSkinCategories[i]));
        ImGui::SetNextItemWidth(-1);
        UI::Combo("##scat", &category, names.data(), (int)names.size());
    }
    auto& favs = g_toggles.favSkins;
    auto isFav = [&](const char* m) { return std::find(favs.begin(), favs.end(), m) != favs.end(); };
    auto matches = [&](const Game::SkinEntry& s) {
        if (s.episode >= 0 && s.episode != g_live.episode) return false;
        if (category >= 2 && s.cat != category - 2) return false;
        return ContainsI(SkinName(s), filter) || ContainsI(s.name, filter) || ContainsI(s.model, filter);
    };
    // Starred characters first, in the user's order, then the rest.
    std::vector<int> rows;
    for (const std::string& m : favs)
        for (int i = 0; i < Game::kSkinCount; ++i)
            if (m == Game::kSkins[i].model && matches(Game::kSkins[i])) rows.push_back(i);
    size_t favRows = rows.size();
    if (category != 1)
        for (int i = 0; i < Game::kSkinCount; ++i)
            if (!isFav(Game::kSkins[i].model) && matches(Game::kSkins[i])) rows.push_back(i);
    auto apply = [](int i) {
        const char* m = Game::kSkins[i].model;
        Features::Queue([m] { Game::ChangeModel(m); });
        Notify(T("Playing as: %s"), SkinName(Game::kSkins[i]));
    };
    float footer = ImGui::GetFrameHeightWithSpacing();
    int toggleFav = -1;
    if (UI::BeginChild("##slist", ImVec2(0, std::max(S(160), ImGui::GetContentRegionAvail().y - footer)), ImGuiChildFlags_Borders)) {
        for (size_t r = 0; r < rows.size(); ++r) {
            int i = rows[r];
            const Game::SkinEntry& s = Game::kSkins[i];
            ImGui::PushID(i);
            if (StarButton(r < favRows)) toggleFav = i;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", T("Add to or remove from favorites"));
            ImGui::SameLine();
            const char* cat = T(Game::kSkinCategories[s.cat]);
            ImGui::PushFont(Theme::Small);
            float catW = std::min(ImGui::CalcTextSize(cat).x, ImGui::GetContentRegionAvail().x * 0.45f);
            ImGui::PopFont();
            char label[96];
            snprintf(label, sizeof(label), "%s##row", SkinName(s));
            ImVec2 rowPos = ImGui::GetCursorScreenPos();
            float rowW = ImGui::GetContentRegionAvail().x;
            if (UI::Selectable(label, selected == i, ImGuiSelectableFlags_AllowDoubleClick | ImGuiSelectableFlags_AllowOverlap, ImVec2(rowW - catW - S(10), 0))) {
                selected = i;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) apply(i);
            }
            ImGui::PushFont(Theme::Small);
            UI::TextFit(ImGui::GetWindowDrawList(), ImVec2(rowPos.x + rowW - catW, rowPos.y + (ImGui::GetTextLineHeight() - ImGui::GetFontSize()) * 0.5f + S(1)),
                        Theme::Col(Theme::P.textDim), cat, nullptr, catW, Theme::Small);
            ImGui::PopFont();
            ImGui::PopID();
        }
        if (rows.empty()) ImGui::TextDisabled("%s", category == 1 && favs.empty() ? T("No favorites yet - click a star to add one.") : T("No characters match."));
    }
    UI::EndChild();
    if (toggleFav >= 0) {
        std::string m = Game::kSkins[toggleFav].model;
        auto it = std::find(favs.begin(), favs.end(), m);
        if (it == favs.end()) favs.push_back(m); else favs.erase(it);
    }
    ImGui::BeginDisabled(selected < 0);
    char btn[96];
    snprintf(btn, sizeof(btn), T("Play as %s###skinbtn"), selected >= 0 ? SkinName(Game::kSkins[selected]) : "");
    if (UI::Button(selected >= 0 ? btn : T("Pick a character"), ImVec2(-1, 0), UI::Primary) && selected >= 0) apply(selected);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", T("Weapons, health and armour come with you, and the main character gets his clothes back when you return. Double-clicking a name works too."));
}

// ---------------------------------------------------------------------------
// Teleport
// ---------------------------------------------------------------------------
static bool ParseFloat(const char* s, float* out) { return *s && sscanf(s, "%f", out) == 1; }

static void TabTeleport()
{
    using namespace Theme;
    float sp = ImGui::GetStyle().ItemSpacing.x;

    SectionTitle(T("Waypoint"));
    if (UI::Button(T("Teleport to waypoint"), ImVec2(-1, 0), UI::Primary)) Features::Queue(Game::TeleportToWaypoint);
    UI::Hint(T("Mark a spot on the map in the pause menu first. If you're driving, your vehicle comes with you."));

    SectionTitle(T("Saved locations"));
    ImGui::TextDisabled(T("Position: %.1f, %.1f, %.1f"), g_live.x, g_live.y, g_live.z);
    static char name[48] = "";
    float saveW = std::max(ImGui::CalcTextSize(T("Save here")).x + S(36), S(120));
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - saveW - sp);
    bool enter = UI::InputTextWithHint("##locname", T("Location name"), name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (UI::Button(T("Save here"), ImVec2(-1, 0)) || enter) {
        std::string n = name;
        while (!n.empty() && n.back() == ' ') n.pop_back();
        if (n.empty()) Notify("%s", T("Type a name first"));
        else { Locations::Add(n, g_live.x, g_live.y, g_live.z, g_live.heading); Notify(T("Saved '%s'"), n.c_str()); name[0] = 0; }
    }
    const auto& list = Locations::All();
    if (list.empty()) ImGui::TextDisabled("%s", T("No saved locations yet."));
    int remove = -1;
    float goW = std::max(ImGui::CalcTextSize(T("Go")).x + S(32), S(90));
    float delW = ImGui::GetFrameHeight();
    for (int i = 0; i < (int)list.size(); ++i) {
        const Locations::Location& l = list[i];
        ImGui::PushID(i);
        float textW = ImGui::GetContentRegionAvail().x - goW - delW - sp * 2;
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = ImGui::GetFrameHeight();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        UI::TextFit(dl, ImVec2(p.x, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f), Col(P.text), l.name.c_str(), nullptr, textW);
        ImGui::Dummy(ImVec2(textW, h));
        ImGui::SameLine();
        if (UI::Button(T("Go"), ImVec2(goW, 0))) {
            Locations::Location c = l;
            Features::Queue([c] { Game::TeleportTo(c.x, c.y, c.z, true, c.heading); });
        }
        ImGui::SameLine();
        if (UI::IconButton("##del", Icons::Close, delW)) remove = i;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Delete"));
        ImGui::PopID();
    }
    if (remove >= 0) { Notify(T("Deleted '%s'"), list[remove].name.c_str()); Locations::Remove(remove); }

    SectionTitle(T("Coordinates"));
    static char cx[16] = "", cy[16] = "", cz[16] = "";
    float tw = (ImGui::GetContentRegionAvail().x - sp * 2) / 3;
    ImGui::SetNextItemWidth(tw); UI::InputTextWithHint("##cx", "X", cx, sizeof(cx), ImGuiInputTextFlags_CharsScientific);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(tw); UI::InputTextWithHint("##cy", "Y", cy, sizeof(cy), ImGuiInputTextFlags_CharsScientific);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1); UI::InputTextWithHint("##cz", "Z", cz, sizeof(cz), ImGuiInputTextFlags_CharsScientific);
    UI::Hint(T("Leave Z empty to land on the ground."));
    if (UI::Button(T("Use my position"), ImVec2(HalfWidth(), 0))) {
        snprintf(cx, sizeof(cx), "%.1f", g_live.x); snprintf(cy, sizeof(cy), "%.1f", g_live.y); snprintf(cz, sizeof(cz), "%.1f", g_live.z);
    }
    ImGui::SameLine();
    if (UI::Button(T("Teleport there"), ImVec2(-1, 0), UI::Primary)) {
        float x, y, z = 0;
        if (!ParseFloat(cx, &x) || !ParseFloat(cy, &y)) Notify("%s", T("Type X and Y first"));
        else {
            bool exact = ParseFloat(cz, &z);
            Features::Queue([x, y, z, exact] { Game::TeleportTo(x, y, z, exact, -1); });
        }
    }
}

// ---------------------------------------------------------------------------
// World
// ---------------------------------------------------------------------------
static void TabWorld()
{
    SectionTitle(T("Time"));
    ImGui::Text(T("Time %02d:%02d"), g_live.hour, g_live.minute);
    int hour = g_live.hour;
    ImGui::SetNextItemWidth(-1);
    if (UI::SliderInt("##hour", &hour, 0, 23, "%02d:00")) Features::Queue([hour] { Game::SetTime(hour, 0); });
    UI::Register(T("Time"));
    static const struct { const char* name; int hour; } kTimes[] = { { "Morning", 8 }, { "Noon", 12 }, { "Evening", 19 }, { "Midnight", 0 } };
    float sp = ImGui::GetStyle().ItemSpacing.x;
    float qw = (ImGui::GetContentRegionAvail().x - sp * 3) / 4;
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        int h = kTimes[i].hour;
        if (UI::Button(T(kTimes[i].name), ImVec2(i == 3 ? -1 : qw, 0))) Features::Queue([h] { Game::SetTime(h, 0); });
    }
    Toggle(T("Freeze time"), &g_toggles.freezeTime, T("The clock stops at the time it shows now. Picking a new time moves it there."));

    SectionTitle(T("Weather"));
    for (int i = 0; i < Game::kWeatherCount; ++i) {
        if (i % 2) ImGui::SameLine();
        const Game::WeatherEntry& w = Game::kWeathers[i];
        bool current = g_live.weather == w.id;
        if (UI::Button(T(w.name), ImVec2(i % 2 ? -1 : HalfWidth(), 0), current ? UI::Primary : UI::Secondary)) {
            int id = w.id;
            Features::Queue([id] { Game::SetWeather(id); });
            Notify(T("Weather: %s"), T(w.name));
        }
    }
    Toggle(T("Lock weather"), &g_toggles.lockWeather, T("The weather you pick stays until you turn this off."));

    SectionTitle(T("Game speed"));
    ImGui::SetNextItemWidth(-1);
    UI::SliderFloat("##gamespeed", &g_toggles.gameSpeed, 0.1f, 1.0f, "%.2fx");
    UI::Register(T("Game speed"));
    static const struct { const char* name; float v; } kSpeeds[] = { { "Normal", 1.0f }, { "Slow", 0.5f }, { "Very slow", 0.2f } };
    float sw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3;
    for (int i = 0; i < 3; ++i) {
        if (i) ImGui::SameLine();
        if (UI::Button(T(kSpeeds[i].name), ImVec2(i == 2 ? -1 : sw, 0))) g_toggles.gameSpeed = kSpeeds[i].v;
    }
    Toggle(T("Slow motion while aiming"), &g_toggles.aimSlowmo, T("Time slows down while you hold the right mouse button on foot."));
    UI::BeginSub(g_toggles.aimSlowmo);
    ImGui::SetNextItemWidth(-1);
    UI::SliderFloat("##aimspeed", &g_toggles.aimSpeed, 0.1f, 1.0f, T("Aiming speed %.2fx"));
    UI::Register(T("Aiming speed"));
    UI::EndSub();

    SectionTitle(T("Traffic & people"));
    struct DensityRow { const char* label; float* v; };
    const DensityRow rows[] = { { "Traffic", &g_toggles.trafficDensity }, { "Pedestrians", &g_toggles.pedDensity }, { "Parked cars", &g_toggles.parkedDensity } };
    float labelW = 0;
    for (const auto& r : rows) labelW = std::max(labelW, ImGui::CalcTextSize(T(r.label)).x);
    for (const auto& r : rows) {
        ImGui::PushID(r.label);
        float x0 = ImGui::GetCursorPosX();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(T(r.label));
        ImGui::SameLine(x0 + labelW + S(12));
        float pct = *r.v * 100.0f;
        ImGui::SetNextItemWidth(-1);
        if (UI::SliderFloat("##d", &pct, 0.0f, 100.0f, "%.0f%%")) *r.v = pct / 100.0f;
        UI::Register(T(r.label));
        ImGui::PopID();
    }
    if (UI::Button(T("Empty streets"), ImVec2(HalfWidth(), 0))) g_toggles.trafficDensity = g_toggles.pedDensity = g_toggles.parkedDensity = 0.0f;
    UI::Hint(T("No traffic, pedestrians or parked cars. Cars and people already around stay until they leave."));
    ImGui::SameLine();
    if (UI::Button(T("Normal amount"), ImVec2(-1, 0))) g_toggles.trafficDensity = g_toggles.pedDensity = g_toggles.parkedDensity = 1.0f;

    SectionTitle(T("Clear area"));
    {
        ImGui::BeginDisabled(!g_live.inGame);
        float tw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3;
        if (UI::Button(T("Remove cars"), ImVec2(tw, 0))) Features::Queue([] { Game::ClearArea(Game::kClearCars); });
        UI::Hint(T("Removes the vehicles within 80 m of you."));
        ImGui::SameLine();
        if (UI::Button(T("Remove people"), ImVec2(tw, 0))) Features::Queue([] { Game::ClearArea(Game::kClearPeople); });
        UI::Hint(T("Removes the people within 80 m of you."));
        ImGui::SameLine();
        if (UI::Button(T("Remove police"), ImVec2(-1, 0))) Features::Queue([] { Game::ClearArea(Game::kClearPolice); });
        UI::Hint(T("Removes the police officers within 80 m of you."));
        ImGui::EndDisabled();
    }

    SectionTitle(T("Islands"));
    if (g_live.islands < 0) {
        ImGui::TextDisabled("%s", T("Every island is open in this episode."));
    } else if (g_live.islands >= Game::kIslandCount) {
        ImGui::TextDisabled("%s", T("All islands are open."));
    } else {
        ImGui::TextWrapped(T("Islands opened by the story: %d of %d"), g_live.islands, Game::kIslandCount);
        if (UI::Button(T("Open all islands"), ImVec2(-1, 0), UI::Primary)) {
            Features::Queue(Game::OpenIslands);
            Notify("%s", T("All islands are open"));
        }
        UI::Register(T("Open all islands"));
        UI::Hint(T("No more bridge roadblocks or 6-star wanted level on the locked islands. Like the story unlock, it stays when you save the game."));
    }

    SectionTitle(T("Screenshots"));
    if (ImGui::BeginTable("##shots", 2)) {
        ImGui::TableNextColumn(); Toggle(T("Hide HUD"), &g_toggles.hideHud, T("Hides money, weapon, health and messages. Back on its own when you restart the game."));
        ImGui::TableNextColumn(); Toggle(T("Hide radar"), &g_toggles.hideRadar, T("Hides the minimap. Back on its own when you restart the game."));
        ImGui::EndTable();
    }
}

// ---------------------------------------------------------------------------
// Combat
// ---------------------------------------------------------------------------
static void TabCombat()
{
    SectionTitle(T("Silent aimbot"));
    Toggle(T("Silent aimbot"), &g_toggles.aimbot, T("While you aim a gun (right mouse button) or shoot from a vehicle, your shots hit the target nearest the crosshair. The camera stays where you point it."));
    UI::BeginSub(g_toggles.aimbot);
    ImGui::SetNextItemWidth(-1);
    UI::SliderFloat("##aimfov", &g_toggles.aimFov, 2.0f, 45.0f, T("Aim area %.0f degrees"));
    UI::Register(T("Aim area"));
    UI::Hint(T("How far from the crosshair a target can be."));
    ImGui::SetNextItemWidth(-1);
    UI::SliderFloat("##aimdist", &g_toggles.aimDist, 20.0f, 300.0f, T("Range %.0f m"));
    UI::Register(T("Range"));

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(T("Aim at:"));
    ImGui::SameLine();
    float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (UI::Button(T("Head"), ImVec2(bw, 0), g_toggles.aimBone == 0 ? UI::Primary : UI::Secondary)) g_toggles.aimBone = 0;
    ImGui::SameLine();
    if (UI::Button(T("Body"), ImVec2(-1, 0), g_toggles.aimBone == 1 ? UI::Primary : UI::Secondary)) g_toggles.aimBone = 1;
    UI::Register(T("Aim at"));

    if (ImGui::BeginTable("##aimwho", 2)) {
        ImGui::TableNextColumn(); Toggle(T("Enemies"), &g_toggles.aimEnemies, T("Mission enemies (red on the map) and anyone who hurt you."));
        ImGui::TableNextColumn(); Toggle(T("Police"), &g_toggles.aimCops, T("Police officers and NOOSE."));
        ImGui::TableNextColumn(); Toggle(T("Everyone else"), &g_toggles.aimOthers, T("People on the street. Partners and bodyguards are never targets."));
        ImGui::TableNextColumn(); Toggle(T("Only visible targets"), &g_toggles.aimVisible, T("Skips people behind walls."));
        ImGui::TableNextColumn(); Toggle(T("Show aim area"), &g_toggles.aimCircle, T("Draws the aim area as a circle around the crosshair while you aim. It lights up when a target is in it."));
        ImGui::EndTable();
    }
    UI::EndSub();

    SectionTitle(T("ESP"));
    Toggle(T("ESP"), &g_toggles.esp, T("Shows the people around you through walls: enemies red, police blue, partners green, everyone else white. Dimmer when you can't see them."));
    UI::BeginSub(g_toggles.esp);
    if (ImGui::BeginTable("##espwho", 2)) {
        ImGui::TableNextColumn(); Toggle(T("Enemies"), &g_toggles.espEnemies, T("Mission enemies (red on the map) and anyone who hurt you."));
        ImGui::TableNextColumn(); Toggle(T("Police"), &g_toggles.espCops, T("Police officers and NOOSE."));
        ImGui::TableNextColumn(); Toggle(T("Everyone else"), &g_toggles.espOthers, T("People on the street."));
        ImGui::TableNextColumn(); Toggle(T("Partners"), &g_toggles.espFriends, T("Mission partners, bodyguards and people following you."));
        ImGui::TableNextColumn(); Toggle(T("Box corners"), &g_toggles.espBox, T("Corners of a box around each person."));
        ImGui::TableNextColumn(); Toggle(T("Health bar"), &g_toggles.espHealth, T("A bar beside the box: green full, red nearly dead."));
        ImGui::TableNextColumn(); Toggle(T("Distance"), &g_toggles.espDistance, T("How far away each person is, under the box."));
        ImGui::TableNextColumn(); Toggle(T("Snap lines"), &g_toggles.espLines, T("Lines from the bottom of the screen to each person."));
        ImGui::EndTable();
    }
    ImGui::SetNextItemWidth(-1);
    UI::SliderFloat("##esprange", &g_toggles.espRange, 20.0f, 500.0f, T("ESP range %.0f m"));
    UI::Register(T("ESP range"));
    UI::EndSub();
}

// ---------------------------------------------------------------------------
// Missions
// ---------------------------------------------------------------------------
static void TabMissions()
{
    SectionTitle(T("Current mission"));
    const char* name = Game::MissionName();
    if (*name) ImGui::Text(T("Mission script: %s"), name);
    else ImGui::TextDisabled("%s", T("No mission running."));

    SectionTitle(T("Help"));
    ImGui::BeginDisabled(!g_live.inGame);
    if (UI::Button(T("Teleport to objective"), ImVec2(HalfWidth(), 0))) Features::Queue(Game::TeleportToObjective);
    UI::Hint(T("Takes you to the mission's destination on the map, or to the person or car you have to reach."));
    ImGui::SameLine();
    if (UI::Button(T("Kill mission enemies"), ImVec2(-1, 0))) Features::Queue(Game::KillMissionEnemies);
    UI::Hint(T("Kills everyone with a red marker on the map, including the people in red-marked cars."));
    auto report = [](Game::MissionResult r, const char* done, const char* unsupported) {
        Features::NotifyPush(r == Game::MissionResult::Done ? done : r == Game::MissionResult::NoMission ? T("No mission running.") : unsupported);
    };
    if (UI::Button(T("Pass mission"), ImVec2(HalfWidth(), 0)))
        Features::Queue([report] { report(Game::MissionPass(), T("Mission passed"), T("This mission can't be passed from the menu")); });
    UI::Hint(T("Completes the current story mission the way the game does, with its reward and story progress. Not every mission supports it."));
    ImGui::SameLine();
    if (UI::Button(T("Fail mission"), ImVec2(-1, 0)))
        Features::Queue([report] { report(Game::MissionFail(), T("Mission failed"), T("This mission can't be failed from the menu")); });
    UI::Hint(T("Ends the current mission as failed, as if you had died, but you stay where you are."));
    ImGui::EndDisabled();
    if (ImGui::BeginTable("##mtoggles", 2)) {
        ImGui::TableNextColumn(); Toggle(T("Invincible friendlies"), &g_toggles.friendliesGod, T("Your mission partners (blue or green on the map, or riding in your car) and the people following you can't be hurt."));
        ImGui::EndTable();
    }

    SectionTitle(T("Replay a mission"));
    static std::vector<std::string> titles;
    static std::string status;
    static int replaySel = 0;
    Game::ReplayTitles(titles, status);
    if (g_live.episode != 0) {
        ImGui::TextDisabled("%s", T("Mission replay is for GTA IV's story only"));
    } else if (titles.empty()) {
        ImGui::TextDisabled("%s", T("Loading the mission list..."));
    } else {
        replaySel = std::clamp(replaySel, 0, (int)titles.size() - 1);
        auto title = [](void*, int i) -> const char* { return titles[i].c_str(); };
        ImGui::SetNextItemWidth(-1);
        UI::Combo("##replay", &replaySel, title, nullptr, (int)titles.size(), 12);
        UI::Register(T("Mission to replay"));
        Toggle(T("Keep story progress"), &g_toggles.replayKeepStory,
               T("After the replay the story is put back as it was, whether you pass or fail. Off: passing it counts for the story (can mix up the order of missions)."));
        ImGui::BeginDisabled(!g_live.inGame || Game::ReplayBusy());
        if (UI::Button(T("Start mission"), ImVec2(-1, 0))) {
            int i = replaySel;
            bool keep = g_toggles.replayKeepStory;
            Features::Queue([i, keep] { Game::StartReplay(i, keep); });
        }
        UI::Hint(T("Starts the chosen story mission right away, also one you've already done."));
        ImGui::EndDisabled();
        if (!status.empty()) ImGui::TextDisabled("%s", status.c_str());
    }
}

static void TabSettings()
{
    if (!UI::BeginChild("##setscroll")) { UI::EndChild(); return; }
    ConfigSection();

    SectionTitle(T("Interface"));
    const char* langs[] = { "English", "Polski" };
    ImGui::SetNextItemWidth(-1);
    UI::Combo("##lang", &g_toggles.language, langs, 2);
    UI::Register(T("Language"));
    SliderF("##scale", &g_toggles.textScale, 0.7f, 2.0f, T("Text scale %.2f"));
    SliderF("##alpha", &g_toggles.opacity, 0.4f, 1.0f, T("Opacity %.2f"));
    AccentPicker();
    UI::Register(T("Accent colour"));
    if (ImGui::BeginTable("##look", 2)) {
        ImGui::TableNextColumn(); Toggle(T("Animations"), &g_toggles.animations, T("Smooth movement for switches, pages and the menu itself."));
        ImGui::TableNextColumn(); Toggle(T("Frosted glass"), &g_toggles.blur, T("Blurs the game behind the menu. Turn it off if the menu costs you frames."));
        ImGui::EndTable();
    }

    SectionTitle(T("Keys"));
    Keybind(T("Open menu"), &g_toggles.menuKey);
    Keybind(T("Noclip"), &g_toggles.noclipKey, true);
    Keybind(T("Vehicle boost"), &g_toggles.boostKey, true);
    Keybind(T("Fall over"), &g_toggles.ragdollKey, true);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", T("While choosing a key, Escape cancels and Backspace removes it (the menu key always needs one)."));
    ImGui::PopStyleColor();

    SectionTitle(T("Updates"));
    UI::Checkbox(T("Tell me when a new version is out"), &g_toggles.updateNotify);
    UI::BeginSub(g_toggles.updateNotify);
    UI::Checkbox(T("Check every 30 minutes while playing"), &g_toggles.updatePeriodic);
    UI::EndSub();
    if (Update::Available()) {
        ImGui::TextColored(Theme::P.accent, T("Version %s is available (you have %s)."), Update::Latest().c_str(), RIFFED_VERSION);
        if (UI::Button(T("Open download page"), ImVec2(-1, 0))) Update::OpenReleasePage();
    } else {
        ImGui::TextDisabled(T("RiffedMenu IV %s"), RIFFED_VERSION);
    }

    SectionTitle(T("Reset"));
    if (UI::Button(T("Reset to defaults"), ImVec2(HalfWidth(), 0))) ImGui::OpenPopup("###resetconfirm");
    ImGui::SameLine();
    if (UI::Button(T("Clear everything"), ImVec2(-1, 0))) ImGui::OpenPopup("###clearconfirm");

    auto confirm = [](const char* id, const char* heading, const char* question, const char* detail, const char* action, auto run) {
        char title[96];
        snprintf(title, sizeof(title), "%s###%s", heading, id);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) return;
        ImGui::TextUnformatted(question);
        ImGui::TextDisabled("%s", detail);
        ImGui::Spacing();
        float w = std::max(ImGui::GetFontSize() * 8, std::max(ImGui::CalcTextSize(action).x, ImGui::CalcTextSize(T("Cancel")).x) + S(28));
        if (UI::Button(action, ImVec2(w, 0))) { run(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (UI::Button(T("Cancel"), ImVec2(w, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    };
    confirm("resetconfirm", T("Reset to defaults"), T("Turn every option back to its default?"),
            T("Your saved configs, favorites, locations and language stay."), T("Reset"), [] {
        Config::ResetOptions();
        Notify("%s", T("Settings reset to defaults"));
    });
    confirm("clearconfirm", T("Clear everything"), T("Put RiffedMenu IV back as if it was just installed?"),
            T("This deletes all your settings, favorites, saved locations and configs. It can't be undone."), T("Clear everything"), [] {
        Config::FactoryReset();
        Locations::Clear();
        g_cfgDirty = true;
        g_cfgSelected.clear();
        g_resetLayout = true;
        Notify("%s", T("Everything cleared"));
    });

    SectionTitle(T("Diagnostics"));
    ImGui::Text(T("ScriptHook: %s"), SH::Loaded() ? (g_live.scriptHook ? T("running") : T("waiting for the game")) : T("not available"));
    ImGui::Text(T("In game: %s"), g_live.inGame ? T("yes") : T("no"));
    ImGui::Text(T("Game ticks: %u"), g_live.ticks);
    ImGui::Text(T("FPS: %.0f"), ImGui::GetIO().Framerate);
    ImGui::Text(T("Menu build: %s"), __DATE__ " " __TIME__);
    {
        static double at = -10;
        static bool ok[6] = {};
        if (ImGui::GetTime() - at > 1.0) {
            at = ImGui::GetTime();
            std::vector<Mem::ScriptThread> th;
            ok[0] = Mem::PedPool(); ok[1] = Mem::VehiclePool(); ok[2] = Mem::CamPool();
            ok[3] = Mem::Threads(th) && !th.empty(); ok[4] = Mem::Globals(); ok[5] = Mem::WeaponInfoOk();
        }
        static const char* const names[6] = { "characters", "vehicles", "cameras", "scripts", "story variables", "weapons" };
        std::string missing;
        for (int i = 0; i < 6; ++i) if (!ok[i]) { if (!missing.empty()) missing += ", "; missing += T(names[i]); }
        if (missing.empty()) ImGui::TextWrapped("%s", T("Game memory: everything found"));
        else ImGui::TextWrapped(T("Game memory: not found: %s"), missing.c_str());
    }
    ImGui::TextWrapped(T("Log: %sRiffedMenuIV.log"), GameDir().c_str());
    UI::EndChild();
}

// ---------------------------------------------------------------------------
// Menu shell: frosted panel, sidebar, header with search, animated pages.
// ---------------------------------------------------------------------------
bool Menu::IsOpen() { return g_open; }
void Menu::Toggle() { g_open = !g_open; Log("Menu %s", g_open ? "opened" : "closed"); }

struct Page { const char* name; Icons::Id icon; void (*draw)(); bool needsGame; };
static const Page kPages[] = {
    { "Player",   Icons::Player,   TabPlayer,   true },
    { "Vehicle",  Icons::Vehicle,  TabVehicle,  true },
    { "Weapons",  Icons::Weapons,  TabWeapons,  true },
    { "Combat",   Icons::Combat,   TabCombat,   true },
    { "Outfit",   Icons::Outfit,   TabOutfit,   true },
    { "Teleport", Icons::Teleport, TabTeleport, true },
    { "Missions", Icons::Missions, TabMissions, true },
    { "World",    Icons::World,    TabWorld,    true },
    { "Settings", Icons::Settings, TabSettings, false },
};
static const int kPageCount = IM_ARRAYSIZE(kPages);

static int   g_page = 0;
static float g_pageAnim = 1.0f;
static char  g_search[64] = "";
static int   g_indexLang = -1;
static bool  g_homeValid = false;
static ImVec2 g_home;

static void GoTo(int page)
{
    if (page == g_page) return;
    g_page = page;
    g_pageAnim = 0.0f;
}

// Runs every page once, invisibly, so the search can find options on pages that aren't open.
static void BuildIndex()
{
    UI::ClearIndex();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(S(720), S(900)));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.0f);
    ImGuiWindowFlags f = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus |
                         ImGuiWindowFlags_NoBackground;
    if (ImGui::Begin("##riffed_index", nullptr, f)) {
        for (int i = 0; i < kPageCount; ++i) {
            UI::IndexBegin(i);
            ImGui::PushID(i);
            if (UI::BeginChild("##ip", ImVec2(S(700), S(4000)))) kPages[i].draw();
            UI::EndChild();
            ImGui::PopID();
            UI::IndexEnd();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    g_indexLang = g_toggles.language;
}

static void DrawSearchResults()
{
    using namespace Theme;
    std::vector<const UI::Entry*> hits;
    for (const UI::Entry& e : UI::Index())
        if (ContainsI(e.label.c_str(), g_search) || ContainsI(e.section.c_str(), g_search)) hits.push_back(&e);
    std::stable_sort(hits.begin(), hits.end(), [](const UI::Entry* a, const UI::Entry* b) { return a->page < b->page; });
    if (hits.empty()) { ImGui::TextDisabled("%s", T("No matches")); return; }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    int lastPage = -1;
    for (size_t i = 0; i < hits.size() && i < 200; ++i) {
        const UI::Entry& e = *hits[i];
        if (e.page != lastPage) {
            lastPage = e.page;
            ImGui::Dummy(ImVec2(0, S(4)));
            ImVec2 p = ImGui::GetCursorScreenPos();
            Icons::Draw(dl, kPages[e.page].icon, ImVec2(p.x + S(9), p.y + S(9)), S(16), Col(P.accent));
            ImGui::PushFont(Heading);
            dl->AddText(ImVec2(p.x + S(26), p.y), Col(P.accent), Upper(T(kPages[e.page].name)));
            ImGui::Dummy(ImVec2(0, ImGui::GetFontSize()));
            ImGui::PopFont();
        }
        ImGui::PushID((int)i);
        float w = ImGui::GetContentRegionAvail().x, h = S(36);
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##hit", ImVec2(w, h))) {
            GoTo(e.page);
            UI::FocusOn(e.page, e.label);
            g_search[0] = 0;
        }
        float hv = UI::Anim(ImGui::GetItemID(), ImGui::IsItemHovered() ? 1.0f : 0.0f);
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), Col(Mix(P.card, Alpha(P.accent, 0.16f), hv)), S(9));
        float labelW = e.section.empty() ? w - S(28) : (w - S(28)) * 0.58f;
        float ty = p.y + (h - ImGui::GetFontSize()) * 0.5f;
        UI::TextFit(dl, ImVec2(p.x + S(14), ty), Col(P.text), e.label.c_str(), nullptr, labelW);
        if (!e.section.empty()) {
            ImGui::PushFont(Small);
            float sw = w - S(28) - labelW - S(12);
            float tw = std::min(ImGui::CalcTextSize(e.section.c_str()).x, sw);
            UI::TextFit(dl, ImVec2(p.x + w - S(14) - tw, p.y + (h - ImGui::GetFontSize()) * 0.5f), Col(P.textMuted), e.section.c_str(), nullptr, sw);
            ImGui::PopFont();
        }
        ImGui::PopID();
    }
}

static float SidebarWidth()
{
    float w = 0;
    for (const Page& p : kPages) w = std::max(w, ImGui::CalcTextSize(T(p.name)).x);
    w += S(78);
    ImGui::PushFont(Theme::Small);                     // room for the subtitle under the logo too
    w = std::max(w, ImGui::CalcTextSize(T("GTA IV trainer")).x + S(44));
    ImGui::PopFont();
    ImGui::PushFont(Theme::Title);
    w = std::max(w, ImGui::CalcTextSize("RiffedMenu IV").x + S(36));
    ImGui::PopFont();
    return std::clamp(w, S(176), S(260));
}

static void DrawPanel(ImDrawList* dl, ImVec2 a, ImVec2 b, float sideW)
{
    using namespace Theme;
    const float R = S(18);
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    dl->PushClipRectFullScreen();
    for (int i = 1; i <= 7; ++i) {                     // drop shadow, a little lower than the panel
        float e = S(2.5f) * i;
        dl->AddRect(ImVec2(a.x - e, a.y - e + S(8)), ImVec2(b.x + e, b.y + e + S(8)), Col(P.shadow, 0.07f * (8 - i) / 7.0f), R + e, 0, S(2.8f));
    }
    for (int i = 1; i <= 5; ++i) {                     // soft accent glow
        float e = S(1.6f) * i;
        dl->AddRect(ImVec2(a.x - e, a.y - e), ImVec2(b.x + e, b.y + e), Col(P.accent, 0.045f * (6 - i) / 5.0f), R + e, 0, S(2.0f));
    }
    Blur::Request();
    float tint = g_toggles.opacity;
    if (void* tex = Blur::Texture()) {
        dl->AddImageRounded((ImTextureID)tex, a, b, ImVec2(a.x / ds.x, a.y / ds.y), ImVec2(b.x / ds.x, b.y / ds.y), Col(ImVec4(1, 1, 1, 1)), R);
        tint *= 0.78f;                                 // let the frosted glass show through
    }
    dl->AddRectFilled(a, b, Col(P.panel, tint), R);
    dl->AddRectFilled(a, ImVec2(a.x + sideW, b.y), Col(P.sidebar), R, ImDrawFlags_RoundCornersLeft);
    dl->AddLine(ImVec2(a.x + sideW, a.y + S(16)), ImVec2(a.x + sideW, b.y - S(16)), Col(P.hairline), 1.0f);
    dl->AddRect(a, b, Col(ImVec4(1, 1, 1, 0.09f)), R, 0, 1.0f);
    dl->AddLine(ImVec2(a.x + R, a.y + 0.5f), ImVec2(b.x - R, a.y + 0.5f), Col(ImVec4(1, 1, 1, 0.10f)), 1.0f);
    for (int i = 0; i < 3; ++i) {                      // resize grip
        float o = S(6) + i * S(4);
        dl->AddLine(ImVec2(b.x - o, b.y - S(5)), ImVec2(b.x - S(5), b.y - o), Col(P.textDim, 0.6f), 1.0f);
    }
    dl->PopClipRect();
}

static void DrawSidebar(ImDrawList* dl, ImVec2 a, ImVec2 b, float sideW)
{
    using namespace Theme;
    ImGui::PushFont(Title);
    UI::TextFit(dl, ImVec2(a.x + S(20), a.y + S(18)), Col(P.accent), "RiffedMenu IV", nullptr, sideW - S(32), Title);
    float titleH = ImGui::GetFontSize();
    ImGui::PopFont();
    // Subtitle wraps onto a second line rather than being cut when the sidebar can't grow enough.
    const char* sub = T("GTA IV trainer");
    float wrapW = sideW - S(36);
    ImVec2 subSize = Small->CalcTextSizeA(Small->FontSize, FLT_MAX, wrapW, sub);
    dl->AddText(Small, Small->FontSize, ImVec2(a.x + S(21), a.y + S(18) + titleH), Col(P.textMuted), sub, nullptr, wrapW);

    const float top = a.y + S(28) + titleH + subSize.y + S(14);
    const float itemH = std::clamp((b.y - S(34) - top) / kPageCount - S(4), S(26), S(40));
    static float indY = -1;
    float wantY = top + g_page * (itemH + S(4));
    if (indY < 0) indY = wantY;
    UI::Ease(indY, wantY, 16.0f);
    ImVec2 ia(a.x + S(10), indY), ib(a.x + sideW - S(10), indY + itemH);
    dl->AddRectFilled(ia, ib, Col(P.accent, 0.15f), S(10));
    dl->AddRectFilled(ImVec2(ia.x, ia.y + S(9)), ImVec2(ia.x + S(3), ib.y - S(9)), Col(P.accent), S(2));

    for (int i = 0; i < kPageCount; ++i) {
        ImVec2 p(a.x + S(10), top + i * (itemH + S(4)));
        if (p.y + itemH > b.y - S(34)) break;
        ImGui::SetCursorScreenPos(p);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##nav", ImVec2(sideW - S(20), itemH))) { GoTo(i); g_search[0] = 0; }
        bool hov = ImGui::IsItemHovered();
        float hv = UI::Anim(ImGui::GetItemID(), hov ? 1.0f : 0.0f);
        ImGui::PopID();
        bool cur = i == g_page && !g_search[0];
        if (!cur && hv > 0.01f) dl->AddRectFilled(p, ImVec2(p.x + sideW - S(20), p.y + itemH), Col(ImVec4(1, 1, 1, 0.045f * hv)), S(10));
        ImVec4 col = cur ? P.accentHi : Mix(P.textMuted, P.text, hv);
        Icons::Draw(dl, kPages[i].icon, ImVec2(p.x + S(22), p.y + itemH * 0.5f), S(18), Col(col));
        const char* name = T(kPages[i].name);
        float maxW = sideW - S(20) - S(50);
        if (UI::TextFit(dl, ImVec2(p.x + S(42), p.y + (itemH - ImGui::GetFontSize()) * 0.5f), Col(cur ? P.text : col), name, nullptr, maxW) && hov)
            ImGui::SetTooltip("%s", name);
    }
    ImGui::PushFont(Small);
    char ver[32];
    snprintf(ver, sizeof(ver), "v%s", RIFFED_VERSION);
    dl->AddText(ImVec2(a.x + S(20), b.y - S(14) - ImGui::GetFontSize()), Col(P.textDim), ver);
    ImGui::PopFont();
}

static void DrawMenu(float openT)
{
    using namespace Theme;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float ease = 1.0f - powf(1.0f - openT, 3.0f);
    const float sideW = SidebarWidth();

    if (g_search[0] && (UI::Index().empty() || g_indexLang != g_toggles.language)) BuildIndex();

    ImGuiCond layoutCond = g_resetLayout ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
    ImVec2 defPos(vp->WorkPos.x + S(60), vp->WorkPos.y + S(60));
    ImGui::SetNextWindowSize(ImVec2(S(860), S(640)), layoutCond);
    if (g_resetLayout) { ImGui::SetNextWindowPos(defPos, ImGuiCond_Always); g_homeValid = false; }
    g_resetLayout = false;
    if (openT < 0.999f) {                            // slide in and out from a little lower
        if (!g_homeValid) {
            ImGuiWindow* w = ImGui::FindWindowByName("RiffedMenuIV");
            g_home = w ? w->Pos : defPos;
            g_homeValid = true;
        }
        ImGui::SetNextWindowPos(ImVec2(g_home.x, g_home.y + (1.0f - ease) * S(22)), ImGuiCond_Always);
    } else {
        g_homeValid = false;
        ImGui::SetNextWindowPos(defPos, ImGuiCond_FirstUseEver);
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(sideW + S(460), S(520)), ImVec2(FLT_MAX, FLT_MAX));

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground;
    if (!g_open) flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ease);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool visible = ImGui::Begin("RiffedMenuIV", nullptr, flags);
    ImGui::PopStyleVar();
    if (!visible) { ImGui::End(); ImGui::PopStyleVar(); return; }

    ImGuiWindow* win = ImGui::GetCurrentWindow();
    ImVec2 a = win->Pos, b(a.x + win->Size.x, a.y + win->Size.y);
    ImDrawList* dl = win->DrawList;
    DrawPanel(dl, a, b, sideW);
    DrawSidebar(dl, a, b, sideW);

    // Header: page title, status, search, close.
    const float x0 = a.x + sideW + S(26), x1 = b.x - S(22);
    const bool searching = g_search[0] != 0;
    float closeW = S(30), searchW = std::clamp((x1 - x0) * 0.4f, S(170), S(300));
    ImGui::SetCursorScreenPos(ImVec2(x1 - closeW, a.y + S(20)));
    if (UI::IconButton("##close", Icons::Close, closeW)) { g_open = false; Config::AutoSave(); }
    ImGui::SetCursorScreenPos(ImVec2(x1 - closeW - S(10) - searchW, a.y + S(20) + (closeW - ImGui::GetFrameHeight()) * 0.5f));
    ImGui::SetNextItemWidth(searchW);
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F)) ImGui::SetKeyboardFocusHere();
    UI::SearchBox("##search", T("Search features"), g_search, sizeof(g_search));

    float titleMaxW = x1 - closeW - S(24) - searchW - x0;
    ImGui::PushFont(Title);
    const char* title = searching ? T("Search") : T(kPages[g_page].name);
    UI::TextFit(dl, ImVec2(x0, a.y + S(16)), Col(P.text), Upper(title), nullptr, titleMaxW, Title);
    float titleH = ImGui::GetFontSize();
    ImGui::PopFont();
    ImGui::PushFont(Small);
    const char* status = nullptr;
    ImVec4 statusCol = P.warning;
    if (!SH::Loaded()) { status = T("ScriptHook isn't running - game features are off. See the log."); statusCol = P.danger; }
    else if (!g_live.inGame && kPages[g_page].needsGame && !searching) status = T("Load a save to use the trainer.");
    if (status) UI::TextFit(dl, ImVec2(x0, a.y + S(16) + titleH), Col(statusCol), status, nullptr, x1 - x0, Small);
    ImGui::PopFont();

    // Page area
    float top = a.y + S(16) + titleH + S(24);
    ImGui::SetCursorScreenPos(ImVec2(x0 - S(6), top));
    UI::Ease(g_pageAnim, 1.0f, 10.0f);
    float pe = 1.0f - powf(1.0f - g_pageAnim, 3.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(6), S(4)));
    if (UI::BeginChild("##page", ImVec2(b.x - x0 - S(10), b.y - top - S(16)), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoBackground)) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (0.25f + 0.75f * pe));
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (1.0f - pe) * S(14));
        if (searching) {
            DrawSearchResults();
        } else {
            const Page& pg = kPages[g_page];
            UI::SetPage(g_page);
            ImGui::BeginDisabled(pg.needsGame && !g_live.inGame);
            pg.draw();
            ImGui::EndDisabled();
            UI::CloseCards();
        }
        ImGui::PopStyleVar();
    }
    UI::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
    ImGui::PopStyleVar();
}

// The aimbot's aim area around the crosshair (screen centre) while aiming: the angle is turned into
// pixels with the camera's vertical field of view.
static void DrawAimCircle()
{
    if (!g_toggles.aimbot || !g_toggles.aimCircle) return;
    Game::Combat::Overlay o = Game::Combat::GetOverlay();
    if (!o.aiming || o.camFov < 5.0f || o.camFov > 150.0f) return;
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    constexpr float kRad = 0.0174532925f;
    float r = tanf(std::clamp(g_toggles.aimFov, 1.0f, 89.0f) * kRad) / tanf(o.camFov * 0.5f * kRad) * ds.y * 0.5f;
    if (r < 4.0f || r > ds.x) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImVec2 c(ds.x * 0.5f, ds.y * 0.5f);
    ImU32 col = o.locked ? ImGui::GetColorU32(Theme::P.accent) : IM_COL32(255, 255, 255, 150);
    dl->AddCircle(c, r, IM_COL32(0, 0, 0, 110), 96, Theme::S(3.0f));
    dl->AddCircle(c, r, col, 96, Theme::S(1.4f));
}

static void DrawCursor()
{
    using namespace Theme;
    ImGuiIO& io = ImGui::GetIO();
    if (io.MousePos.x < 0) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImVec2 m = io.MousePos;
    float k = S(1.0f);
    if (ImGui::GetMouseCursor() == ImGuiMouseCursor_TextInput) {
        float h = S(9);
        dl->AddLine(ImVec2(m.x, m.y - h), ImVec2(m.x, m.y + h), IM_COL32(0, 0, 0, 200), S(3));
        dl->AddLine(ImVec2(m.x, m.y - h), ImVec2(m.x, m.y + h), IM_COL32(255, 255, 255, 255), S(1.4f));
        return;
    }
    ImVec2 pts[7] = { ImVec2(0, 0), ImVec2(0, 17), ImVec2(4.4f, 13.2f), ImVec2(7.3f, 19.6f), ImVec2(10.1f, 18.4f), ImVec2(7.3f, 12.1f), ImVec2(12.6f, 12.1f) };
    for (ImVec2& p : pts) p = ImVec2(m.x + p.x * k, m.y + p.y * k);
    ImVec2 sh[7];
    for (int i = 0; i < 7; ++i) sh[i] = ImVec2(pts[i].x + S(1.5f), pts[i].y + S(2));
    dl->AddConcavePolyFilled(sh, 7, IM_COL32(0, 0, 0, 90));
    dl->AddConcavePolyFilled(pts, 7, ImGui::GetColorU32(P.text));
    dl->AddPolyline(pts, 7, ImGui::GetColorU32(ImVec4(0.06f, 0.07f, 0.08f, 1)), ImDrawFlags_Closed, S(1.2f));
    dl->AddCircleFilled(ImVec2(m.x + S(3), m.y + S(9)), S(1.6f), ImGui::GetColorU32(P.accent));
}

// A toast once per new version (in game, so it isn't lost on the loading screen).
static void UpdateNotice()
{
    static std::string shown;
    if (!g_toggles.updateNotify || !Update::Available() || !g_live.inGame) return;
    std::string latest = Update::Latest();
    if (latest == shown) return;
    shown = latest;
    Notify(T("RiffedMenu IV %s is available - see Settings"), latest.c_str());
}

void Menu::Render(void*)
{
    g_live = Features::Live();
    UpdateNotice();
    static float openT = 0.0f;
    UI::Ease(openT, g_open ? 1.0f : 0.0f, g_open ? 11.0f : 15.0f);
    Game::Esp::Draw();
    DrawAimCircle();
    if (openT > 0.003f) DrawMenu(openT);
    DrawToasts();
    if (g_open) DrawCursor();
}
