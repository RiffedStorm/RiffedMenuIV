// Mission replay: starts a GTA IV story mission script the way main.sco's launcher does
// (REQUEST_SCRIPT, HAS_SCRIPT_LOADED, START_NEW_SCRIPT with an 8192 stack, MARK_SCRIPT_AS_NO_LONGER_NEEDED).
// The list is main.sco's own mission table (strand, title text key, script; Begin_Trigger calls),
// with the phone-call launchers (*p) swapped for the mission scripts they start (*m).
//
// "Keep story progress": like the SA trainer, the script globals (the story's variables) are copied
// before the start and put back once the mission script is gone and main.sco's death/arrest state
// (global 555) is back to 9 (normal play). Stats the game keeps outside the globals aren't covered.
#include "game.h"
#include "features.h"
#include "i18n.h"
#include "log.h"
#include "mem.h"
#include "scripthook.h"
#include <windows.h>
#include <cstring>
#include <string>
#include <vector>

namespace Game {
namespace {

struct Entry { int strand; const char* key; const char* script; };
const Entry kMissions[] = {
    {  0, "M_1", "roman1" },
    {  0, "M_2", "roman2" },
    {  0, "M_3", "roman3" },
    {  0, "M_4", "roman4" },
    {  0, "M_5", "roman5" },
    {  0, "M_6", "roman6" },
    {  0, "M_7", "roman7" },
    {  0, "M_8", "roman8m" },
    {  0, "M_9", "roman9" },
    {  0, "M_11", "roman11" },
    {  0, "M_12", "roman12" },
    {  0, "M_13", "roman13" },
    {  0, "M_14", "roman14" },
    {  0, "M_91", "finale1a" },
    {  0, "M_92", "finale1b" },
    {  0, "M_93", "finale1c" },
    {  0, "", "finale1d" },
    {  0, "", "finale2" },
    {  1, "M_15", "vlad1" },
    {  1, "M_16", "vlad2" },
    {  1, "M_17", "vlad3" },
    {  1, "M_18", "vlad4" },
    {  2, "M_96", "michelle1" },
    {  3, "M_19", "jacob1" },
    {  3, "M_20", "jacob2" },
    {  3, "M_21", "jacob3m" },
    {  4, "M_22", "faustin1" },
    {  4, "M_23", "faustin2" },
    {  4, "M_24", "faustin3" },
    {  4, "M_25", "faustin4" },
    {  4, "M_26", "faustin5" },
    {  4, "M_27", "faustin6" },
    {  4, "M_28", "faustin7" },
    {  5, "M_29", "manny1" },
    {  5, "M_30", "manny2" },
    {  5, "M_31", "manny3" },
    {  6, "M_32", "elizabeta1" },
    {  6, "M_33", "elizabeta2" },
    {  6, "M_34", "elizabeta3" },
    {  6, "M_35", "elizabeta4" },
    {  7, "M_36", "dwayne1" },
    {  7, "M_37", "dwayne3" },
    {  8, "M_38", "brucie1" },
    {  8, "M_39", "brucie2" },
    {  8, "M_40", "brucie3a" },
    {  8, "M_41", "brucie3b" },
    {  8, "M_42", "brucie4" },
    {  8, "M_43", "brucie5m" },
    {  9, "M_44", "playboy2" },
    {  9, "M_45", "playboy3" },
    {  9, "M_46", "playboy4" },
    { 11, "M_47", "francis1" },
    { 11, "M_48", "francis2a" },
    { 11, "M_49", "francis2b" },
    { 11, "M_50", "francis3" },
    { 11, "M_51", "francis4" },
    { 11, "M_52", "francis5" },
    { 11, "M_53", "francis6" },
    { 12, "M_54", "cia1" },
    { 12, "M_55", "cia2" },
    { 12, "M_56", "cia3" },
    { 12, "M_57", "cia4" },
    { 13, "M_58", "packie1" },
    { 13, "M_59", "packie2" },
    { 13, "M_60", "packie3" },
    { 14, "M_61", "ray1" },
    { 14, "M_62", "ray2" },
    { 14, "M_63", "ray3" },
    { 14, "M_64", "ray4" },
    { 14, "M_65", "ray5" },
    { 14, "M_66", "ray6" },
    { 15, "M_67", "gerry1" },
    { 15, "M_68", "gerry2" },
    { 15, "M_69", "gerry3a" },
    { 15, "M_70", "gerry3b" },
    { 15, "M_71", "gerry4" },
    { 15, "M_72", "gerry5" },
    { 16, "M_73", "derrick1" },
    { 16, "M_74", "derrick2" },
    { 16, "M_75", "derrick3" },
    { 18, "M_76", "bernie1" },
    { 18, "M_77", "bernie2" },
    { 18, "M_78", "bernie3" },
    { 19, "M_79", "bell2" },
    { 19, "M_80", "bell3m" },
    { 19, "M_81", "bell5" },
    { 19, "M_82", "bell6" },
    { 19, "M_83", "bell7" },
    { 20, "M_84", "jimmy1" },
    { 20, "M_85", "jimmy2" },
    { 20, "M_86", "jimmy3" },
    { 20, "M_87", "jimmy4" },
    { 21, "M_88", "gambetti1" },
    { 21, "M_89", "gambetti2" },
    { 21, "M_90", "gambetti3" },
    { 22, "M_10", "roman10m" },
};
constexpr int kCount = (int)(sizeof(kMissions) / sizeof(kMissions[0]));

enum class State { Idle, Loading, Running };
State       g_state = State::Idle;           // script thread
int         g_index = -1;
DWORD       g_since = 0, g_goneSince = 0;
std::vector<uint32_t> g_saved;               // globals before the replay (empty: story not kept)

SRWLOCK                  g_lock = SRWLOCK_INIT;
std::vector<std::string> g_titles;           // menu labels (render thread reads)
std::string              g_status;

void SetStatus(const std::string& s)
{
    AcquireSRWLockExclusive(&g_lock);
    g_status = s;
    ReleaseSRWLockExclusive(&g_lock);
}

int DeathState()
{
    uint32_t* g = Mem::Globals();
    return g && Mem::GlobalsCount() > 555 ? (int)g[555] : -1;
}

// "roman2" -> "Roman 2"
std::string Pretty(const char* script)
{
    std::string s = script;
    if (!s.empty()) s[0] = (char)toupper((unsigned char)s[0]);
    size_t i = s.find_first_of("0123456789");
    if (i != std::string::npos && i > 0 && s[i - 1] != ' ') s.insert(i, " ");
    for (char& c : s) if (c == '_') c = ' ';
    return s;
}

void LoadTitles()
{
    static bool done = false;
    if (done) return;
    done = true;
    std::vector<std::string> t;
    int fromGame = 0;
    for (const Entry& e : kMissions) {
        std::string name;
        if (*e.key && NATIVE(bool, DOES_TEXT_LABEL_EXIST, (char*)e.key)) {
            const char* s = NATIVE(const char*, GET_STRING_FROM_TEXT_FILE, (char*)e.key);
            bool ok = s && *s && Mem::Readable(s, 1) && strlen(s) < 64;
            for (const char* p = s; ok && *p; ++p) ok = (unsigned char)*p >= 0x20;
            if (ok) { name = s; ++fromGame; }
        }
        std::string label = name.empty() ? Pretty(e.script) : name + "  (" + Pretty(e.script) + ")";
        t.push_back(label);
    }
    Log("Mission replay: %d missions, %d titles from the game's text", kCount, fromGame);
    AcquireSRWLockExclusive(&g_lock);
    g_titles = std::move(t);
    ReleaseSRWLockExclusive(&g_lock);
}

void Restore()
{
    if (g_saved.empty()) return;
    uint32_t* g = Mem::Globals();
    if (g && Mem::GlobalsCount() == g_saved.size()) {
        memcpy(g, g_saved.data(), g_saved.size() * 4);
        Log("Mission replay: story variables restored (%zu globals)", g_saved.size());
    } else {
        Log("Mission replay: globals changed size, story variables NOT restored");
    }
    g_saved.clear();
}

} // namespace

void ReplayTitles(std::vector<std::string>& out, std::string& status)
{
    AcquireSRWLockShared(&g_lock);
    out = g_titles;
    status = g_status;
    ReleaseSRWLockShared(&g_lock);
}

bool ReplayBusy() { return g_state != State::Idle; }

void StartReplay(int index, bool keepStory)
{
    if (index < 0 || index >= kCount || g_state != State::Idle) return;
    if (NATIVE(int, GET_CURRENT_EPISODE) != 0) { Features::NotifyPush(T("Mission replay is for GTA IV's story only")); return; }
    if (!Mem::MissionScript().empty() || NATIVE(bool, GET_MISSION_FLAG)) { Features::NotifyPush(T("Finish or fail the current mission first")); return; }
    if (DeathState() != 9) { Features::NotifyPush(T("Not now - try again in a moment")); return; }
    g_saved.clear();
    if (keepStory) {
        uint32_t* g = Mem::Globals();
        uint32_t n = Mem::GlobalsCount();
        if (!g || n == 0 || n > 4 * 1024 * 1024) { Features::NotifyPush(T("The story variables weren't found, replay cancelled")); return; }
        g_saved.assign(g, g + n);
    }
    const Entry& e = kMissions[index];
    NATIVE(void, REQUEST_SCRIPT, (char*)e.script);
    g_state = State::Loading;
    g_index = index;
    g_since = GetTickCount();
    Log("Mission replay: loading %s (story %s)", e.script, keepStory ? "kept" : "counts");
    SetStatus(std::string(T("Loading")) + ": " + Pretty(e.script));
}

void TickReplay()
{
    LoadTitles();
    if (g_state == State::Idle) return;
    const Entry& e = kMissions[g_index];
    DWORD now = GetTickCount();
    if (g_state == State::Loading) {
        if (NATIVE(bool, HAS_SCRIPT_LOADED, (char*)e.script)) {
            unsigned id = NATIVE(unsigned, START_NEW_SCRIPT, (char*)e.script, 8192u);
            NATIVE(void, MARK_SCRIPT_AS_NO_LONGER_NEEDED, (char*)e.script);
            Log("Mission replay: %s started (thread %u)", e.script, id);
            g_state = State::Running;
            g_since = now;
            g_goneSince = 0;
            SetStatus(std::string(T("Replaying")) + ": " + Pretty(e.script));
        } else if (now - g_since > 15000) {
            Log("Mission replay: %s didn't load", e.script);
            g_saved.clear();
            g_state = State::Idle;
            SetStatus("");
            Features::NotifyPush(T("The mission didn't load"));
        }
        return;
    }
    // Running: done once no mission script runs, the game is back to normal play, for 3 s.
    if (now - g_since < 5000) return;
    bool gone = Mem::MissionScript().empty() && !NATIVE(bool, GET_MISSION_FLAG) && DeathState() == 9 &&
                NATIVE(bool, IS_PLAYER_PLAYING, PlayerIndex());
    if (!gone) { g_goneSince = 0; return; }
    if (!g_goneSince) { g_goneSince = now; return; }
    if (now - g_goneSince < 3000) return;
    bool kept = !g_saved.empty();
    Restore();
    Log("Mission replay: %s finished", e.script);
    g_state = State::Idle;
    SetStatus("");
    Features::NotifyPush(kept ? T("Replay finished - story progress put back") : T("Replay finished"));
}

} // namespace Game
