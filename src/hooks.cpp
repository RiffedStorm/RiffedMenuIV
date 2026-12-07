#define DIRECTINPUT_VERSION 0x0800
#include "hooks.h"
#include "blur.h"
#include "config.h"
#include "features.h"
#include "log.h"
#include "menu.h"
#include "theme.h"
#include <windows.h>
#include <d3d9.h>
#include <dinput.h>
#include <MinHook.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
extern HMODULE g_module;

static bool MHCheck(MH_STATUS s, const char* what)
{
    if (s == MH_OK) return true;
    Log("MinHook %s failed: %s", what, MH_StatusToString(s));
    return false;
}

template <typename T>
static bool Hook(void* target, T detour, T* original, const char* name)
{
    if (!target) { Log("Hook %s: target not found", name); return false; }
    if (!MHCheck(MH_CreateHook(target, (void*)detour, (void**)original), name)) return false;
    if (!MHCheck(MH_EnableHook(target), name)) return false;
    Log("Hooked %s at %p", name, target);
    return true;
}

// ===========================================================================
// Window messages
// ===========================================================================
// GTA IV renders on its own thread, while window messages arrive on the main thread. ImGui
// must only be touched from the render thread, so the window procedure just queues the input
// it swallows (with the modifier keys as they were at that moment) and the render thread
// feeds the queue to ImGui right before each frame.
using GetDeviceState_t = HRESULT(WINAPI*)(void*, DWORD, LPVOID);
using GetDeviceData_t  = HRESULT(WINAPI*)(void*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
using Present_t        = HRESULT(WINAPI*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using Reset_t          = HRESULT(WINAPI*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using EndScene_t       = HRESULT(WINAPI*)(IDirect3DDevice9*);
using PresentEx_t      = HRESULT(WINAPI*)(IDirect3DDevice9Ex*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
using SwapPresent_t    = HRESULT(WINAPI*)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
using CreateDevice_t   = HRESULT(WINAPI*)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
using CreateDeviceEx_t = HRESULT(WINAPI*)(IDirect3D9Ex*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*, IDirect3DDevice9Ex**);

static HWND    g_hwnd = nullptr;
static WNDPROC g_origWndProc = nullptr;
static bool    g_imguiReady = false;
static IDirect3DDevice9* g_device = nullptr;
static volatile LONG g_cntPresent = 0, g_cntEndScene = 0, g_cntFrames = 0, g_cntReset = 0;
static volatile LONG g_cntMouseMsg = 0, g_cntRawInput = 0, g_cntDInput = 0;
static volatile LONG g_cntSwapPresent = 0, g_cntPresentEx = 0;
static volatile DWORD g_lastPresentTick = 0;
static bool g_inOverlay = false;
static int  g_presentDepth = 0;   // Present-type calls can nest (a wrapper's Present calls the real one): draw at the outermost only

struct QueuedMsg { UINT msg; WPARAM wp; LPARAM lp; bool ctrl, shift, alt; };
static std::deque<QueuedMsg> g_msgs;
static SRWLOCK g_msgLock = SRWLOCK_INIT;

static bool Captured() { return Menu::IsOpen(); }

static bool IsInputMsg(UINT msg)
{
    return (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN ||
           msg == WM_KEYUP || msg == WM_SYSKEYUP || msg == WM_CHAR || msg == WM_SYSCHAR || msg == WM_INPUT;
}

static volatile DWORD g_lastMouseMsgTick = 0, g_lastKeyMsgTick = 0;   // when the window last got real input messages
static volatile LONG  g_cntKeyMsg = 0, g_cntDIMouseEv = 0, g_cntDIKeyEv = 0, g_cntPolledClicks = 0, g_cntRawCalls = 0;

static void QueueMsg(UINT msg, WPARAM wp, LPARAM lp, bool ctrl, bool shift, bool alt)
{
    AcquireSRWLockExclusive(&g_msgLock);
    if (g_msgs.size() < 512) g_msgs.push_back({ msg, wp, lp, ctrl, shift, alt });
    ReleaseSRWLockExclusive(&g_msgLock);
}

// ---------------------------------------------------------------------------
// DirectInput as menu input
// ---------------------------------------------------------------------------
// Under Proton, GTA IV takes the mouse through DirectInput only: the window never gets a
// mouse message, so ImGui would see no clicks. While the menu is open we turn the DirectInput
// data we already intercept into the same window messages the replay path understands: a
// virtual cursor moved by the mouse deltas, buttons, wheel, and keys/characters. Only used
// while the window isn't getting real messages of that kind, so the two never double up.
static volatile LONG g_clientW = 1920, g_clientH = 1080;   // render thread keeps these current
static BYTE  g_diKeys[256] = {};
static volatile LONG g_diResetPending = 0;                  // set by the render thread when the menu toggles

static bool MouseMsgsLive() { return GetTickCount() - g_lastMouseMsgTick < 1000; }
static bool KeyMsgsLive()   { return GetTickCount() - g_lastKeyMsgTick < 1000; }

static void DIModifiers(bool& ctrl, bool& shift, bool& alt)
{
    ctrl  = (g_diKeys[DIK_LCONTROL] | g_diKeys[DIK_RCONTROL]) & 0x80;
    shift = (g_diKeys[DIK_LSHIFT] | g_diKeys[DIK_RSHIFT]) & 0x80;
    alt   = (g_diKeys[DIK_LMENU] | g_diKeys[DIK_RMENU]) & 0x80;
}

static void DIMouseWheel(LONG dz)
{
    if (!dz) return;
    bool c, s, a; DIModifiers(c, s, a);
    QueueMsg(WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)(SHORT)dz), 0, c, s, a);
    InterlockedIncrement(&g_cntDIMouseEv);
}

// A DirectInput key (DIK_*, which is a scan code, 0x80+ = E0-extended) changed state.
static void DIKey(DWORD dik, bool down)
{
    dik &= 0xFF;
    bool was = g_diKeys[dik] & 0x80;
    g_diKeys[dik] = down ? 0x80 : 0;
    if (was == down) return;
    UINT sc = dik & 0x7F;
    bool ext = dik & 0x80;
    UINT vk = MapVirtualKeyW(ext ? (0xE000 | sc) : sc, MAPVK_VSC_TO_VK_EX);
    if (!vk) return;
    bool c, s, a; DIModifiers(c, s, a);
    LPARAM lp = 1 | (sc << 16) | (ext ? (1 << 24) : 0) | (down ? 0 : (3u << 30));
    QueueMsg(down ? WM_KEYDOWN : WM_KEYUP, vk, lp, c, s, a);
    InterlockedIncrement(&g_cntDIKeyEv);
    if (!down) return;

    // Characters for text fields, from the keyboard layout (AltGr included, for Polish letters).
    BYTE state[256] = {};
    if (s) state[VK_SHIFT] = 0x80;
    if (c) state[VK_CONTROL] = 0x80;
    if (g_diKeys[DIK_RMENU] & 0x80) { state[VK_CONTROL] = 0x80; state[VK_MENU] = 0x80; state[VK_RMENU] = 0x80; }
    if (GetKeyState(VK_CAPITAL) & 1) state[VK_CAPITAL] = 0x01;
    if (c && !(g_diKeys[DIK_RMENU] & 0x80)) return;            // Ctrl+key is a shortcut, not text
    WCHAR buf[4];
    int n = ToUnicodeEx(vk, sc | (ext ? 0xE000 : 0), state, buf, 4, 0, GetKeyboardLayout(0));
    for (int i = 0; i < n; ++i) if (buf[i] >= 0x20) QueueMsg(WM_CHAR, buf[i], lp, c, s, a);
}

enum DIKind { kDIUnknown, kDIMouse, kDIKeyboard, kDIOther };

static int DeviceKind(void* dev)
{
    static std::map<void*, int> kinds;
    static SRWLOCK lock = SRWLOCK_INIT;
    AcquireSRWLockShared(&lock);
    auto it = kinds.find(dev);
    int k = it == kinds.end() ? kDIUnknown : it->second;
    ReleaseSRWLockShared(&lock);
    if (k != kDIUnknown) return k;
    DIDEVCAPS caps{};
    caps.dwSize = sizeof(caps);
    k = kDIOther;
    if (SUCCEEDED(((IDirectInputDevice8W*)dev)->GetCapabilities(&caps))) {
        BYTE t = GET_DIDEVICE_TYPE(caps.dwDevType);
        if (t == DI8DEVTYPE_MOUSE) k = kDIMouse;
        else if (t == DI8DEVTYPE_KEYBOARD) k = kDIKeyboard;
    }
    AcquireSRWLockExclusive(&lock);
    kinds[dev] = k;
    ReleaseSRWLockExclusive(&lock);
    Log("DirectInput device %p is a %s", dev, k == kDIMouse ? "mouse" : k == kDIKeyboard ? "keyboard" : "game controller/other");
    return k;
}

// Polled state (GetDeviceState), called before we blank it for the game.
static void DIFromState(void* dev, DWORD size, const void* data)
{
    if (size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2)) {
        if (MouseMsgsLive()) return;
        DIMouseWheel(((const DIMOUSESTATE*)data)->lZ);   // cursor and buttons come from PollMouse()
    } else if (size == 256) {
        if (KeyMsgsLive()) return;
        auto* k = (const BYTE*)data;
        for (int i = 0; i < 256; ++i) if ((k[i] & 0x80) != (g_diKeys[i] & 0x80)) DIKey(i, k[i] & 0x80);
    }
}

// Buffered events (GetDeviceData). Both DIDEVICEOBJECTDATA layouts start with dwOfs, dwData.
static void DIFromData(void* dev, DWORD objSize, const DIDEVICEOBJECTDATA* rgdod, DWORD count)
{
    if (!rgdod || !count || objSize < 8) return;
    int kind = DeviceKind(dev);
    if (kind == kDIMouse && MouseMsgsLive()) return;
    if (kind == kDIKeyboard && KeyMsgsLive()) return;
    for (DWORD i = 0; i < count; ++i) {
        auto* e = (const DIDEVICEOBJECTDATA*)((const BYTE*)rgdod + (size_t)i * objSize);
        if (kind == kDIMouse) {
            switch (e->dwOfs) {
            case DIMOFS_Z: DIMouseWheel((LONG)e->dwData); break;
            }
        } else if (kind == kDIKeyboard) {
            DIKey(e->dwOfs, e->dwData & 0x80);
        }
    }
}

// Menu just closed or opened: forget held keys so nothing sticks.
static void DIResetIfAsked()
{
    if (!InterlockedExchange(&g_diResetPending, 0)) return;
    memset(g_diKeys, 0, sizeof(g_diKeys));
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) { InterlockedIncrement(&g_cntMouseMsg); g_lastMouseMsgTick = GetTickCount(); }
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN || msg == WM_CHAR) { InterlockedIncrement(&g_cntKeyMsg); g_lastKeyMsgTick = GetTickCount(); }
    if (msg == WM_INPUT) InterlockedIncrement(&g_cntRawInput);
    if (g_imguiReady && Captured()) {
        if (IsInputMsg(msg) && msg != WM_INPUT)
            QueueMsg(msg, wp, lp, (GetKeyState(VK_CONTROL) & 0x8000) != 0, (GetKeyState(VK_SHIFT) & 0x8000) != 0,
                     (GetKeyState(VK_MENU) & 0x8000) != 0);
        // Key-ups still reach the game, so it never thinks a key is stuck down.
        if (IsInputMsg(msg) && msg != WM_KEYUP && msg != WM_SYSKEYUP) return 0;
        if (msg == WM_SETCURSOR) { SetCursor(nullptr); return TRUE; }
    }
    return CallWindowProcW(g_origWndProc, hwnd, msg, wp, lp);
}

