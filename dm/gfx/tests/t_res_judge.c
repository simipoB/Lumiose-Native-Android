// The automatic resolution's rule (native/nr_res_judge.h) on a phone made up here: its GPU slows down until a frame takes what the clocks aim at (power_pace.h, the
//   app's own code), and heat narrows the budget. The rule before 12-28 beside it: it must show the fault (down to the floor on a warm phone, and stuck there).
//   gcc -O2 -Wall t_res_judge.c -lm && ./a.out
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../native/nr_res_judge.h"
#include "../../android/app/jni/power_pace.h"
static int bad; static void ck(int ok, const char *s) { printf("%s: %s\n", ok ? "ok" : "FAIL", s); bad += !ok; }
static res_judge J; static power_pace P; static int old_rule, ups, cool, asked;
static double B, work, clk, topclk, heat, late, odd; static float cur, top, fl, lowest; static int changes;
static float old_step(double avg) {   // nr_res_frame as it was
    double b = B * heat; if (cool > 0) { cool--; return cur; }
    int k = 0; while (k + 1 < RJ_N && RES_STEPS[k] > cur + 0.001f) k++;
    float down = k + 1 < RJ_N ? RES_STEPS[k + 1] : cur, up = k > 0 ? RES_STEPS[k - 1] : 1; if (up > top + 0.001f) up = cur;
    if (avg > 0.9 * b && down >= fl - 0.001f && down < cur) { ups = 0; cool = 1; return down; }
    if (avg < 0.6 * b && avg * up * up / (cur * cur) < 0.8 * b && up > cur) { if (++ups >= 3) { ups = 0; cool = 2; return up; } } else ups = 0;
    return cur;
}
static void play(double sec) {
    double sum = 0; int n = 0, frames = (int)(sec * 1000 / B); changes = 0; late = 0; lowest = cur;
    for (int i = 0; i < frames; i++) {
        double w = work * (0.3 + 0.7 * cur * cur) * (1 + 0.04 * (rand() / (double)RAND_MAX * 2 - 1)), t = w / clk, target = P.pct * B / 100; late += t > 1.02 * B;
        pp_frame(&P, t > B ? t : B, B, 8, t, cur < (old_rule ? top : rj_top(&J, top, fl)) - 0.04f);
        double to = w / target; to = to > topclk ? topclk : to < 0.12 ? 0.12 : to; clk += (to - clk) * (to > clk ? 0.3 : 0.08); if (clk > topclk) clk = topclk;   // (up in a few frames, down slower)
        sum += t; if (++n < 60) continue;
        int why; rj_in in = { sum / n, B, asked ? target : 0, cur, top, fl, (float)heat, rand() < odd * RAND_MAX }; sum = 0; n = 0;
        float x = old_rule ? old_step(in.avg) : rj_step(&J, &in, &why); if (x != cur) { changes++; cur = x; }
        if (cur < lowest) lowest = cur;
        if (cur < fl - 0.001f || cur > 1) ck(0, "within its limits");
    }
    late = 100 * late / frames;
}
static void start(double w, double fps) { srand(5); memset(&J, 0, sizeof J); pp_init(&P); B = 1000 / fps; work = w; clk = topclk = heat = 1; cur = top = 1; fl = 0.5f; ups = cool = 0; asked = 1; odd = 0; }
#define SAY(s) printf("   " s ": %.0f %% now, %.0f %% at the least, %d changes, %.1f %% late\n", cur * 100, lowest * 100, changes, late)
#define IS(a) (fabsf(cur - (a)) < 0.01f)
int main(void) {
    old_rule = 1; start(18, 30); play(60); heat = 0.7; play(120); SAY("before 12-28, warm"); ck(IS(0.5f), "the old rule goes to the floor on a warm phone (the fault)");
    heat = 1; play(120); SAY("and cool again"); ck(cur < 0.95f, "and does not come back (the fault)"); old_rule = 0;
    start(18, 30); play(300); ck(IS(1) && !changes, "a cool phone: the full picture, no change"); double c0 = clk;
    heat = 0.7; play(180); SAY("warm"); ck(IS(0.8f) && lowest > 0.79f, "a warm phone: 80 % and no lower"); ck(clk < 0.92 * c0, "and it runs at lower clocks");
    heat = 1; play(40); SAY("cool again"); ck(IS(1), "cool again: the full picture within 40 s");
    start(18, 30); heat = 0.9; play(120); ck(IS(1) && !changes, "a little warm: the full picture"); int c = 0; for (int i = 0; i < 40; i++) { heat = i & 1 ? 0.82 : 0.86; play(5); if (i > 2) c += changes; } ck(!c, "heat to and fro: no change");
    start(18, 30); play(10); work = 60; play(20); SAY("a heavy moment"); ck(cur < 0.75f, "too much: lower"); work = 18; play(60); SAY("over"); ck(IS(1), "the heavy moment over: the full picture within a minute");
    for (int w = 34; w <= 60; w += 13) { start(w, 30); play(30); play(600); printf("   %d ms at the top clock\n", w); SAY("10 minutes"); ck(late < 4 && changes <= 24, "a heavy scene for good: few late frames, few changes"); }
    start(18, 30); topclk = 0.5; play(20); play(300); SAY("clocks held at half"); ck(late < 4 && cur < 0.95f, "a capped GPU: the picture gives way"); topclk = 1; play(120); ck(IS(1), "and is back once the cap goes");
    start(9, 60); play(60); heat = 0.7; play(60); SAY("60 fps, warm"); ck(IS(0.8f), "60 fps, warm: 80 %"); heat = 1; play(30); ck(IS(1), "60 fps, cool again: full");
    start(18, 30); top = 0.65f; cur = 0.65f; heat = 0.7; play(120); ck(IS(0.65f), "720p set: heat takes nothing more"); work = 50; topclk = 0.6; play(20); ck(cur < 0.62f && cur > 0.49f, "but a slow GPU does"); work = 18; topclk = 1; play(120); ck(IS(0.65f), "and back to exactly what is set");
    start(18, 30); fl = 0.7f; heat = 0.6; work = 90; play(60); ck(IS(0.7f), "never under the floor"); start(18, 30); fl = 0.9f; heat = 0.6; play(20); ck(IS(0.9f), "heat neither");
    start(18, 30); odd = 1; play(12); ck(cur < 0.95f, "shown unevenly: lower"); float at = cur; odd = 0; play(60); ck(cur < 0.95f, "not back to the uneven scale at once"); (void)at; play(180); ck(IS(1), "back after 2 minutes");
    start(18, 30); asked = 0; heat = 0.7; play(60); ck(IS(0.8f), "nobody asks for clocks: heat's 80 % all the same");
    printf("t_res_judge: %s\n", bad ? "WRONG" : "all right"); return bad != 0;
}
