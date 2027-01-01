// The game's own functions with ours around them (dt.h is the tool; loader.c wraps() calls this after every other patch)
//   Legends: Z-A 2.0.2: one automatic resolution instead of two, the game's and the renderer's (za_res.c; DM_ZA_RES=0: both, each for itself, as before)
//   Legends: Z-A 2.0.2: a finger's drag turns the cameras directly (za_look.c; DM_TOUCH_LOOK=0: through the stick as before; DM_LOOK_TURN, DM_LOOK_HEIGHT as in arc_look.c)
#if defined(__ANDROID__) && defined(__aarch64__)
#include "dm.h"
#include "dt.h"
#include "za_look.h"
#include "za_res.h"
#include <stdlib.h>
#include <string.h>
int dm_loading(void) __attribute__((weak));   // nvn_frame.c: a loading screen shows
extern int nr_res_limits(double *, float *, float *) __attribute__((weak)); extern void nr_res_game(float, int) __attribute__((weak)); extern double nr_gpu_last_ms(void) __attribute__((weak)); extern int rsel_native(void) __attribute__((weak));
extern float nr_res_heat_left(void) __attribute__((weak)); extern double dm_clock_target_ms(void) __attribute__((weak));
// The game's function, once a frame on its main thread: x0 its controller
static void (*g_zr_orig)(uint8_t *, void *);
static void za_res_step(uint8_t *c, void *t) {
    static int native = -1, timed, said, stuck; if (native < 0) native = rsel_native && rsel_native();
    double ms = nr_gpu_last_ms(); if (ms > 0) timed = 1;
    if (!native || !timed || !zr_dynamic(c)) { g_zr_orig(c, t); return; }          // (another renderer, no times, or a level the scene has fixed: the game's own)
    zr_in in = { .ms = ms }; int cur, least; memcpy(&cur, c + ZR_LEVEL, 4); memcpy(&least, c + ZR_LEAST, 4);
    if (cur < 0 || cur >= ZR_LEVELS) { g_zr_orig(c, t); return; }
    in.hold = !nr_res_limits(&in.budget, &in.floor, &in.ceiling) || (dm_loading && dm_loading());
    in.heat = nr_res_heat_left ? nr_res_heat_left() : 1; in.target = dm_clock_target_ms ? dm_clock_target_ms() : 0;
    if (in.target > in.budget) in.target = 0;   // (60 wanted and not reached: the clocks follow the longer frame, and to be as quick as that says nothing about 60)
    int want = zr_judge(&in, cur, least), keep = zr_before(c, want); g_zr_orig(c, t); zr_after(c, keep);
    zr_now s; zr_get(&s); int now; memcpy(&now, c + ZR_LEVEL, 4); stuck = now == want ? 0 : stuck + 1;
    if (stuck < 30) nr_res_game(zr_share(now), now >= s.floor_level);               // (a game that does not follow for a second does not judge: the renderer's own goes on)
    if (now != cur && said < 200) { said++; LOG("DM_ZA_RES: level %d -> %d (%.0f %% of the width; the scene's least %d, the heat's %d): GPU %.1f ms of %.1f, the clocks aim at %.1f; the next step up after %d s with room", cur, now, zr_share(now) * 100, least, s.heat, s.avg, in.budget, in.target, s.need); }
}
static int za_res(uint8_t *base, uint64_t text_end, dt_area *a, int (*ok)(uint64_t off, uint32_t bytes)) {
    enum { STEP = 0x112e74 }; static const uint32_t w[4] = { 0xd10183ffu, 0x6d0223e9u, 0xa9037bfdu, 0xa90457f6u }; const char *e = getenv("DM_ZA_RES"), *st = getenv("DM_NR_RES_START");
    if ((e && !atoi(e)) || !nr_res_limits || !nr_res_game || !nr_gpu_last_ms) return 0;
    if (STEP + 16 > text_end || memcmp(base + STEP, w, 16) || !ok(STEP, 16)) { LOG("[RED] DM_ZA_RES: main+%#x differs: the game's own automatic resolution stays", STEP); return 0; }
    if (!a->p && !dt_open(a, base, text_end)) { LOG("[RED] wraps: no room near the game's code"); return 0; }
    static void *orig; zr_reset(st ? strtof(st, NULL) : 1.f);
    if (dt_replace(a, base + STEP, (void *)za_res_step, &orig)) { LOG("[RED] DM_ZA_RES: not in: the game's own automatic resolution stays"); return 0; }
    g_zr_orig = (void (*)(uint8_t *, void *))orig; LOG("DM_ZA_RES: one automatic resolution: the game's levels, judged by ours; the renderer's stands aside meanwhile (0 in env.txt: both)"); return 1;
}
// ---------- Z-A: the finger turns the cameras (za_look.c)
void dm_look_on(void); void dm_look_take(float *, float *); void dm_look_seen(int);
static float look_env(const char *k, float d, float lo, float hi) { const char *e = getenv(k); float v = e ? strtof(e, NULL) : d; return v >= lo && v <= hi ? v : d; }
static int za_look(uint8_t *base, uint64_t text_end, dt_area *a, int (*ok)(uint64_t off, uint32_t bytes)) {
    const char *e = getenv("DM_TOUCH_LOOK"); if (e && !strcmp(e, "0")) return 0;
    enum { RECORD = 0xc7da0 }; static const uint32_t rec[4] = { 0xd10103ffu, 0xa9017bfdu, 0xf90013f5u, 0xa9034ff4u };
    static const struct { uint32_t off, w[4]; void *ours; } W[3] = { { 0xd36c74, { 0xd104c3ffu, 0xa90e7bfdu, 0xf9007bfcu, 0xa9105ff8u }, (void *)zl_input },
        { 0x370e20, { 0xd10703ffu, 0x6d143befu, 0xf900cbfcu, 0x6d1533edu }, (void *)zl_orbit }, { 0xdf69c0, { 0xd10783ffu, 0x6d143befu, 0x6d1533edu, 0x6d162bebu }, (void *)zl_target } };
    int good = RECORD + 16 <= text_end && !memcmp(base + RECORD, rec, 16); for (int i = 0; i < 3; i++) good = good && W[i].off + 16 <= text_end && !memcmp(base + W[i].off, W[i].w, 16) && ok(W[i].off, 16);
    if (!good) { LOG("[RED] direct touch look: the camera code differs: through the stick"); return 0; }
    if (!a->p && !dt_open(a, base, text_end)) { LOG("[RED] wraps: no room near the game's code"); return 0; }
    // (ours call the game's own through g: it starts as three that never run, the game has no thread here yet. A place that fails leaves the others as plain calls)
    static void *orig[3]; int n = 0; for (; n < 3; n++) if (dt_replace(a, base + W[n].off, W[n].ours, &orig[n])) break;
    zl_init(&(zl_game){ .input = (zl_step)orig[0], .orbit = (zl_step)orig[1], .target = (zl_step)orig[2], .record = (uint8_t *(*)(uint8_t *))(void *)(base + RECORD), .take = dm_look_take, .seen = dm_look_seen,
        .turn = look_env("DM_LOOK_TURN", 1.75f, 0.1f, 10.0f), .height = look_env("DM_LOOK_HEIGHT", 0.9f, 0.05f, 5.0f) });
    if (n < 3) { LOG("[RED] direct touch look: only %d of 3 places: through the stick", n); return n; }
    dm_look_on(); LOG("direct touch look for Legends: Z-A 2.0.2: the camera around the player and the one on a target take the finger's movement"); return n;
}

int dm_wraps(uint8_t *base, uint64_t text_end, dt_area *a, int game, int (*ok)(uint64_t off, uint32_t bytes)) {
    enum { ZA = 4 }; return game == ZA ? za_res(base, text_end, a, ok) + za_look(base, text_end, a, ok) : 0;
}
#endif