static void FeedQueuedInput()
{
    std::deque<QueuedMsg> msgs;
    AcquireSRWLockExclusive(&g_msgLock);
    msgs.swap(g_msgs);
    ReleaseSRWLockExclusive(&g_msgLock);
    ImGuiIO& io = ImGui::GetIO();
    for (const QueuedMsg& q : msgs) {
        ImGui_ImplWin32_WndProcHandler(g_hwnd, q.msg, q.wp, q.lp);
        // The backend reads modifiers with GetKeyState, which is wrong on this thread.
        io.AddKeyEvent(ImGuiMod_Ctrl, q.ctrl);
        io.AddKeyEvent(ImGuiMod_Shift, q.shift);
        io.AddKeyEvent(ImGuiMod_Alt, q.alt);
    }
}

// Under Proton the window gets no mouse messages and the game's mouse never goes through the
// DirectInput calls we hook (test 3), but the OS cursor position and button state are right.
// So while the menu is open and no real mouse messages arrive, read them every frame. Called
// after ImGui_ImplWin32_NewFrame so this position wins. Works the same after alt-tab.
static void PollMouse()
{
    static bool held[3] = {};
    ImGuiIO& io = ImGui::GetIO();
    if (!Captured() || MouseMsgsLive()) {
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
        if (down) InterlockedIncrement(&g_cntPolledClicks);
    }
}

