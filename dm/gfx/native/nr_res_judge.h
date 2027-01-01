// The automatic resolution's rule (nr_tex.c nr_res_frame, every 60 frames): which scale the 3D is drawn at next. Pure; test: ../tests/t_res_judge.c
//   The phone is asked to finish a frame's work in 75 to 90 % of it (android/app/jni/power_pace.h) and slows its GPU down until it takes about that long, whatever the
//   picture. Until 12-28 heat cut the time a frame may take, to 23.3 ms of 33.3, while the clocks aimed at 25: every scale looked too slow, one after the other down
//   to the floor, and the way up (under 60 % of the budget) never opened, cool phone or not. Found in Legends: Z-A first (12-27, host/za_res.c there). So:
//   - over budget is measured against the whole frame, and never at a time the clocks were asked for;
//   - heat takes the size to 90 % or 80 % and no lower: less to draw in the same time is what cools;
//   - up also when the GPU takes no longer than it was asked to: then the clocks have room. If not, the step is taken back and the next try waits twice as long
#ifndef NR_RES_JUDGE_H
#define NR_RES_JUDGE_H
#include <string.h>
static const float RES_STEPS[] = { 1.0f, 0.9f, 0.8f, 0.7f, 0.6f, 0.5f, 0.4f, 0.33f, 0.25f };
enum { RJ_N = sizeof RES_STEPS / sizeof *RES_STEPS, RJ_NEED = 3, RJ_NEED_MAX = 48, RJ_SOON = 5, RJ_GOOD = 30, RJ_EVEN = 60 };   // (checks of 60 frames: 2 s at 30)
enum { RJ_STAY, RJ_SLOW, RJ_UNEVEN, RJ_HEAT, RJ_ROOM, RJ_CLOCKS };
typedef struct { double avg, whole, target; float cur, top, floor, heat; int uneven; } rj_in;   // ms: the GPU's average, the whole frame, what the clocks aim at (0: nobody asks); of the
                                                                                                //   full width: now, the settings' most, the least; heat: what it leaves of the budget, 1 all
typedef struct { int hot, cool, up_ok, need, raised, since, even_hold; float even_cap; } res_judge;
static inline int rj_hot(int l, float h) {   // 0, 1, 2: down at 88 % and 76 % of the budget, back at 95 % and 84 %
    if (!(h > 0) || h >= 0.95f) return 0;
    if (h <= 0.76f) return 2;
    if (h <= 0.88f) return l == 2 && h < 0.84f ? 2 : 1;
    return l ? 1 : 0;
}
static inline float rj_top(const res_judge *j, float top, float floor_) {   // the most to draw now, the heat counted
    float t = RES_STEPS[j->hot] < floor_ ? floor_ : RES_STEPS[j->hot]; return t < top ? t : top; }
static inline float rj_step(res_judge *j, const rj_in *in, int *why) {   // the scale wanted (in->cur: as it is)
    *why = RJ_STAY; if (!j->need) j->need = RJ_NEED;
    j->hot = rj_hot(j->hot, in->heat); float top = rj_top(j, in->top, in->floor), cur = in->cur;
    if (cur > top + 0.001f) { *why = RJ_HEAT; j->up_ok = j->raised = 0; j->cool = 1; return top; }
    if (j->cool > 0) { j->cool--; return cur; }
    if (j->since < 1000) j->since++;
    if (j->raised && j->since >= RJ_GOOD) { j->raised = 0; j->need = RJ_NEED; }   // (a minute that went well)
    if (j->even_hold > 0 && --j->even_hold == 0) j->even_cap = 0;
    if (in->uneven) { j->even_cap = cur; j->even_hold = RJ_EVEN; }   // (not back to this scale for 2 minutes)
    int asked = in->target > 0 && in->avg <= 1.06 * in->target;
    if ((in->avg > 0.9 * in->whole && !(asked && in->avg <= 0.96 * in->whole)) || in->uneven) {
        float d = cur; for (int i = 0; i < RJ_N; i++) if (RES_STEPS[i] < cur - 0.02f) { d = RES_STEPS[i]; break; }
        j->up_ok = 0; if (d < in->floor - 0.001f || d >= cur) return cur;
        if (j->raised && j->since <= RJ_SOON) j->need = j->need * 2 > RJ_NEED_MAX ? RJ_NEED_MAX : j->need * 2;
        j->raised = 0; j->cool = 1; *why = in->uneven ? RJ_UNEVEN : RJ_SLOW; return d; }
    float up = cur; for (int i = RJ_N - 1; i >= 0; i--) if (RES_STEPS[i] > cur + 0.02f) { up = RES_STEPS[i]; break; }
    if (up > top) up = top;
    if (up <= cur + 0.001f || (j->even_cap > 0 && up >= j->even_cap - 0.001f)) { j->up_ok = 0; return cur; }
    double r = (double)up * up / ((double)cur * cur);   // (the pixels a step up adds; the GPU's time grows less than that, so this errs on staying)
    int fits = in->avg < 0.6 * in->whole && in->avg * r < 0.8 * in->whole;
    if (!fits && !asked) { j->up_ok = 0; return cur; }
    if (++j->up_ok < j->need) return cur;
    j->up_ok = 0; j->raised = 1; j->since = 0; j->cool = 1; *why = fits ? RJ_ROOM : RJ_CLOCKS; return up;
}
#endif
