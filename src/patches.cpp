// Port changes to the game's own behaviour (HOOKS / PATCHES in
// tools/recomp/lift.py). Each hook runs with synced registers right before the
// instruction it is attached to. Keep this list short and documented in
// docs/TECHNICAL.md ("Port changes").
#include "recomp/runtime.h"

#include <cstdlib>
#include <chrono>
#include <cstring>
#include <initializer_list>
#include <cstdio>
#include <vector>

namespace {
constexpr uint32_t kFullLabel = 0x65f0e8u;  // "DISPLAY SIZE: < FULL>" (24-byte slot)
void put_label(const char* text) {
    char slot[24] = {};
    std::strncpy(slot, text, sizeof slot - 1);
    std::memcpy(rt_mem + kFullLabel, slot, sizeof slot);
}
}  // namespace

// 0x4fb244: `cmp [ebp-0x1bc], 4; ja` picks the DISPLAY SIZE label from
// value-1 (5 labels). Value 6 (WIDE, allowed by the 0x4fc444 patch) reuses
// the FULL case with the slot's text swapped.
extern "C" void rt_hook_display_label(Cpu* c) {
    const uint32_t slot = c->ebp - 0x1bcu;
    const uint32_t index = rt_rd32(slot);
    if (index == 5) {
        put_label("DISPLAY SIZE: < WIDE>");
        rt_wr32(slot, 4);
    } else if (index == 4) {
        put_label("DISPLAY SIZE: < FULL>");
    }
}

extern "C" uint32_t rt_guest_call(uint32_t va, unsigned nargs, const uint32_t* args);

// ---- port menu cheats and live data (src/port_menu.cpp)
#include "pad_names.h"
#include "platform.h"
#include "port.h"

// 0x5b02f0 entry: MegaMan's message handler (thiscall), runs every frame with
// the input message: remember the player object for the save editor.
extern "C" void rt_hook_player(Cpu* c) {
    g_player = c->ecx;
    g_player_frame = rt_frame_count();
}

// 0x5b0130 entry: MegaMan::applyDamage(this, damage): health -= damage +
// this[0x3e4], death at 0. Infinite health cancels the whole amount, so the HUD
// and the hurt animation still run.
extern "C" void rt_hook_damage(Cpu* c) {
    static const bool dev_god = std::getenv("RECOMP_GOD") != nullptr;  // development runs
    if (!g_cheats.infinite_health && !dev_god) return;
    const uint32_t extra = rt_rd32(c->ecx + 0x3e4u);
    rt_wr32(c->esp + 4u, (uint32_t)(-(int32_t)extra));
}

// 0x420eb0 entry: SaveManager::setWeaponEnergy(this, index, float). Infinite
// weapon energy stores the maximum instead.
extern "C" void rt_hook_set_energy(Cpu* c) {
    if (!g_cheats.infinite_ammo) return;
    float max;
    std::memcpy(&max, rt_mem + mmu::kMaxWeaponEnergy, 4);
    if (max > 0 && max < 1000) std::memcpy(rt_mem + c->esp + 8u, &max, 4);
}

// Right after MegaMan's GameParam lookups (value in ST(0)):
// 0x5a9ef3 / 0x5af76c: jump velocity (0xccf2a219) x the jump height setting.
static float g_jump_speed = 325.0f;  // |jump velocity| last used (Moon Jump keeps it)
extern "C" void rt_hook_jump_velocity(Cpu* c) {
    double& v = c->st[c->top & 7u];
    if (g_cheats.jump_multiplier != 1.0f) v *= g_cheats.jump_multiplier;
    if (v != 0) g_jump_speed = (float)(v < 0 ? -v : v);
}
// 0x5af037: the upward speed a released Jump is cut to (0xab528d4a, -50; the
// game then keeps sign(vy) * min(|vy|, 50)). Moon Jump cuts to 0: you drop
// as soon as Jump is released.
extern "C" void rt_hook_jump_cut(Cpu* c) {
    if (g_cheats.moon_jump) c->st[c->top & 7u] = 0.0;
}
// 0x5af591, every frame of MegaMan's Fall state ([ebp-0xa8] = MegaMan), after
// gravity (vy += gravity * dt, 0x5af4c8), the fall-speed clamp and the bounce,
// right before the move uses vy (float +0x64). Moon Jump: while Jump (action
// 0x1e, held query 0x441db0) is held, vy is set to the jump speed against
// gravity, so gravity never accumulates. That holds in any Fall: off a ladder,
// and after a ceiling (the move zeroes vy, the next frame rises again). On
// release vy is reset to 0 and gravity starts from there. "Up" is against the
// sign of the gravity global (0x6c5598; negated in gravity-flip zones).
extern "C" void rt_hook_moon_jump(Cpu* c) {
    static bool floating = false;
    static unsigned last_frame = 0;
    const unsigned frame = rt_frame_count();
    if (frame - last_frame > 1) floating = false;  // left Fall since (landed, ladder, hurt...)
    last_frame = frame;
    if (!g_cheats.moon_jump) { floating = false; return; }
    const uint32_t p = rt_rd32(c->ebp - 0xa8u);
    if (!p) return;
    float gravity, vy;
    std::memcpy(&gravity, rt_mem + 0x6c5598u, 4);
    std::memcpy(&vy, rt_mem + p + 0x64u, 4);
    const float up = gravity < 0 ? 1.0f : -1.0f;
    const Cpu saved = *c;
    c->eax = 0x1e;
    rt_guest_call(0x441db0u, 0, nullptr);
    const bool held = (c->eax & 0xffu) != 0;
    *c = saved;
    if (held) {
        vy = up * g_jump_speed;
        floating = true;
    } else if (floating) {
        vy = 0;  // drop from here, gravity starts fresh
        floating = false;
    } else {
        return;
    }
    std::memcpy(rt_mem + p + 0x64u, &vy, 4);
}

