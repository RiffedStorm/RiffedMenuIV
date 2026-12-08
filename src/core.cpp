// Core entry points: everything the loader calls (see core_api.h). Owns ImGui and its backends.
#include "core_api.h"
#include "blur.h"
#include "config.h"
#include "features.h"
#include "game.h"
#include "i18n.h"
#include "log.h"
#include "mem.h"
#include "corehook.h"
#include "menu.h"
#include "theme.h"
#include "update.h"
#include <string>
#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

const HostApi* g_host = nullptr;

namespace {

HWND              g_hwnd = nullptr;
IDirect3DDevice9* g_device = nullptr;
bool              g_ready = false;
bool              g_resumeOpen = false;   // hot reload: open the menu again on the first frame

void FeedQueuedInput()
{
    ImGuiIO& io = ImGui::GetIO();
    QueuedMsg msgs[128];
    for (size_t n; (n = g_host->TakeInput(msgs, 128)) > 0;) {
        for (size_t i = 0; i < n; ++i) {
            const QueuedMsg& q = msgs[i];
            ImGui_ImplWin32_WndProcHandler(g_hwnd, q.msg, q.wp, q.lp);
            // The backend reads modifiers with GetKeyState, which is wrong on this thread.
            io.AddKeyEvent(ImGuiMod_Ctrl, q.ctrl);
            io.AddKeyEvent(ImGuiMod_Shift, q.shift);
            io.AddKeyEvent(ImGuiMod_Alt, q.alt);
        }
        if (n < 128) break;
    }
}

// Under Proton the window gets no mouse messages and the game reads the mouse through raw
// input, but the OS cursor position and button state are right. So while the menu is open and
// no real mouse messages arrive, read them every frame. Called after ImGui_ImplWin32_NewFrame
// so this position wins. Works the same after alt-tab.
void PollMouse()
{
    static bool held[3] = {};
    ImGuiIO& io = ImGui::GetIO();
    if (!Menu::IsOpen() || g_host->MouseMsgsLive()) {
        for (int b = 0; b < 3; ++b) if (held[b]) { held[b] = false; io.AddMouseButtonEvent(b, false); }
        return;
    }
    POINT p{};
    if (GetCursorPos(&p) && ScreenToClient(g_hwnd, &p)) io.AddMousePosEvent((float)p.x, (float)p.y);
    bool front = GetForegroundWindow() == g_hwnd;            // clicks in another window aren't ours
    static const int vk[3] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON };
    for (int b = 0; b < 3; ++b) {
        bool down = front && (GetAsyncKeyState(vk[b]) & 0x8000);
        if (down == held[b]) continue;
        held[b] = down;
        io.AddMouseButtonEvent(b, down);
    }
}

void InitImGui(IDirect3DDevice9* dev, HWND hwnd)
{
    g_hwnd = hwnd;
    RECT rc{}; GetClientRect(g_hwnd, &rc);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    static std::string ini = Config::Dir() + "imgui.ini";
    io.IniFilename = ini.c_str();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NoMouseCursorChange;
    Theme::BuildFonts((float)(rc.bottom - rc.top));
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX9_Init(dev);
    g_device = dev;
    g_ready = true;
    if (g_resumeOpen && !Menu::IsOpen()) Menu::Toggle();
    Log("ImGui initialised (backend dx9 + win32)");
}

void PollToggleKey()
{
    static bool wasDown = true;           // a key held during a hot reload doesn't toggle
    bool down = (GetAsyncKeyState(g_toggles.menuKey) & 0x8000) != 0;
    if (down && !wasDown && GetForegroundWindow() == g_hwnd) {
        Menu::Toggle();
        ImGui::GetIO().MouseDrawCursor = false;   // the menu draws its own cursor
        if (!Menu::IsOpen()) Config::AutoSave();
    }
    wasDown = down;

    // Noclip has its own key; it works while the menu is closed.
    static bool ncWas = true;
    int nk = g_toggles.noclipKey;
    bool nc = nk && nk != g_toggles.menuKey && (GetAsyncKeyState(nk) & 0x8000) != 0;
    if (nc && !ncWas && !Menu::IsOpen() && GetForegroundWindow() == g_hwnd) {
        g_toggles.noclip = !g_toggles.noclip;
        Features::NotifyToggle(T("Noclip"), g_toggles.noclip);
    }
    ncWas = nc;

    // Vehicle boost: a tap gives one boost; held for half a second it keeps pushing (every 100 ms,
    // up to about 290 km/h). Skipped while noclip is on.
    static bool bWas = true;
    static DWORD bDownAt = 0, bLast = 0;
    int bk = g_toggles.boostKey;
    bool b = g_toggles.boostKeyOn && bk && bk != g_toggles.menuKey && bk != nk && (GetAsyncKeyState(bk) & 0x8000) != 0;
    bool active = !Menu::IsOpen() && !g_toggles.noclip && GetForegroundWindow() == g_hwnd;
    DWORD now = GetTickCount();
    if (b && active) {
        if (!bWas) { Features::Queue(Game::BoostVehicle); bDownAt = bLast = now; }
        else if (now - bDownAt >= 500 && now - bLast >= 100) { Features::Queue(Game::BoostVehicleHold); bLast = now; }
    }
    bWas = b;

    // Fall over (ragdoll), if a key is set.
    static bool rWas = true;
    int rk = g_toggles.ragdollKey;
    bool r = rk && rk != g_toggles.menuKey && rk != nk && (GetAsyncKeyState(rk) & 0x8000) != 0;
    if (r && !rWas && !Menu::IsOpen() && GetForegroundWindow() == g_hwnd) Features::Queue(Game::Ragdoll);
    rWas = r;
}