// ===========================================================================
// Render
// ===========================================================================
static std::string ModuleOf(const void* p)
{
    HMODULE m = nullptr;
    char name[MAX_PATH] = "?";
    if (p && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)p, &m) && m) {
        GetModuleFileNameA(m, name, MAX_PATH);
        const char* base = strrchr(name, '\\');
        char out[MAX_PATH + 16];
        snprintf(out, sizeof(out), "%s+0x%lX", base ? base + 1 : name, (unsigned long)((uintptr_t)p - (uintptr_t)m));
        return out;
    }
    return "<no module / heap>";
}

static void LogLoadedModules()
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32 me{};
    me.dwSize = sizeof(me);
    std::string line;
    for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me)) {
        line += me.szModule;
        line += ' ';
        if (line.size() > 160) { Log("  modules: %s", line.c_str()); line.clear(); }
    }
    if (!line.empty()) Log("  modules: %s", line.c_str());
    CloseHandle(snap);
}

static void InitImGui(IDirect3DDevice9* dev)
{
    D3DDEVICE_CREATION_PARAMETERS cp{};
    dev->GetCreationParameters(&cp);
    g_hwnd = cp.hFocusWindow;
    if (!g_hwnd) {
        IDirect3DSwapChain9* sc = nullptr;
        D3DPRESENT_PARAMETERS pp{};
        if (SUCCEEDED(dev->GetSwapChain(0, &sc))) { sc->GetPresentParameters(&pp); sc->Release(); g_hwnd = pp.hDeviceWindow; }
    }
    RECT rc{}; GetClientRect(g_hwnd, &rc);
    Log("Game window %p, %ldx%ld, render thread %lu", g_hwnd, rc.right - rc.left, rc.bottom - rc.top, GetCurrentThreadId());

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    static std::string ini = Config::Dir() + "imgui.ini";
    io.IniFilename = ini.c_str();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NoMouseCursorChange;
    Config::Init();                       // before the fonts: the text size setting decides their size
    Theme::BuildFonts((float)(rc.bottom - rc.top));

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX9_Init(dev);
    g_origWndProc = (WNDPROC)SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)WndProc);
    g_device = dev;
    g_imguiReady = true;
    Log("ImGui initialised (backend dx9 + win32)");
}