// ---- A confirms, B cancels in menus (in addition to the game's own buttons);
// on PlayStation Cross confirms and Circle cancels, so the two are the other way round.
// Bindings are FUN_004412d0(input, context, action, code, 0, 0, 0x143) on the
// input manager *[0x6c55fc]. Menu context 4: confirm 0x1d (Enter/Start), back
// 0x26 (Escape). Virtual pad (imports_sdl.cpp): A = button 3 (code 0x14e),
// B = button 1 (0x14c). Hooked after the factory defaults (0x4fc22c, 0x5dd1bc),
// after options.xopts' joystick controls are applied (0x440f93), and after the
// mapping screens rebind a button (0x4fd106 controller, 0x4fd43f keyboard),
// which rebinds every action of the old button and could drop these.
extern "C" uint32_t rt_guest_call(uint32_t va, unsigned nargs, const uint32_t* args);
extern "C" void rt_hook_menu_buttons(Cpu* c) {
    const uint32_t input = rt_rd32(0x6c55fcu);
    static const bool trace = std::getenv("RECOMP_TRACE_STATES") != nullptr;
    if (trace) std::fprintf(stderr, "menu buttons: A/B bound (input %#x)\n", input);
    if (!input) return;
    const Cpu saved = *c;
    const bool south_confirms = rt_pad_style() == PadStyle::PlayStation;
    const uint32_t kBinds[][3] = {{4, 0x1d, south_confirms ? 0x14cu : 0x14eu},
                                  {4, 0x26, south_confirms ? 0x14eu : 0x14cu}};
    for (const auto& b : kBinds) {
        const uint32_t args[6] = {b[0], b[1], b[2], 0, 0, 0x143};
        c->ecx = input;
        rt_guest_call(0x4412d0u, 6, args);
    }
    *c = saved;  // the hooked code continues with its own registers
}

// Fast knockback. Hurt (0x5acbf0) and HurtSlide (0x5a8df0) count a timer at
// +0x178 down and leave the state when it reaches 0 (to Stand/Fall/ladder/jump,
// or back to Slide); setting it to 0 on their first update ends the hurt state
// on the next frame, before Mega Man is moved. HurtKnockback (0x5a9040, the push
// that lasts until Mega Man hits something, then Hurt) is skipped and goes to
// Hurt directly. Damage and the invincibility frames stay. fastcall, ecx = MegaMan.
extern "C" void rt_hook_fast_knockback(Cpu* c) {
    if (!g_cheats.fast_knockback || !c->ecx) return;
    rt_wr32(c->ecx + 0x60u, 0);    // no horizontal push
    rt_wr32(c->ecx + 0x178u, 0);   // hurt timer: done
}
extern "C" int rt_hook_fast_knockback_push(Cpu* c) {
    if (!g_cheats.fast_knockback || !c->ecx) return 0;
    const Cpu saved = *c;
    const uint32_t args[2] = {0x67daa0u /* "Hurt" */, saved.ecx + 4u};
    rt_guest_call(0x4405c0u, 2, args);  // cdecl: switch state by name
    *c = saved;
    return 1;
}

