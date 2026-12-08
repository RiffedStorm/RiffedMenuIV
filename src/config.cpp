#include "config.h"
#include "features.h"
#include "log.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>

namespace {

enum class K { Bool, Int, Float, Str, Color };
struct Entry { const char* name; K kind; void* ptr; int size; };

std::vector<Entry>& Table()
{
    static std::vector<Entry> t;
    if (!t.empty()) return t;
    Toggles& g = g_toggles;
    auto B = [&](const char* n, bool& v)  { t.push_back({ n, K::Bool, &v, 0 }); };
    auto I = [&](const char* n, int& v)   { t.push_back({ n, K::Int, &v, 0 }); };
    auto F = [&](const char* n, float& v) { t.push_back({ n, K::Float, &v, 0 }); };

    // Player
    B("godMode", g.godMode); B("neverWanted", g.neverWanted); B("infiniteAmmo", g.infiniteAmmo); I("wantedLevel", g.wantedLevel);
    B("infiniteArmour", g.infiniteArmour); B("neverTired", g.neverTired); B("freezeWanted", g.freezeWanted); I("frozenWanted", g.frozenWanted);
    B("regenHealth", g.regenHealth); B("regenArmour", g.regenArmour); I("regenRate", g.regenRate); F("noclipSpeed", g.noclipSpeed);
    I("bodyguardModel", g.guardModel); B("bodyguardGod", g.guardGod);
    B("drunkWalk", g.drunkWalk); F("drunkLevel", g.drunkLevel);
    // Missions, weapon tuning, aimbot
    B("friendliesGod", g.friendliesGod); B("replayKeepStory", g.replayKeepStory);
    B("rapidFire", g.rapidFire); B("perfectAim", g.perfectAim); B("explodingBullets", g.explodingBullets); F("damageMult", g.damageMult);
    B("aimbot", g.aimbot); F("aimFov", g.aimFov); F("aimDistance", g.aimDist); I("aimBone", g.aimBone);
    B("aimEnemies", g.aimEnemies); B("aimCops", g.aimCops); B("aimOthers", g.aimOthers); B("aimVisible", g.aimVisible); B("aimCircle", g.aimCircle);
    B("esp", g.esp); B("espEnemies", g.espEnemies); B("espCops", g.espCops); B("espOthers", g.espOthers); B("espFriends", g.espFriends);
    B("espBox", g.espBox); B("espHealth", g.espHealth); B("espDistance", g.espDistance); B("espLines", g.espLines); F("espRange", g.espRange);
    B("seatbelt", g.seatbelt); B("stayOnBike", g.stayOnBike); B("ignoredByAll", g.ignoredByAll); B("invisible", g.invisible); B("noDrown", g.noDrown);
    // Vehicle
    B("vehicleGod", g.vehicleGod); B("autoRepair", g.autoRepair); B("spawnInside", g.spawnInside); B("autoFlip", g.autoFlip); B("keepClean", g.keepClean); B("boostKeyOn", g.boostKeyOn); I("headlights", g.headlights); F("headlightBrightness", g.lightBoost); B("safeModel", g.safeModel); B("keepWeaponsBusted", g.keepWeaponsBusted);
    // World
    B("freezeTime", g.freezeTime); I("frozenHour", g.frozenHour); I("frozenMinute", g.frozenMinute);
    B("lockWeather", g.lockWeather); I("lockedWeather", g.lockedWeather); B("aimSlowmo", g.aimSlowmo); F("aimSpeed", g.aimSpeed);
    F("trafficDensity", g.trafficDensity); F("pedDensity", g.pedDensity); F("parkedDensity", g.parkedDensity);   // gameSpeed isn't saved: the game always starts at normal speed
    // Interface
    I("menuKey", g.menuKey); I("noclipKey", g.noclipKey); I("vehicleBoostKey", g.boostKey); I("ragdollKey", g.ragdollKey); F("textScale", g.textScale); F("opacity", g.opacity); I("accent", g.accent);
    B("animations", g.animations); B("blur", g.blur); I("language", g.language); B("updateNotify", g.updateNotify); B("updatePeriodic", g.updatePeriodic);
    return t;
}

bool g_multi = false;
bool g_autoSave = false;
std::string g_autoload, g_current;

std::string ConfigsDir() { return Config::Dir() + "configs\\"; }
std::string PathOf(const std::string& name) { return ConfigsDir() + name + ".ini"; }

bool WriteFile(const std::string& path)
{
    std::ofstream f(path, std::ios::trunc);
    if (!f) { Log("Config: cannot write %s", path.c_str()); return false; }
    f << "# RiffedMenu IV settings\n";
    for (const Entry& e : Table()) {
        f << e.name << '=';
        switch (e.kind) {
        case K::Bool:  f << (*(bool*)e.ptr ? 1 : 0); break;
        case K::Int:   f << *(int*)e.ptr; break;
        case K::Float: f << *(float*)e.ptr; break;
        case K::Str:   f << (char*)e.ptr; break;
        case K::Color: { float* c = (float*)e.ptr; f << c[0] << ' ' << c[1] << ' ' << c[2] << ' ' << c[3]; break; }
        }
        f << '\n';
    }
    f << "favorites=";
    for (size_t i = 0; i < g_toggles.favorites.size(); ++i) f << (i ? "," : "") << g_toggles.favorites[i];   // model names
    f << "\nfavoriteCharacters=";
    for (size_t i = 0; i < g_toggles.favSkins.size(); ++i) f << (i ? "," : "") << g_toggles.favSkins[i];
    f << "\nbodyguardWeapons=";
    for (size_t i = 0; i < g_toggles.guardWeapons.size(); ++i) f << (i ? "," : "") << g_toggles.guardWeapons[i];
    f << '\n';
    return true;
}

bool ReadFile(const std::string& path)
{
    std::ifstream f(path);
    if (!f) return false;
    std::map<std::string, std::string> kv;
    for (std::string line; std::getline(f, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    for (const Entry& e : Table()) {
        auto it = kv.find(e.name);
        if (it == kv.end()) continue;           // keep the current value for options added later
        const char* v = it->second.c_str();
        switch (e.kind) {
        case K::Bool:  *(bool*)e.ptr = atoi(v) != 0; break;
        case K::Int:   *(int*)e.ptr = atoi(v); break;
        case K::Float: *(float*)e.ptr = (float)atof(v); break;
        case K::Str:   strncpy((char*)e.ptr, v, e.size - 1); ((char*)e.ptr)[e.size - 1] = 0; break;
        case K::Color: { float* c = (float*)e.ptr; sscanf(v, "%f %f %f %f", &c[0], &c[1], &c[2], &c[3]); break; }
        }
    }
    if (auto it = kv.find("favorites"); it != kv.end()) {
        g_toggles.favorites.clear();
        std::stringstream ss(it->second);
        for (std::string m; std::getline(ss, m, ',');) if (!m.empty()) g_toggles.favorites.push_back(m);
    }
    if (auto it = kv.find("favoriteCharacters"); it != kv.end()) {
        g_toggles.favSkins.clear();
        std::stringstream ss(it->second);
        for (std::string m; std::getline(ss, m, ',');) if (!m.empty()) g_toggles.favSkins.push_back(m);
    }
    if (auto it = kv.find("bodyguardWeapons"); it != kv.end()) {
        g_toggles.guardWeapons.clear();
        std::stringstream ss(it->second);
        for (std::string m; std::getline(ss, m, ',');) if (int id = atoi(m.c_str()); id > 0) g_toggles.guardWeapons.push_back(id);
    }
    return true;
}

void WriteMeta()
{
    std::ofstream f(Config::Dir() + "riffedmenuiv.meta", std::ios::trunc);
    f << "multi=" << (g_multi ? 1 : 0) << "\nautosave=" << (g_autoSave ? 1 : 0) << "\nautoload=" << g_autoload << "\n";
}

void LoadMeta()
{
    std::ifstream f(Config::Dir() + "riffedmenuiv.meta");
    for (std::string line; std::getline(f, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("multi=", 0) == 0) g_multi = line[6] == '1';
        else if (line.rfind("autosave=", 0) == 0) g_autoSave = line[9] == '1';
        else if (line.rfind("autoload=", 0) == 0) g_autoload = line.substr(9);
    }
}

} // namespace

namespace Config {

std::string Dir()
{
    static std::string d;
    if (d.empty()) {
        d = GameDir() + "RiffedMenuIV\\";
        CreateDirectoryA(d.c_str(), nullptr);
        CreateDirectoryA((d + "configs\\").c_str(), nullptr);
    }
    return d;
}

std::string Sanitize(const std::string& name)
{
    std::string out;
    for (char c : name) if (!strchr("\\/:*?\"<>|.", c) && (unsigned char)c >= 32) out += c;
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    return out.substr(0, 40);
}

void Init()
{
    LoadMeta();
    ReadFile(Dir() + "settings.ini");           // the base settings always load first
    if (g_multi && !g_autoload.empty()) {
        if (Load(g_autoload)) Log("Config: autoloaded '%s'", g_autoload.c_str());
        else { Log("Config: autoload '%s' is missing", g_autoload.c_str()); g_autoload.clear(); WriteMeta(); }
    }
}

void SaveDefault() { WriteFile(Dir() + "settings.ini"); WriteMeta(); }

// Hot reload: the old core writes its live settings (saved or not) and the name of the loaded
// config; the new core reads them right after Init and deletes the files.
void GiveHandoff()
{
    WriteFile(Dir() + "hotreload.ini");
    std::ofstream(Dir() + "hotreload.current", std::ios::trunc) << g_current;
}

void TakeHandoff()
{
    if (!ReadFile(Dir() + "hotreload.ini")) return;
    std::ifstream f(Dir() + "hotreload.current");
    std::getline(f, g_current);
    f.close();
    DeleteFileA((Dir() + "hotreload.ini").c_str());
    DeleteFileA((Dir() + "hotreload.current").c_str());
    Log("Config: carried the settings over from the previous core");
}
void SaveMeta() { WriteMeta(); }

void AutoSave()
{
    if (!g_autoSave) return;
    if (g_multi && !g_current.empty()) Save(g_current);     // keep editing the config that's loaded
    else SaveDefault();
}

bool& AutoSaveEnabled() { return g_autoSave; }

void ResetOptions()
{
    Toggles fresh;
    fresh.language = g_toggles.language;
    fresh.favorites = g_toggles.favorites;
    fresh.favSkins = g_toggles.favSkins;
    g_toggles = fresh;
    g_current.clear();      // no longer that config, so autosave can't write these defaults into it
}

void FactoryReset()
{
    for (const std::string& n : List()) DeleteFileA(PathOf(n).c_str());
    DeleteFileA((Dir() + "settings.ini").c_str());
    DeleteFileA((Dir() + "riffedmenuiv.meta").c_str());
    g_multi = g_autoSave = false;
    g_autoload.clear();
    g_current.clear();
    g_toggles = Toggles();
}

bool& MultiEnabled() { return g_multi; }
const std::string& Autoload() { return g_autoload; }
const std::string& Current() { return g_current; }
void SetAutoload(const std::string& name) { g_autoload = name; WriteMeta(); }

std::vector<std::string> List()
{
    std::vector<std::string> out;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((ConfigsDir() + "*.ini").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        std::string n = fd.cFileName;
        out.push_back(n.substr(0, n.size() - 4));
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}

bool Save(const std::string& name)
{
    if (name.empty() || !WriteFile(PathOf(name))) return false;
    g_current = name;
    return true;
}

bool Load(const std::string& name)
{
    if (name.empty() || !ReadFile(PathOf(name))) return false;
    g_current = name;
    return true;
}

bool Delete(const std::string& name)
{
    if (!DeleteFileA(PathOf(name).c_str())) return false;
    if (g_autoload == name) SetAutoload("");
    if (g_current == name) g_current.clear();
    return true;
}

} // namespace Config