static void PollToggleKey()
{
    static bool wasDown = false;
    bool down = (GetAsyncKeyState(g_toggles.menuKey) & 0x8000) != 0;
    if (down && !wasDown && GetForegroundWindow() == g_hwnd) {
        Menu::Toggle();
        InterlockedExchange(&g_diResetPending, 1);
        ImGui::GetIO().MouseDrawCursor = false;   // the menu draws its own cursor
        if (Menu::IsOpen()) ClipCursor(nullptr);
        else Config::AutoSave();
    }
    wasDown = down;
}

// One overlay frame. insideScene: called from EndScene, so no BeginScene/EndScene of our own.
static void DrawFrame(IDirect3DDevice9* dev, bool insideScene, const char* via)
{
    if (g_inOverlay) return;
    g_inOverlay = true;
    if (!g_imguiReady) { InitImGui(dev); Log("First overlay frame drawn via %s", via); }
    else if (dev != g_device && !insideScene) {
        // A device that really presents beats one we only saw ending scenes: move ImGui to it.
        static int switches = 0;
        if (switches < 4) {
            ++switches;
            Log("Overlay moves to device %p (was %p) via %s", dev, g_device, via);
            Blur::Release();
            ImGui_ImplDX9_Shutdown();
            ImGui_ImplDX9_Init(dev);
            g_device = dev;
        }
    }
    if (dev == g_device && dev->TestCooperativeLevel() == D3D_OK) {
        InterlockedIncrement(&g_cntFrames);
        PollToggleKey();
        RECT rc{};
        if (GetClientRect(g_hwnd, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
            g_clientW = rc.right - rc.left;
            g_clientH = rc.bottom - rc.top;
        }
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
    g_inOverlay = false;
}

// Vtable-slot hooks: we swap entries in the device's function table instead of patching d3d9
// code, so overlays that inline-patch the same functions (Steam, RTSS) keep working.
// kind keeps interfaces apart: device, swap chain and IDirect3D9 slots share index numbers.
enum SlotKind { kDevice, kSwapChain, kD3D };
struct VSlot { void** vtable; int index; int kind; void* original; void* detour; const char* name; };
static std::vector<VSlot> g_slots;
static SRWLOCK g_slotLock = SRWLOCK_INIT;

static void* Orig(void* obj, int index, int kind = kDevice)
{
    void** vt = *reinterpret_cast<void***>(obj);
    AcquireSRWLockShared(&g_slotLock);
    void* o = nullptr;
    for (auto& s : g_slots) if (s.vtable == vt && s.index == index && s.kind == kind) { o = s.original; break; }
    if (!o) for (auto& s : g_slots) if (s.index == index && s.kind == kind) { o = s.original; break; }   // object switched vtables
    ReleaseSRWLockShared(&g_slotLock);
    return o;
}

static bool SwapSlot(void** vt, int index, void* detour, const char* name, int kind = kDevice)
{
    AcquireSRWLockExclusive(&g_slotLock);
    bool known = false;
    for (auto& s : g_slots) known |= s.vtable == vt && s.index == index;
    if (!known && vt[index] != detour) {
        void* orig = vt[index];
        DWORD old;
        if (VirtualProtect(&vt[index], sizeof(void*), PAGE_READWRITE, &old)) {
            vt[index] = detour;
            VirtualProtect(&vt[index], sizeof(void*), old, &old);
            g_slots.push_back({ vt, index, kind, orig, detour, name });
            Log("Hooked %s via vtable %p[%d], original %s", name, vt, index, ModuleOf(orig).c_str());
            known = true;
        } else {
            Log("VirtualProtect failed for %s vtable %p", name, vt);
        }
    }
    ReleaseSRWLockExclusive(&g_slotLock);
    return known;
}

// Draws the overlay before a Present-type call goes through, once per frame.
template <typename F> static HRESULT PresentThrough(IDirect3DDevice9* dev, const char* via, F&& call)
{
    g_lastPresentTick = GetTickCount();
    if (g_presentDepth == 0 && dev) DrawFrame(dev, false, via);
    ++g_presentDepth;
    HRESULT hr = call();
    --g_presentDepth;
    return hr;
}

static HRESULT WINAPI hkPresent(IDirect3DDevice9* dev, const RECT* s, const RECT* d, HWND w, const RGNDATA* r)
{
    auto o = (Present_t)Orig(dev, 17);
    InterlockedIncrement(&g_cntPresent);
    return PresentThrough(dev, "IDirect3DDevice9::Present", [&] { return o(dev, s, d, w, r); });
}

static HRESULT WINAPI hkPresentEx(IDirect3DDevice9Ex* dev, const RECT* s, const RECT* d, HWND w, const RGNDATA* r, DWORD f)
{
    auto o = (PresentEx_t)Orig(dev, 121);
    InterlockedIncrement(&g_cntPresentEx);
    return PresentThrough(dev, "IDirect3DDevice9Ex::PresentEx", [&] { return o(dev, s, d, w, r, f); });
}

static HRESULT WINAPI hkSwapPresent(IDirect3DSwapChain9* sc, const RECT* s, const RECT* d, HWND w, const RGNDATA* r, DWORD f)
{
    auto o = (SwapPresent_t)Orig(sc, 3, kSwapChain);
    InterlockedIncrement(&g_cntSwapPresent);
    IDirect3DDevice9* dev = nullptr;
    if (g_presentDepth == 0) sc->GetDevice(&dev);
    HRESULT hr = PresentThrough(dev, "IDirect3DSwapChain9::Present", [&] { return o(sc, s, d, w, r, f); });
    if (dev) dev->Release();
    return hr;
}

static HRESULT WINAPI hkEndScene(IDirect3DDevice9* dev)
{
    auto o = (EndScene_t)Orig(dev, 42);
    InterlockedIncrement(&g_cntEndScene);
    // Fallback only: no Present has come through our hooks for a second. The game ends many
    // scenes per frame, so draw at most once every 10 ms.
    static DWORD lastFallback = 0;
    DWORD now = GetTickCount();
    if (!g_inOverlay && g_presentDepth == 0 && now - g_lastPresentTick > 1000 && now - lastFallback >= 10) {
        IDirect3DSurface9 *rt = nullptr, *bb = nullptr;
        dev->GetRenderTarget(0, &rt);
        dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
        bool toBackBuffer = rt && rt == bb;
        if (rt) rt->Release();
        if (bb) bb->Release();
        if (toBackBuffer) {
            lastFallback = now;
            static bool warned = false;
            if (!warned) { warned = true; Log("No Present seen - drawing the overlay from EndScene (fallback)"); }
            DrawFrame(dev, true, "EndScene fallback");
        }
    }
    return o(dev);
}

static HRESULT WINAPI hkReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp)
{
    auto o = (Reset_t)Orig(dev, 16);
    InterlockedIncrement(&g_cntReset);
    if (g_imguiReady) ImGui_ImplDX9_InvalidateDeviceObjects();
    Blur::Release();
    HRESULT hr = o(dev, pp);
    static LONG failures = 0;
    if (SUCCEEDED(hr) || InterlockedIncrement(&failures) <= 5)   // a lost device retries every frame
        Log("IDirect3DDevice9::Reset -> 0x%08lX (%ux%u)", hr, pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0);
    if (SUCCEEDED(hr)) failures = 0;
    if (g_imguiReady && SUCCEEDED(hr)) ImGui_ImplDX9_CreateDeviceObjects();
    return hr;
}

static bool HookDevice(IDirect3DDevice9* dev, const char* source)
{
    void** vt = *reinterpret_cast<void***>(dev);
    Log("Hooking %s device %p, vtable %p [%s]", source, dev, vt, ModuleOf(vt).c_str());
    bool ok = SwapSlot(vt, 17, (void*)hkPresent, "Device::Present");
    ok &= SwapSlot(vt, 16, (void*)hkReset, "Device::Reset");
    ok &= SwapSlot(vt, 42, (void*)hkEndScene, "Device::EndScene");
    IDirect3DDevice9Ex* ex = nullptr;
    if (SUCCEEDED(dev->QueryInterface(IID_IDirect3DDevice9Ex, (void**)&ex)) && ex) {
        SwapSlot(*reinterpret_cast<void***>(ex), 121, (void*)hkPresentEx, "DeviceEx::PresentEx");
        ex->Release();
    }
    IDirect3DSwapChain9* sc = nullptr;
    if (SUCCEEDED(dev->GetSwapChain(0, &sc)) && sc) {
        SwapSlot(*reinterpret_cast<void***>(sc), 3, (void*)hkSwapPresent, "SwapChain::Present", kSwapChain);
        sc->Release();
    }
    return ok;
}

// The game's own device can come from a different d3d9 than our throwaway one (FusionFix
// puts its own d3d9.dll in front and can run the game on a bundled DXVK), so we also catch
// the real device the moment the game creates it.
static HRESULT WINAPI hkCreateDevice(IDirect3D9* d3d, UINT a, D3DDEVTYPE t, HWND w, DWORD f, D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out)
{
    auto o = (CreateDevice_t)Orig(d3d, 16, kD3D);
    HRESULT hr = o(d3d, a, t, w, f, pp, out);
    Log("IDirect3D9::CreateDevice -> 0x%08lX, device %p", hr, out ? (void*)*out : nullptr);
    if (SUCCEEDED(hr) && out && *out) HookDevice(*out, "game's");
    return hr;
}

static HRESULT WINAPI hkCreateDeviceEx(IDirect3D9Ex* d3d, UINT a, D3DDEVTYPE t, HWND w, DWORD f, D3DPRESENT_PARAMETERS* pp,
                                       D3DDISPLAYMODEEX* mode, IDirect3DDevice9Ex** out)
{
    auto o = (CreateDeviceEx_t)Orig(d3d, 20, kD3D);
    HRESULT hr = o(d3d, a, t, w, f, pp, mode, out);
    Log("IDirect3D9Ex::CreateDeviceEx -> 0x%08lX, device %p", hr, out ? (void*)*out : nullptr);
    if (SUCCEEDED(hr) && out && *out) HookDevice(*out, "game's");
    return hr;
}

// Logs which render and input paths are live, so "menu doesn't show" or "mouse doesn't
// work" can be diagnosed from the log alone.
static DWORD WINAPI Watchdog(LPVOID)
{
    LONG lastFrames = -1;
    for (int i = 0;; ++i) {
        Sleep(i < 12 ? 5000 : 60000);
        AcquireSRWLockShared(&g_slotLock);
        for (auto& s : g_slots) {
            static std::vector<void*> reported;
            void* key = &s.vtable[s.index];
            bool seen = false;
            for (void* r : reported) seen |= r == key;
            if (s.vtable[s.index] != s.detour && !seen) {
                reported.push_back(key);
                Log("Watchdog: %s slot was replaced by %s", s.name, ModuleOf(s.vtable[s.index]).c_str());
            }
        }
        ReleaseSRWLockShared(&g_slotLock);
        LiveState live = Features::Live();
        if (i < 12 || g_cntFrames == lastFrames)
            Log("Watchdog: Present=%ld PresentEx=%ld SwapPresent=%ld EndScene=%ld Reset=%ld overlayFrames=%ld | scriptTicks=%u inGame=%d | mouseMsgs=%ld keyMsgs=%ld rawInput=%ld rawCalls=%ld dinput=%ld diWheel=%ld diKeyEv=%ld polledClicks=%ld",
                g_cntPresent, g_cntPresentEx, g_cntSwapPresent, g_cntEndScene, g_cntReset, g_cntFrames, live.ticks, live.inGame,
                g_cntMouseMsg, g_cntKeyMsg, g_cntRawInput, g_cntRawCalls, g_cntDInput, g_cntDIMouseEv, g_cntDIKeyEv, g_cntPolledClicks);
        lastFrames = g_cntFrames;
    }
    return 0;
}

bool Hooks::InstallRenderHooks()
{
    Log("d3d9.dll in use: %s", ModuleOf((const void*)GetProcAddress(GetModuleHandleA("d3d9.dll"), "Direct3DCreate9")).c_str());
    LogLoadedModules();

    // Every device from one d3d9.dll shares a vtable, so a throwaway device tells us where
    // the game's Present lives.
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = g_module;
    wc.lpszClassName = L"RiffedMenuIVDummy";
    RegisterClassExW(&wc);
    HWND wnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, g_module, nullptr);

    bool ok = false;
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (d3d) {
        D3DPRESENT_PARAMETERS pp{};
        pp.Windowed = TRUE;
        pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
        pp.BackBufferFormat = D3DFMT_UNKNOWN;
        pp.hDeviceWindow = wnd;
        IDirect3DDevice9* dev = nullptr;
        HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, wnd,
                                       D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_DISABLE_DRIVER_MANAGEMENT, &pp, &dev);
        if (SUCCEEDED(hr) && dev) {
            ok = HookDevice(dev, "dummy");
            dev->Release();
        } else {
            Log("Dummy CreateDevice failed: 0x%08lX", hr);
        }
        SwapSlot(*reinterpret_cast<void***>(d3d), 16, (void*)hkCreateDevice, "IDirect3D9::CreateDevice", kD3D);
        d3d->Release();
    } else {
        Log("Direct3DCreate9 failed");
    }
    using Create9Ex_t = HRESULT(WINAPI*)(UINT, IDirect3D9Ex**);
    if (auto create9ex = (Create9Ex_t)GetProcAddress(GetModuleHandleA("d3d9.dll"), "Direct3DCreate9Ex")) {
        IDirect3D9Ex* d3dex = nullptr;
        if (SUCCEEDED(create9ex(D3D_SDK_VERSION, &d3dex)) && d3dex) {
            void** vt = *reinterpret_cast<void***>(d3dex);
            SwapSlot(vt, 16, (void*)hkCreateDevice, "IDirect3D9Ex::CreateDevice", kD3D);
            SwapSlot(vt, 20, (void*)hkCreateDeviceEx, "IDirect3D9Ex::CreateDeviceEx", kD3D);
            d3dex->Release();
        }
    }
    DestroyWindow(wnd);
    UnregisterClassW(wc.lpszClassName, g_module);
    if (HANDLE t = CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr)) CloseHandle(t);
    return ok;
}