// Always charged Mega Buster shots. The weapon object (this): +4 current weapon,
// +0x170 charge level (1 half, 2 full), +0x177 charging. 0x61d280 (fastcall)
// fires the charged shot on release from that level; 0x61c510(this, flag,
// weapon) fires on press (weapon 0xd = current).
// Press (0x61c510 entry, skip hook): for the Mega Buster (weapon 0, not as
// Zero) fire a full charged shot through 0x61d280 and return 1 ("fired": the
// shooting pose follows). Release (0x61d280 entry): with the cheat on, a charge
// built by holding the button does not fire a second shot.
static bool g_buster_firing = false;
static bool buster_selected(const Cpu* c, uint32_t weapon) {
    if (!g_cheats.always_charged || !c->ecx || weapon != 0) return false;
    const uint32_t sm = rt_rd32(mmu::kSaveMgrPtr);
    return !(sm && rt_mem[sm + mmu::kCurrentSlot + 89u]);  // playing_as_zero: weapon 0 is not the buster
}
extern "C" int rt_hook_buster_press(Cpu* c) {
    uint32_t weapon = rt_rd32(c->esp + 8u);
    if (weapon == 0xd) weapon = rt_rd32(c->ecx + 4u);
    if (!buster_selected(c, weapon)) return 0;
    const uint32_t w = c->ecx;
    const Cpu saved = *c;
    rt_mem[w + 0x177u] = 1;
    rt_wr32(w + 0x170u, 2);
    g_buster_firing = true;
    rt_guest_call(0x61d280u, 0, nullptr);  // ecx = the weapon object
    g_buster_firing = false;
    *c = saved;
    c->eax = 1;
    return 1;
}
extern "C" void rt_hook_buster_release(Cpu* c) {
    if (g_buster_firing || !buster_selected(c, rt_rd32(c->ecx + 4u))) return;
    rt_mem[c->ecx + 0x177u] = 0;  // the release function then returns 0
}

// ---- Development: RECOMP_BENCH_GFX times the lifted SDL_gfx primitives the
// game uses for effects (filledTrigonRGBA: laser triangles; boxRGBA: flashes)
// on a 256x224 ARGB surface, and with a native version present checks that it
// draws exactly the same pixels.
namespace {
constexpr uint32_t kSdlCreateRGBSurface = 0x5843dc50u, kSdlFreeSurface = 0x5843f360u;
constexpr uint32_t kFilledTrigonRGBA = 0x58507040u, kBoxRGBA = 0x585038d0u;
uint32_t guest_call(Cpu* c, uint32_t va, std::initializer_list<uint32_t> args) {
    const Cpu saved = *c;
    std::vector<uint32_t> a(args);
    rt_guest_call(va, (unsigned)a.size(), a.data());
    const uint32_t r = c->eax;
    *c = saved;
    return r;
}
}  // namespace

extern "C" void rt_dev_bench(Cpu* c) {
    if (!std::getenv("RECOMP_BENCH_GFX")) return;
    const uint32_t surf = guest_call(c, kSdlCreateRGBSurface,
                                     {0, 256, 224, 32, 0xff0000u, 0xff00u, 0xffu, 0xff000000u});
    if (!surf) { std::fprintf(stderr, "bench: no surface\n"); return; }
    uint32_t seed = 12345;
    auto rnd = [&](uint32_t n) { seed = seed * 1103515245u + 12345u; return (seed >> 8) % n; };
    auto run = [&](const char* name, int n, bool tri) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) {
            const uint32_t r = rnd(256), g = rnd(256), b = rnd(256), a = 64 + rnd(192);
            if (tri)
                guest_call(c, kFilledTrigonRGBA, {surf, rnd(300) - 20, rnd(260) - 20, rnd(300) - 20, rnd(260) - 20,
                                                  rnd(300) - 20, rnd(260) - 20, r, g, b, a});
            else
                guest_call(c, kBoxRGBA, {surf, rnd(256), rnd(224), rnd(256), rnd(224), r, g, b, a});
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::fprintf(stderr, "bench: %d x %s: %.2f ms (%.3f ms each)\n", n, name, ms, ms / n);
    };
    run("filledTrigonRGBA", 500, true);
    run("boxRGBA", 500, false);
    {
        const uint32_t src = guest_call(c, kSdlCreateRGBSurface,
                                        {0, 64, 64, 32, 0xffu, 0xff00u, 0xff0000u, 0xff000000u});
        const double z = 2.0;
        uint32_t zw[2];
        std::memcpy(zw, &z, 8);
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 200; ++i) {
            const uint32_t out = guest_call(c, 0x5850b7c0u /* zoomSurface */, {src, zw[0], zw[1], zw[0], zw[1], 0});
            if (out) guest_call(c, kSdlFreeSurface, {out});
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::fprintf(stderr, "bench: 200 x zoomSurface 64x64 x2: %.2f ms (%.3f ms each)\n", ms, ms / 200);
        guest_call(c, kSdlFreeSurface, {src});
    }
    guest_call(c, kSdlFreeSurface, {surf});
}

