#pragma once
#include <cstdint>
#include <cstring>
#include <type_traits>

// Bridge to Aru's C++ ScriptHook (ScriptHook.dll 0.5.1, made to work on the Complete Edition
// by aCompleteEditionHook.asi).
//
// ScriptHook is built with MSVC and exports C++ classes, which MinGW can't link against
// directly. We only need four things from it, all reached through GetProcAddress:
//   - ScriptThread's constructor and its vtable, so we can build a ScriptThread object and
//     point its per-frame RunTick slot at our own function (see scripthook.cpp),
//   - ScriptHookManager::RegisterThread, which runs that thread inside the game's script
//     engine, so natives are called from a real game script context,
//   - Game::GetNativeAddress, which turns a native's name into its handler.
//
// A native handler is a plain cdecl function taking a call context (args in, result out).
namespace SH {

// Core side: native calls. The thread itself is registered by the loader (sh_thread.cpp).
bool Loaded();                     // the loader registered our script thread

void* Resolve(const char* name);   // native handler by name, nullptr (logged once) if unknown

// Layout of rage::scrNativeCallContext as ScriptHook's NativeContext builds it.
// Natives with a Vector3* out-parameter (GET_BLIP_COORDS...) don't write through the pointer:
// they record it in vecOut[], write the value into vecTmp[] and count it in dataCount. The
// caller copies vecTmp -> *vecOut afterwards (ScriptHook's SetVectorResults; Invoke below).
struct ScrVec4 { float x, y, z, w; };
struct NativeContext {
    void*    ret;
    uint32_t argCount;
    void*    args;
    uint32_t dataCount;
    float*   vecOut[4];
    ScrVec4  vecTmp[4];
    uint32_t reserved[4];
    uint32_t stack[16];
};
static_assert(sizeof(NativeContext) == 16 + 16 + 64 + 16 + 64, "NativeContext layout");

extern "C" void sh_call_native(void* fn, NativeContext* ctx);   // keeps ESP intact whatever the native does

template <typename T> inline uint32_t Arg(T v)
{
    if constexpr (std::is_same_v<T, float>) { uint32_t u; memcpy(&u, &v, 4); return u; }
    else if constexpr (std::is_same_v<T, double>) { float f = (float)v; uint32_t u; memcpy(&u, &f, 4); return u; }
    else if constexpr (std::is_pointer_v<T>) return (uint32_t)(uintptr_t)v;
    else return (uint32_t)v;
}

template <typename R, typename... A> inline R Invoke(void* fn, A... a)
{
    static_assert(sizeof...(A) <= 16, "too many native arguments");
    if (!fn) return R();
    NativeContext c{};
    c.ret = c.stack;
    c.args = c.stack;
    c.argCount = sizeof...(A);
    uint32_t i = 0;
    ((c.stack[i++] = Arg(a)), ...);
    (void)i;
    sh_call_native(fn, &c);
    for (uint32_t v = 0; v < c.dataCount && v < 4; ++v)
        if (c.vecOut[v]) { c.vecOut[v][0] = c.vecTmp[v].x; c.vecOut[v][1] = c.vecTmp[v].y; c.vecOut[v][2] = c.vecTmp[v].z; }
    if constexpr (std::is_same_v<R, void>) return;
    else if constexpr (std::is_same_v<R, bool>) return c.stack[0] != 0;
    else { R r; memcpy(&r, c.stack, sizeof(R)); return r; }
}

}

// NATIVE(ret, NAME, args...): looks NAME up once per call site, then calls it.
#define NATIVE(R, name, ...) \
    SH::Invoke<R>([] { static void* f = SH::Resolve(#name); return f; }() __VA_OPT__(,) __VA_ARGS__)