// ===========================================================================
// Input: DirectInput8, raw input, cursor
// ===========================================================================

// While the menu has the input, a gamepad must read as untouched: sticks centred, nothing pressed.
static void NeutralJoystick(void* self, DWORD size, void* data)
{
    static std::map<std::pair<void*, DWORD>, LONG> centres;
    auto centreOf = [&](DWORD offset) {
        auto key = std::make_pair(self, offset);
        auto it = centres.find(key);
        if (it != centres.end()) return it->second;
        DIPROPRANGE r{};
        r.diph.dwSize = sizeof(r);
        r.diph.dwHeaderSize = sizeof(DIPROPHEADER);
        r.diph.dwObj = offset;
        r.diph.dwHow = DIPH_BYOFFSET;
        LONG c = 32767;
        if (SUCCEEDED(((IDirectInputDevice8W*)self)->GetProperty(DIPROP_RANGE, &r.diph))) c = (r.lMin + r.lMax) / 2;
        centres[key] = c;
        return c;
    };
    memset(data, 0, size);
    auto* js = (DIJOYSTATE*)data;
    const DWORD axes[] = { DIJOFS_X, DIJOFS_Y, DIJOFS_Z, DIJOFS_RX, DIJOFS_RY, DIJOFS_RZ, DIJOFS_SLIDER(0), DIJOFS_SLIDER(1) };
    LONG* fields[] = { &js->lX, &js->lY, &js->lZ, &js->lRx, &js->lRy, &js->lRz, &js->rglSlider[0], &js->rglSlider[1] };
    for (int i = 0; i < 8; ++i) *fields[i] = centreOf(axes[i]);
    for (DWORD& pov : js->rgdwPOV) pov = 0xFFFFFFFF;
}

