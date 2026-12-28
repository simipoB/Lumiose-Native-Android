// The game's own functions with ours around them (dt.h is the tool; loader.c wraps() calls this after every other patch)
//   Legends: Z-A 2.0.2: one automatic resolution instead of two, the game's and the renderer's (za_res.c; DM_ZA_RES=0: both, each for itself, as before)
#if defined(__ANDROID__) && defined(__aarch64__)
#include "dm.h"
#include "dt.h"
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
int dm_wraps(uint8_t *base, uint64_t text_end, dt_area *a, int game, int (*ok)(uint64_t off, uint32_t bytes)) {
    enum { ZA = 4 }; return game == ZA ? za_res(base, text_end, a, ok) : 0;
}
#endif
