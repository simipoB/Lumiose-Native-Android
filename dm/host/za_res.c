// Legends: Z-A 2.0.2: one automatic resolution instead of two
//   The game has its own (main+0x112e74, once a frame): seven levels, from the full picture down to 0.55 x 0.55, by the GPU's time over two frames: over 95 % of the frame's time a level down at
//     once, under 80 % for a second a level up again. Up it goes without asking whether the larger picture will fit: full, down, full, down, every second or two, in a scene that just does not fit.
//     What it draws smaller it enlarges with FSR, the interface stays sharp and nothing is made anew for it, so its levels are the better ones
//   The renderer has another (nr_tex.c nr_res_frame): the whole 3D drawn at 90, 80 ... %, judged every 60 frames, its images made anew each time. Both looked at the same time, and each took the
//     other's step for its own: together 0.55 x 0.75 of the width was possible, far below what either allows
//   Now this file judges, once a frame, and the game's function carries it out (it is still the game that changes its level, only what it reads before is laid out so that it comes to ours).
//     The renderer's stands aside while the game leaves the level to the GPU's time, and takes over in the scenes where the game does not
//   Down: 0.2 s over 95 % of the frame's time, and straight to the level that should fit. Up: one level, when the larger picture is counted to stay under 85 %, for 3 s; if it had to come down
//     again within 10 s, the next try waits twice as long, 48 s at the most; after a minute that went well it is 3 s again. (A scene that is all pixels comes to 91 % then: no reason to go down)
//   The clocks (12-27, a Galaxy S26+, version 127): the phone is asked to finish a frame's work in 75 to 90 % of it (power_pace.h) and slows its GPU down until it takes that long, whatever the picture.
//     Heat had cut the time a frame may take to 25.4 ms, the clocks aimed at 25.0: every level looked too slow, one after the other, down to 55 %, and the way up never opened, as no picture was ever
//     quicker. So now: over budget is measured against the whole frame. Heat takes a level (89 % of the width) or two (80 %) and no more: less to draw at the same time is what cools. And up it goes too
//     when the GPU takes no longer than it was asked to: then the clocks have room, or the try is taken back and the next one waits longer, as before
//   Put together from several frames (nr_temporal.c), 89 % of the width comes out as close to a finely drawn picture as the full size with the game's smoothing does (measured on the PC, also in
//     motion): then that level is taken as soon as the phone starts to warm, before the heat cuts anything. A cool phone keeps the full size
// test: t_za_res.c; with the game's own function in an emulator: GalarArceus-Kit/engine-tools/za-res/zrcmp.py
#include "za_res.h"
#include <math.h>
#include <string.h>
static const float AREA[ZR_LEVELS] = { 1.f, 0.8f, 0.64f, 0.52f, 0.4225f, 0.4225f, 0.3025f };
static const int NEXT[ZR_LEVELS] = { 1, 2, 3, 4, 6, 6, 6 }, PREV[ZR_LEVELS] = { 0, 0, 1, 2, 3, 4, 4 };   // (level 5 is level 4's size without FSR's first step: nothing to gain, as that step costs little now)
enum { MAXW = 64 };
static struct { int lv, floor, least, need, calm, settle, n, up_n, changed; double s[MAXW], up_sum, since_up, avg; int raised, heat; } R = { .need = 3 };
static int geti(const uint8_t *p, int o) { int v; memcpy(&v, p + o, 4); return v; }
static void puti(uint8_t *p, int o, int v) { memcpy(p + o, &v, 4); }
static void putd(uint8_t *p, int o, double v) { memcpy(p + o, &v, 8); }
float zr_share(int l) { return sqrtf(AREA[l < 0 ? 0 : l >= ZR_LEVELS ? ZR_LEVELS - 1 : l]); }
static void clear(int settle) { R.n = R.up_n = R.calm = 0; R.up_sum = 0; R.settle = settle; }
void zr_reset(float start) {
    memset(&R, 0, sizeof R); R.need = 3; if (!(start > 0)) start = 1;
    while (R.lv != NEXT[R.lv] && zr_share(R.lv) > start + 0.03f) R.lv = NEXT[R.lv];
}
int zr_dynamic(const uint8_t *c) { int f = geti(c, ZR_FORCED); return (f < 10 ? f : geti(c, ZR_FIXED)) == 1; }
// the level the heat asks for: down at 88 % and 76 % of the budget, back at 95 % and 84 %. even: the first one at 95 %, back at 98.5 %
static int heat_level(int l, float h, int even) {
    if (!(h > 0) || h >= (even ? 0.985f : 0.95f)) return 0;
    if (h <= 0.76f) return 2;
    if (h <= (even ? 0.95f : 0.88f)) return l == 2 && h < 0.84f ? 2 : 1;
    return l ? 1 : 0;
}
static void go(int lv) { R.lv = lv; R.changed++; clear(4); }
int zr_judge(const zr_in *in, int cur, int least) {
    if (least < 0) least = 0;
    if (least >= ZR_LEVELS) least = ZR_LEVELS - 1;
    double b = in->budget > 1 ? in->budget : 33.3; float ceil_ = in->ceiling > 0 && in->ceiling < 1 ? in->ceiling : 1;
    int fl = 0; while (NEXT[fl] != fl && zr_share(NEXT[fl]) * ceil_ >= in->floor - 0.035f) fl = NEXT[fl];
    R.floor = fl; R.least = least; if (R.lv > fl) go(fl);
    R.heat = heat_level(R.heat, in->heat, in->even); if (R.heat > fl) R.heat = fl;
    if (least < R.heat) least = R.heat;
    if (in->cap > 0 && in->cap < 0.95f) { int k = 0; while (NEXT[k] != k && zr_share(k) - in->cap > in->cap - zr_share(NEXT[k])) k = NEXT[k]; if (least < k) least = k; }   // (the nearest one: 90 % 1, 80 % 2, 75 and 70 % 3, 65 % 4)
    int at = R.lv > least ? R.lv : least;
    if (in->hold || cur != at) { clear(4); return at; }               // (loading; or the game is not there yet: these frames say nothing about this level)
    R.since_up += b;
    if (R.raised && R.since_up > 60000) { R.raised = 0; R.need = 3; }  // (a minute at the higher level)
    if (R.settle) { R.settle--; return at; }
    if (!(in->ms > 0) || in->ms > 1000) return at;
    int wd = (int)ceil(200 / b), wu = (int)ceil(1000 / b); if (wd < 3) wd = 3; if (wd > MAXW) wd = MAXW; if (wu < wd) wu = wd;
    double ms = in->ms < 2 * b ? in->ms : 2 * b; memmove(R.s + 1, R.s, sizeof R.s - sizeof *R.s); R.s[0] = ms; if (R.n < MAXW) R.n++;   // (one frame that took ever so long is one frame)
    if (R.n >= wd) {
        double sum = 0, high = 0; int over = 0; for (int i = 0; i < wd; i++) { sum += R.s[i]; if (R.s[i] > 0.9 * b) { over++; high += R.s[i]; } }
        R.avg = sum / wd;
        if (R.avg > 0.95 * b && 3 * over >= 2 * wd && at < fl) {
            high /= over; int l = at; do l = NEXT[l]; while (l < fl && high * (0.3 + 0.7 * AREA[l] / AREA[at]) > 0.92 * b);   // (counted from the heavy frames alone; a good part of a frame does not grow with its pixels: shadow maps, vertices)
            if (l > fl) l = fl;
            if (R.raised && R.since_up < 10000) { R.need = R.need * 2 < 48 ? R.need * 2 : 48; }
            R.raised = 0; go(l); return l > least ? l : least; } }
    R.up_sum += ms; if (++R.up_n < wu) return at;
    double avg = R.up_sum / R.up_n; R.up_sum = 0; R.up_n = 0; if (R.lv <= least) { R.calm = 0; if (R.lv > 0 && avg < 0.5 * b) R.lv = PREV[R.lv]; return at; }   // (under the scene's least: ours goes up behind it)
    int met = in->target > 0 && avg <= 1.06 * in->target, up = PREV[R.lv], fits = avg * (0.3 + 0.7 * AREA[up] / AREA[at]) < 0.85 * b; R.calm = fits || met ? R.calm + 1 : 0;
    if (R.calm >= R.need) { go(up); if (!fits) R.settle = (int)ceil(500 / b); R.raised = 1;   // (half a second for the clocks to follow)
        R.since_up = 0; at = up > least ? up : least; }
    return at;
}
int zr_before(uint8_t *c, int want) {
    int cur = geti(c, ZR_LEVEL), least = geti(c, ZR_LEAST); puti(c, ZR_WAIT, 0);
    if (want == cur) { puti(c, ZR_CALLS, 0); putd(c, ZR_SUM, 0); return least; }        // (its first frame of two: it only adds up)
    puti(c, ZR_CALLS, 1); puti(c, ZR_LEAST, want);
    if (want > cur) putd(c, ZR_SUM, 0);                                                    // (under the least level: it goes there at once, whatever the time)
    else { putd(c, ZR_SUM, -1e9); puti(c, ZR_LOW, 14); }                                   // (well under 80 %, for the fifteenth time: one level up, not past the least)
    return least;
}
void zr_after(uint8_t *c, int least) { puti(c, ZR_LEAST, least); }
void zr_get(zr_now *s) { *s = (zr_now){ R.lv, R.least, R.floor, R.need, R.changed, R.heat, R.avg }; }