// Which device/format the game polls (diagnostics: tells us how it reads the mouse).
static void LogStateSizeOnce(void* dev, DWORD size)
{
    static std::set<std::pair<void*, DWORD>> seen;
    static SRWLOCK lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&lock);
    bool fresh = seen.size() < 32 && seen.insert({ dev, size }).second;
    ReleaseSRWLockExclusive(&lock);
    if (fresh) Log("GetDeviceState: device %p, %lu bytes (%s)", dev, (unsigned long)size,
                   size == 256 ? "keyboard" : size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2) ? "mouse" : "other");
}

template <int N> struct DIHook {
    static inline GetDeviceState_t oState = nullptr;
    static inline GetDeviceData_t  oData  = nullptr;
    static HRESULT WINAPI State(void* self, DWORD size, LPVOID data)
    {
        HRESULT hr = oState(self, size, data);
        InterlockedIncrement(&g_cntDInput);
        LogStateSizeOnce(self, size);
        if (SUCCEEDED(hr) && Captured() && data) {
            DIResetIfAsked();
            DIFromState(self, size, data);
            if (size == sizeof(DIJOYSTATE) || size == sizeof(DIJOYSTATE2)) NeutralJoystick(self, size, data);
            else memset(data, 0, size);                        // keyboard and mouse: nothing pressed, no movement
        }
        return hr;
    }
    static HRESULT WINAPI Data(void* self, DWORD objSize, LPDIDEVICEOBJECTDATA rgdod, LPDWORD inOut, DWORD flags)
    {
        HRESULT hr = oData(self, objSize, rgdod, inOut, flags);
        InterlockedIncrement(&g_cntDInput);
        if (SUCCEEDED(hr) && Captured() && inOut) {
            DIResetIfAsked();
            if (!(flags & DIGDD_PEEK)) DIFromData(self, objSize, rgdod, *inOut);
            *inOut = 0;
        }
        return hr;
    }
};

