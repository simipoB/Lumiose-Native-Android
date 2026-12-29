// Direct touch look for Legends: Z-A 2.0.2 (arc_look.c's, for this game's cameras): a finger dragged on the screen turns the game's own camera by exactly what it moved
// How it goes in: three steps the game makes once a frame are wrapped, the game's own code stays as it is
//   - main+0xd36c74 reads the pad for the camera into a record the cameras share: the right stick at +0, "the stick turns the camera" at +0x24. The step does so only while its
//     owner's +0x158 is set (the player steers the camera); else the record is zeros. After it, what the finger moved since the last frame is taken, once, and "turns" is set, so the camera's own
//     turning behind the player holds off as it does for the stick
//   - main+0x370e20, the camera around the player. It has two extras of its own that it adds each frame and clears: a yaw in radians at +0x158 and a height at +0x15c (0 low, looking up, to 1).
//     The movement goes there, so the game's limits and its way of wrapping the angle stay
//   - main+0xdf69c0, the camera on a target: its angles away from the target at +0x15c (yaw) and +0x160 (pitch), limited by the step itself. In use while +0x158 is set and the record's +0xa10 says there is a target
//   Both cameras get the same movement, as both get the same stick. With ZL held touch_ui.c stays with the stick: the game switches targets with it
// The direct way is trusted only once the player steers, the record was seen at rest and a camera of the two steps; until then, and with any other camera, touch_ui.c steers through the stick
// tests: t_za_look.c (this file on the PC), and with the game's own code in an emulator (GalarArceus-Kit/engine-tools/za-look/zlcmp.py)
#include "za_look.h"
#include <stdatomic.h>
#include <string.h>
static zl_game G;
static uint8_t *_Atomic g_rec;                 // the record the player steers; NULL: does not steer now
static _Atomic uint32_t g_frame; static float g_x, g_y; static int g_rest;   // (the steps of a frame follow each other: one thread at a time)
static float f(const uint8_t *p, int o) { float v; memcpy(&v, p + o, 4); return v; }
static void set(uint8_t *p, int o, float v) { memcpy(p + o, &v, 4); }
void zl_init(const zl_game *g) { G = *g; atomic_store(&g_rec, NULL); atomic_store(&g_frame, 0); g_x = g_y = 0; g_rest = 0; }

void zl_input(uint8_t *self, void *ctx) {
    G.input(self, ctx);
    uint8_t *r = G.record(self); if (!r) return;
    if (!self[ZL_STEERS]) { uint8_t *was = r; if (atomic_compare_exchange_strong(&g_rec, &was, NULL)) { float a, b; G.take(&a, &b); g_x = g_y = 0; } return; }
    atomic_store(&g_rec, r);
    g_rest = f(r, 0) == 0 && f(r, 4) == 0 && !r[ZL_TURNS];
    G.take(&g_x, &g_y); atomic_fetch_add(&g_frame, 1);
    if (g_x != 0 || g_y != 0) r[ZL_TURNS] = 1;
}
// this frame's movement for one of the cameras, once
static int mine(uint8_t *self, uint32_t *last) {
    uint8_t *r = atomic_load(&g_rec); if (!r || G.record(self) != r) return 0;
    G.seen(g_rest); uint32_t n = atomic_load(&g_frame); if (*last == n) return 0;
    *last = n; return g_x != 0 || g_y != 0;
}
void zl_orbit(uint8_t *self, void *ctx) {
    static uint32_t last; if (!mine(self, &last)) { G.orbit(self, ctx); return; }
    float y0 = f(self, ZL_YAW), h0 = f(self, ZL_HEIGHT), y1 = y0 - g_x * G.turn, h1 = h0 - g_y * G.height;
    set(self, ZL_YAW, y1); set(self, ZL_HEIGHT, h1); G.orbit(self, ctx);
    if (f(self, ZL_YAW) == y1 && f(self, ZL_HEIGHT) == h1) { set(self, ZL_YAW, y0); set(self, ZL_HEIGHT, h0); }   // (not used: paused, or on its way back behind the player. Not kept for later)
}
void zl_target(uint8_t *self, void *ctx) {
    static uint32_t last; uint8_t *r = atomic_load(&g_rec);
    if (r && self[ZL_ON] && r[ZL_HAS_TARGET] && mine(self, &last)) { set(self, ZL_T_YAW, f(self, ZL_T_YAW) - g_x * G.turn); set(self, ZL_T_PITCH, f(self, ZL_T_PITCH) + g_y * G.turn); }
    G.target(self, ctx);
}