void Frame(IDirect3DDevice9* dev, HWND hwnd, bool insideScene)
{
    if (!g_ready) InitImGui(dev, hwnd);
    else if (dev != g_device && !insideScene) {
        // A device that really presents beats one we only saw ending scenes: move ImGui to it.
        static int switches = 0;
        if (switches >= 4) return;
        ++switches;
        Log("Overlay moves to device %p (was %p)", dev, g_device);
        Blur::Release();
        ImGui_ImplDX9_Shutdown();
        ImGui_ImplDX9_Init(dev);
        g_device = dev;
    }
    if (dev != g_device || dev->TestCooperativeLevel() != D3D_OK) return;

    PollToggleKey();
    RECT rc{};
    GetClientRect(g_hwnd, &rc);
    if (rc.bottom > rc.top && Theme::FontsOutdated((float)(rc.bottom - rc.top))) {
        ImGui_ImplDX9_InvalidateDeviceObjects();          // NewFrame uploads the rebuilt atlas
        Theme::BuildFonts((float)(rc.bottom - rc.top));
    }
    FeedQueuedInput();
    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    PollMouse();
    ImGui::NewFrame();
    Menu::Render(dev);
    ImGui::EndFrame();
    g_host->SetMenuOpen(Menu::IsOpen());
    if (!insideScene) Blur::Capture(dev);   // the frosted backdrop needs this frame's game image
    else Blur::Capture(nullptr);
    if (insideScene) {
        ImGui::Render();
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
    } else if (SUCCEEDED(dev->BeginScene())) {
        ImGui::Render();
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        dev->EndScene();
    }
}

void BeforeReset()
{
    if (g_ready) ImGui_ImplDX9_InvalidateDeviceObjects();
    Blur::Release();
}

void AfterReset() { if (g_ready) ImGui_ImplDX9_CreateDeviceObjects(); }

void Status(unsigned* ticks, bool* inGame)
{
    LiveState l = Features::Live();
    *ticks = l.ticks;
    *inGame = l.inGame;
}

// Hot reload: hand the settings to the next core (whatever autosave says) and free every
// D3D resource and the ImGui context. Saving imgui.ini keeps the window where it was.
void Unload(bool* menuWasOpen)
{
    *menuWasOpen = Menu::IsOpen();
    Update::Stop();                        // its thread runs code in this DLL
    Game::RestoreWeaponTuning();           // the next core starts from the game's own weapon data
    CoreHook::RemoveAll();                 // our hooks on game functions, before this DLL goes away
    if (!g_ready) return;
    Config::GiveHandoff();
    Blur::Release();
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();               // also writes imgui.ini
    g_ready = false;
    Log("Core unloaded (menu was %s)", *menuWasOpen ? "open" : "closed");
}

void Resume(bool menuOpen)
{
    g_resumeOpen = menuOpen;
    Features::NotifyPush(T("Menu updated"));   // hot reload landed
}

const CoreApi kApi = { kCoreApiVersion, Frame, BeforeReset, AfterReset, Game::Tick, Status, Unload, Resume };

} // namespace

extern "C" __declspec(dllexport) const CoreApi* RiffedCore_Init(const HostApi* host)
{
    if (!host || host->version != kCoreApiVersion) return nullptr;
    g_host = host;
    LogAttach(host->LogLine, host->gameDir);
    // Settings first, before any game tick or frame can run with defaults.
    Config::Init();
    Config::TakeHandoff();                // hot reload: the state the previous core had
    Update::Start();
    Mem::Init();
    return &kApi;
}