using SetCursorPos_t      = BOOL(WINAPI*)(int, int);
using ClipCursor_t        = BOOL(WINAPI*)(const RECT*);
using GetRawInputData_t   = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
using GetRawInputBuffer_t = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);
static SetCursorPos_t      oSetCursorPos = nullptr;
static ClipCursor_t        oClipCursor   = nullptr;
static GetRawInputData_t   oGetRawInputData = nullptr;
static GetRawInputBuffer_t oGetRawInputBuffer = nullptr;
static BOOL WINAPI hkSetCursorPos(int x, int y) { return Captured() ? TRUE : oSetCursorPos(x, y); }
static BOOL WINAPI hkClipCursor(const RECT* r)  { return oClipCursor(Captured() ? nullptr : r); }

static UINT WINAPI hkGetRawInputData(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT header)
{
    UINT r = oGetRawInputData(h, cmd, data, size, header);
    InterlockedIncrement(&g_cntRawCalls);
    if (Captured() && cmd == RID_INPUT && data && r != (UINT)-1 && r >= sizeof(RAWINPUTHEADER)) {
        auto* ri = (RAWINPUT*)data;
        if (ri->header.dwType == RIM_TYPEMOUSE && (ri->data.mouse.usButtonFlags & RI_MOUSE_WHEEL) && !MouseMsgsLive())
            DIMouseWheel((SHORT)ri->data.mouse.usButtonData);   // the game reads the mouse this way under Proton
        if (ri->header.dwType == RIM_TYPEMOUSE) { ri->data.mouse.lLastX = ri->data.mouse.lLastY = 0; ri->data.mouse.usButtonFlags = 0; ri->data.mouse.usButtonData = 0; }
        else if (ri->header.dwType == RIM_TYPEKEYBOARD) { ri->data.keyboard.VKey = 0xFF; ri->data.keyboard.MakeCode = 0; }
    }
    return r;
}

