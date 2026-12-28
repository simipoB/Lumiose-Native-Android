// za_res.c on the PC: a made-up GPU (a part of its time grows with the pixels) and a made-up copy of the game's function
#include "../../host/za_res.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
static int bad; static void ck(int ok, const char *w) { if (!ok) { bad++; printf("WRONG: %s\n", w); } }
static uint8_t c[256]; static int I(int o) { int v; memcpy(&v, c + o, 4); return v; } static void SI(int o, int v) { memcpy(c + o, &v, 4); } static double D(int o) { double v; memcpy(&v, c + o, 8); return v; } static void SD(int o, double v) { memcpy(c + o, &v, 8); }
// the game's own step as main+0x112e74 has it (its emulated original: zrcmp.py)
static int blocked;
static void game(double ms, double b) {
    int mode = I(0x30) < 10 ? I(0x30) : I(0x10); if (mode < 1 || mode > 3 || blocked) return;
    if (I(0x50) >= 1) { SI(0x50, I(0x50) - 1); return; }
    int cur = I(0x40), n = I(0x28); SI(0x28, n + 1); SD(0x18, D(0x18) + ms); if (I(0x44) >= 1) SI(0x44, I(0x44) - 1);
    if (n < 1) return;
    double d = D(0x18) * 0.5 / b; int least = I(0xa0), l; SD(0x18, 0); SI(0x28, 0);
    if (d >= 0.95 || (mode == 1 && cur < least)) { l = cur + 1 <= least ? least : cur + 1; if (l > 6) l = 6; if (l != cur) SI(0x50, 2); SI(0x44, 30); }
    else { if (d > 0.8) return; SI(0x2c, I(0x2c) + 1); if (I(0x2c) < 15) return; l = cur - 1 > least ? cur - 1 : least; if (l < 0) l = 0; if (l != cur) SI(0x50, 2); }
    SI(0x2c, 0); if (mode == 1) SI(0x40, l);
}
static const double AR[7] = { 1, .8, .64, .52, .4225, .4225, .3025 };
static double B = 1000 / 30.0, full, fixed_ = 0.3; static float fl = 0.5f, ce = 1; static float cap; static int lag[4], hold, ours = 1; static double noise; static unsigned rnd = 1;
static double ms(void) { rnd = rnd * 1103515245u + 12345; double r = ((rnd >> 16 & 0x7fff) / 16384.0 - 1) * noise; return full * ce * ce * (fixed_ + (1 - fixed_) * AR[lag[3]]) * (1 + r); }   // (the time read is that of three frames ago)
static int changes, over; static double pix;
static void play(double sec) {
    changes = over = 0; pix = 0; int n = (int)(sec * 1000 / B);
    for (int i = 0; i < n; i++) {
        double t = ms(); int was = I(0x40), least0 = I(0xa0); over += t > B; pix += AR[lag[3]];
        if (ours && zr_dynamic(c)) { zr_in in = { .ms = t, .budget = B, .floor = fl, .ceiling = ce, .hold = hold, .heat = 1, .cap = cap }; int w = zr_judge(&in, was, I(0xa0)), k = zr_before(c, w); game(t, B); zr_after(c, k); ck(I(0xa0) == least0, "the scene's least level is put back"); if (!blocked) ck(was < w ? I(0x40) == w : was > w ? I(0x40) == was - 1 : I(0x40) == was, "the game goes where it is sent"); }
        else game(t, B);
        changes += I(0x40) != was; memmove(lag + 1, lag, 12); lag[0] = I(0x40);
    }
    pix /= n; over = over * 100 / n;
}
static void fresh(double f) { memset(c, 0, sizeof c); SI(0x30, 10); SI(0x10, 1); memset(lag, 0, sizeof lag); full = f; hold = blocked = 0; ce = 1; cap = 0; fl = 0.5f; noise = 0.04; zr_reset(1); }
// ---- with the phone's clocks: the GPU slows down until it takes what it is asked to (android_main.c hint_target), the heat narrows the budget. WHOLE ms at the top clock
#ifndef PCT
#define PCT 75   // (android_main.c hint_target; 80: battery saver)
#endif
static double clk = 1, topclk = 1, heat = 1; static int lowest, asked = 1, even; static double latep;
static void phone(double sec) {
    changes = lowest = 0; pix = latep = 0; int n = (int)(sec * 1000 / B);
    for (int i = 0; i < n; i++) {
        double w = ms(), t = w / clk; int was = I(0x40), l0 = I(0xa0); zr_now s; latep += t > 1.02 * B; pix += AR[lag[3]];
        double target = PCT * B / 100;
#ifdef OLD
        zr_in in = { .ms = t, .budget = B * heat, .floor = fl, .ceiling = ce };
#else
        zr_in in = { .ms = t, .budget = B, .floor = fl, .ceiling = ce, .heat = (float)heat, .target = asked ? target : 0, .even = even, .cap = cap };
#endif
        int want = zr_judge(&in, was, l0), k = zr_before(c, want); game(t, B); zr_after(c, k); zr_get(&s);
#ifdef OLD
        int shrt = I(0x40) > 0;
#else
        int shrt = s.level > 0;
#endif
        (void)shrt;
        double to = w / target; if (to > topclk) to = topclk; if (to < 0.12) to = 0.12; clk += (to - clk) * (to > clk ? 0.3 : 0.08); if (clk > topclk) clk = topclk;   // (up in a few frames, down slower)
        if (I(0x40) > lowest) lowest = I(0x40);
        changes += I(0x40) != was; memmove(lag + 1, lag, 12); lag[0] = I(0x40);
    }
    pix /= n; latep = latep * 100 / n;
}
static void start(double w) { fresh(w); fl = 0.55f; clk = topclk = 1; heat = 1; asked = 1; even = 0; }
static void clocks(void) {
    B = 1000 / 30.0;
    start(18); phone(30); ck(I(0x40) == 0, "clocks: a cool phone: the full picture"); heat = 0.76; phone(120); printf("a warm phone, 18 ms of work at the top clock: level %d at the most, %d at the end, %.0f %% of the pixels, %.1f %% late\n", lowest, I(0x40), pix * 100, latep);
    ck(lowest == 2 && I(0x40) == 2, "clocks: a warm phone gives two levels and no more"); double hot = clk; heat = 1; phone(30); ck(I(0x40) == 0, "clocks: cooler again: the full picture within 30 s"); ck(hot < 0.9 * clk, "clocks: and the warm phone ran at lower clocks");
    start(18); for (int i = 0; i < 40; i++) { heat = i % 2 ? 0.82 : 0.86; phone(5); if (i > 1) ck(!changes, "clocks: the heat going to and fro moves nothing"); }
    start(18); heat = 0.92; phone(60); ck(I(0x40) == 0 && !changes, "clocks: a little warm: the full picture"); heat = 0.7; fl = 0.85f; phone(20); ck(I(0x40) == 1, "clocks: the heat does not go under the floor");
    start(18); even = 1; heat = 0.97; phone(30); ck(I(0x40) == 0 && !changes, "even: a cool phone: the full picture"); heat = 0.94; phone(60); ck(I(0x40) == 1 && lowest == 1 && changes == 1, "even: starting to warm: one level"); heat = 0.8; phone(60); ck(I(0x40) == 1 && !changes, "even: warm: no lower than before");
    for (int i = 0; i < 40; i++) { heat = i % 2 ? 0.93 : 0.975; phone(5); ck(!changes, "even: the heat going to and fro moves nothing"); } heat = 0.75; phone(20); ck(I(0x40) == 2, "even: hot: two levels as before"); heat = 0.9; phone(20); ck(I(0x40) == 1, "even: less hot: one"); heat = 0.99; phone(20); ck(I(0x40) == 0, "even: cool again: full");
    start(18); even = 1; heat = 0.8; fl = 0.95f; phone(20); ck(I(0x40) == 0, "even: not under the floor");
    start(18); phone(10); full = 60; phone(3); int deep = I(0x40); ck(deep >= 3, "clocks: too much for the phone: down"); full = 18; phone(60); printf("after a heavy moment: level %d, then %d\n", deep, I(0x40)); ck(I(0x40) == 0, "clocks: the heavy moment over: the full picture within a minute");
    for (int w = 34; w <= 60; w += 13) { start(w); phone(10); phone(300); printf("a scene of %d ms at the top clock: level %d, %d changes in 5 minutes, %.1f %% late, %.0f %% of the pixels\n", w, I(0x40), changes, latep, pix * 100); ck(latep < 3 && changes <= 30, "clocks: too much for good: few late frames, few changes"); }
    start(18); topclk = 0.55; phone(120); printf("clocks held at 55 %%: level %d, %d changes, %.1f %% late\n", I(0x40), changes, latep); ck(latep < 3, "clocks: a capped GPU: the picture gives way, the frames stay on time"); topclk = 1; phone(90); ck(I(0x40) == 0, "clocks: and it is back once the cap goes");
    start(18); heat = 0.76; phone(20); heat = 0.96; phone(10); ck(I(0x40) == 0, "clocks: 96 % of the budget is not warm");
    start(50); phone(10); phone(300); ck(!changes, "clocks: a GPU at its top clock and slower than asked: no tries upwards that cannot work");
    start(18); asked = 0; heat = 0.76; phone(60); ck(I(0x40) == 2, "clocks: nobody asks: the heat's two levels all the same");
    B = 1000 / 60.0; start(9); phone(20); heat = 0.76; phone(60); ck(lowest == 2, "clocks: 60 pictures a second, warm: two levels"); heat = 1; phone(30); ck(I(0x40) == 0, "clocks: 60, cool again: full");
}
int main(void) {
    fresh(20); play(60); ck(!changes && I(0x40) == 0, "a light scene: the full picture, always");
    fresh(30.5); play(60); ck(!changes, "91 % of the frame's time: still full"); fresh(28); play(5); full = 300; play(0.034); full = 28; play(5); ck(!changes && I(0x40) == 0, "one frame of 300 ms moves nothing");
    fresh(34.8); play(3); ck(I(0x40) == 1 && changes == 1, "35 ms: one level"); fresh(50); play(1); ck(I(0x40) == 4 && changes == 1, "50 ms: straight to the level that fits"); play(60); ck(!changes && !over, "and it stays");
    // a scene that just does not fit: the game's own way against ours
    for (int f = 34; f <= 44; f += 2) { ours = 0; fresh(f); play(120); int gc = changes, go = over; double gp = pix; ours = 1; fresh(f); play(120); printf("full picture %d ms: the game's own %3d changes, %2d %% late, %3.0f %% of the pixels; ours %2d changes, %2d %% late, %3.0f %%\n", f, gc, go, gp * 100, changes, over, pix * 100);
        ck(changes <= 12 && changes <= gc && over <= 5, "few changes, few late frames"); }
    fresh(50); play(10); full = 18; play(20); ck(I(0x40) == 0, "a light scene again: full within 20 s"); fresh(60); fl = 0.75f; play(10); ck(I(0x40) == 3, "a strong phone's floor: 0.8 x 0.65"); fl = 0.6f; play(10); ck(I(0x40) == 4, "a middling one's: 0.65 x 0.65"); fl = 0.5f; play(10); ck(I(0x40) == 6, "a weak one's: 0.55 x 0.55");
    fresh(60); fl = 0.75f; ce = 0.7f; full = 90; play(10); ck(I(0x40) == 0, "the renderer at 70 % already: not below the floor together"); zr_now s; zr_get(&s); ck(s.floor_level == 0 && s.level == 0, "and it says it is at its floor");
    fresh(60); play(5); ck(I(0x40) == 6 || I(0x40) == 4, "low"); fl = 0.75f; play(0.5); ck(I(0x40) == 3, "the floor raised: up at once");
    fresh(20); SI(0xa0, 3); play(5); ck(I(0x40) == 3 && I(0xa0) == 3, "a scene's own least level is kept"); SI(0xa0, 0); play(8); ck(I(0x40) == 0, "and left when the scene is over");
    { static const float P[7] = { 0.9f, 0.85f, 0.8f, 0.75f, 0.7f, 0.65f, 0 }; static const int L[7] = { 1, 1, 2, 3, 3, 4, 0 }; fresh(20); for (int i = 0; i < 7; i++) { cap = P[i]; play(2); if (I(0x40) != L[i]) printf("%.2f: level %d\n", P[i], I(0x40)); ck(I(0x40) == L[i], "the player's 3D size: the nearest level"); play(20); ck(!changes, "and held there"); } }
    fresh(50); cap = 0.9f; play(5); ck(I(0x40) == 4, "the player's size and too slow for it: lower"); cap = 0.65f; fl = 0.75f; full = 20; play(5); ck(I(0x40) == 4, "the player's own word goes under the phone's floor"); cap = 0; play(20); ck(I(0x40) == 0, "taken back: full");
    start(18); cap = 0.75f; heat = 0.7f; phone(20); ck(I(0x40) == 3, "the player's size and the heat's: the smaller one, not both"); heat = 1; cap = 0;
    fresh(60); hold = 1; play(5); ck(!changes, "loading: nothing moves"); hold = 0; blocked = 1; play(5); ck(!changes, "held by the game: nothing moves"); blocked = 0; play(1); ck(I(0x40) >= 4, "then it does");
    fresh(50); play(5); int l = I(0x40); SI(0x30, 5); SI(0x40, -1); play(2); ck(I(0x40) == -1, "a full-screen menu: not ours"); SI(0x30, 10); SI(0x40, 0); play(0.2); ck(I(0x40) == l, "back from it: the level it had");
    fresh(20); zr_reset(0.8f); play(0.2); ck(I(0x40) == 2, "a start at 80 %"); play(20); ck(I(0x40) == 0, "goes up when there is room");
    B = 1000 / 60.0; fresh(25); play(1); ck(I(0x40) >= 3 && changes == 1, "60 pictures a second"); play(60); ck(changes <= 1 && over <= 2, "steady there");
    clocks();
    printf(bad ? "t_za_res: %d WRONG\n" : "t_za_res: all right\n", bad); return bad != 0;
}