// ---- Consoles: no keyboard, so OPTIONS has no MAP KEYBOARD INPUTS (its
// screen waits for key presses the console cannot send: a softlock). The
// options items are built from global label objects (MSVC std::string: text
// at +4 or *(+4) when capacity >= 16, size +0x14, capacity +0x18) and ids:
// "MAP KEYBOARD INPUTS" 0x6c6f74 with id 0x6c6f90 (0x39), and the " -" under
// it, 0x6c6e74 (used only there). Blanking both and giving the item id 0
// before the menu is first built leaves an empty row the cursor skips (the
// game already skips id 0 items when moving). RECOMP_NO_KEYBOARD_MENU
// previews it on desktop.
static bool no_keyboard_menu() {
#if defined(MMU_ANY_CONSOLE)
    return true;
#else
    static const bool on = std::getenv("RECOMP_NO_KEYBOARD_MENU") != nullptr;
    return on;
#endif
}
static void blank_string(uint32_t str) {
    const uint32_t size = rt_rd32(str + 0x14u), cap = rt_rd32(str + 0x18u);
    const uint32_t text = cap >= 16u ? rt_rd32(str + 4u) : str + 4u;
    if (text && size < 64u) std::memset(rt_mem + text, ' ', size);
}
// Once per frame from SDL_GL_SwapBuffers (the static initialisers have run);
// does its work on the first call.
extern "C" void rt_menu_tweaks() {
    static bool done = false;
    if (done || !no_keyboard_menu()) return;
    done = true;
    blank_string(0x6c6f74u);
    blank_string(0x6c6e74u);
    rt_wr32(0x6c6f90u, 0);
    // The mapping prompts (" PUSH KEY FOR UP" ... " PUSH KEY FOR START", .rdata
    // 0x65f2fc-0x65f3b8, 20-byte slots) say BUTTON instead of KEY; the new text
    // is shorter, so it fits in place.
    static const char kOld[] = " PUSH KEY FOR ";
    for (uint32_t a = 0x65f2fcu; a <= 0x65f3b8u; a += 4u) {
        char* str = (char*)(rt_mem + a);
        if (std::strncmp(str, kOld, sizeof kOld - 1) != 0) continue;
        char buf[32];
        std::snprintf(buf, sizeof buf, " BUTTON FOR %s", str + sizeof kOld - 1);
        std::memcpy(str, buf, std::strlen(buf) + 1);
    }
}
// Options update (0x4fc280, thiscall): items at this+0xff0 (vector, begin +0xc,
// end +0x10; 32-byte elements, id +0x1c), cursor this+0xfcc. The cursor starts
// on item 0, the now-blank row: move it to the first selectable item.
extern "C" void rt_hook_options_update(Cpu* c) {
    if (!no_keyboard_menu()) return;
    const uint32_t vec = c->ecx + 0xff0u;
    const uint32_t first = rt_rd32(vec + 0xcu), last = rt_rd32(vec + 0x10u);
    if (!first || last <= first || (last - first) / 32u > 64u) return;
    const uint32_t n = (last - first) / 32u;
    uint32_t cur = rt_rd32(c->ecx + 0xfccu);
    if (cur >= n || rt_rd32(first + 32u * cur + 0x1cu) != 0) return;
    for (uint32_t k = 1; k < n; ++k) {
        const uint32_t i = (cur + k) % n;
        if (rt_rd32(first + 32u * i + 0x1cu) != 0) { rt_wr32(c->ecx + 0xfccu, i); return; }
    }
}

// ---- Development: RECOMP_TRACE_STATES logs every state change (0x4405c0,
// cdecl (const char* name, machine)), and rt_last_state() lets the dev input
// script (RECOMP_AUTOPRESS, imports_sdl.cpp) wait for a state.
static char g_last_state[64] = "";
extern "C" const char* rt_last_state() { return g_last_state; }
extern "C" void rt_hook_state_change(Cpu* c) {
    const uint32_t name = rt_rd32(c->esp + 4u);
    if (!name) return;
    std::snprintf(g_last_state, sizeof g_last_state, "%s", (const char*)(rt_mem + name));
    static const bool trace = std::getenv("RECOMP_TRACE_STATES") != nullptr;
    if (trace) std::fprintf(stderr, "state: %s (machine %#x)\n", g_last_state, rt_rd32(c->esp + 8u));
}

// ---- Development: RECOMP_STAGE=<id> starts that stage (reconstruction/docs/continue_stages.txt)
// whichever one was selected. 0x50e610 (thiscall, stage id) creates the level.
extern "C" void rt_hook_load_stage(Cpu* c) {
    static const char* stage = std::getenv("RECOMP_STAGE");
    if (stage) rt_wr32(c->esp + 4u, (uint32_t)std::atoi(stage));
}