static UINT WINAPI hkGetRawInputBuffer(PRAWINPUT data, PUINT size, UINT header)
{
    UINT r = oGetRawInputBuffer(data, size, header);
    if (Captured() && data && r != (UINT)-1) return 0;   // drained, but the game sees nothing
    return r;
}

bool Hooks::InstallInputHooks()
{
    void* stateFns[4]; void* dataFns[4]; int n = 0;
    auto collect = [&](void* devIface) {
        void** vt = *reinterpret_cast<void***>(devIface);
        for (int i = 0; i < n; ++i) if (stateFns[i] == vt[9]) return;
        if (n < 4) { stateFns[n] = vt[9]; dataFns[n] = vt[10]; ++n; }
    };

    IDirectInput8A* dia = nullptr;
    IDirectInput8W* diw = nullptr;
    if (SUCCEEDED(DirectInput8Create(g_module, DIRECTINPUT_VERSION, IID_IDirectInput8A, (void**)&dia, nullptr))) {
        for (REFGUID g : { GUID_SysKeyboard, GUID_SysMouse }) {
            IDirectInputDevice8A* d = nullptr;
            if (SUCCEEDED(dia->CreateDevice(g, &d, nullptr))) { collect(d); d->Release(); }
        }
        dia->Release();
    }
    if (SUCCEEDED(DirectInput8Create(g_module, DIRECTINPUT_VERSION, IID_IDirectInput8W, (void**)&diw, nullptr))) {
        for (REFGUID g : { GUID_SysKeyboard, GUID_SysMouse }) {
            IDirectInputDevice8W* d = nullptr;
            if (SUCCEEDED(diw->CreateDevice(g, &d, nullptr))) { collect(d); d->Release(); }
        }
        diw->Release();
    }
    Log("DirectInput: %d distinct device implementation(s)", n);

    bool ok = n > 0;
    if (n > 0) { ok &= Hook(stateFns[0], DIHook<0>::State, &DIHook<0>::oState, "DIDevice::GetDeviceState#0");
                 ok &= Hook(dataFns[0],  DIHook<0>::Data,  &DIHook<0>::oData,  "DIDevice::GetDeviceData#0"); }
    if (n > 1) { ok &= Hook(stateFns[1], DIHook<1>::State, &DIHook<1>::oState, "DIDevice::GetDeviceState#1");
                 ok &= Hook(dataFns[1],  DIHook<1>::Data,  &DIHook<1>::oData,  "DIDevice::GetDeviceData#1"); }
    if (n > 2) { ok &= Hook(stateFns[2], DIHook<2>::State, &DIHook<2>::oState, "DIDevice::GetDeviceState#2");
                 ok &= Hook(dataFns[2],  DIHook<2>::Data,  &DIHook<2>::oData,  "DIDevice::GetDeviceData#2"); }
    if (n > 3) { ok &= Hook(stateFns[3], DIHook<3>::State, &DIHook<3>::oState, "DIDevice::GetDeviceState#3");
                 ok &= Hook(dataFns[3],  DIHook<3>::Data,  &DIHook<3>::oData,  "DIDevice::GetDeviceData#3"); }

    HMODULE user32 = GetModuleHandleA("user32.dll");
    ok &= Hook((void*)GetProcAddress(user32, "SetCursorPos"), hkSetCursorPos, &oSetCursorPos, "user32!SetCursorPos");
    ok &= Hook((void*)GetProcAddress(user32, "ClipCursor"), hkClipCursor, &oClipCursor, "user32!ClipCursor");
    ok &= Hook((void*)GetProcAddress(user32, "GetRawInputData"), hkGetRawInputData, &oGetRawInputData, "user32!GetRawInputData");
    ok &= Hook((void*)GetProcAddress(user32, "GetRawInputBuffer"), hkGetRawInputBuffer, &oGetRawInputBuffer, "user32!GetRawInputBuffer");
    return ok;
}
