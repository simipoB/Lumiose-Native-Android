// The automatic resolution's way back up where the game does not steer its own (nr_tex.c nr_res_frame, DM_NR_RES_UP), on a phone made up here: nr_tex.c itself on lavapipe, its GPU's time
//   told by this file. The phone's GPU slows down until a frame takes what the clocks aim at (android_main.c hint_target: 75 % of the frame, 85 % under battery saver): so the time never says that there is room, and until 12-31
//   (DM_NR_RES_UP=0) one heavy moment left such a scene small for good. Beside it: heat and the settings' scale are kept, a scene that is too much for good is not tried again and again,
//   and where the game steers nothing here moves.   t_res_up.sh
#include "../native/nr_tex.c"
#include <sys/mman.h>
uint32_t gr_za_unmapped; int rsel_native(void) { return 1; } int gr_pool_del_try(void) { return 1; } void gr_pool_del_end(void) {}
static int fails;
typedef struct { int pct; } power_pace; static void pp_init(power_pace *p) { p->pct = 75; } static int pp_saver(double b, int pct, int on) { (void)b; (void)pct; (void)on; return 85; }   // (hint_target's)
#define CHECK(c, ...) do { int ok_ = (c); printf("%s: ", ok_ ? "ok" : "FAIL"); printf(__VA_ARGS__); puts(""); fflush(stdout); fails += !ok_; } while (0)
static power_pace P; static double B = 1000 / 30., work_, clk = 1, topclk = 1, gms = -1, late; static int asked = 1, saver, steered, changes; static float share = 1, lowest, most;
double nr_gpu_last_ms(void) { return gms; }
double dm_clock_target_ms(void) { return asked ? (saver ? pp_saver(B, P.pct, 1) : P.pct) * B / 100 : 0; }
static void play(double sec) {
    static int busy = 24; int n = (int)(sec * 1000 / B); double l = 0; changes = 0; lowest = 2; most = 0;
    for (int i = 0; i < n; i++) {
        float s = nr_res_total(), was = nr_res_scale(); double w = work_ * (0.3 + 0.7 * s * s) * (1 + 0.04 * (rand() / (double)RAND_MAX * 2 - 1)), t = w / clk, target = dm_clock_target_ms(); if (!(target > 0)) target = B * 0.75; l += t > 1.02 * B;
        double to = w / target; to = to > topclk ? topclk : to < 0.12 ? 0.12 : to; clk += (to - clk) * (to > clk ? 0.3 : 0.08); if (clk > topclk) clk = topclk;   // (up in a few frames, down slower)
        gms = t; if (steered) nr_res_game(share, 0);
        if (busy) { busy--; nr_sub_begin(); nr_sub_commit(); }   // (submissions only while images are being replaced: the old ones are kept 8 frames)
        nr_res_frame();
        float now = nr_res_scale(); if (now != was) { changes++; busy = 24; } if (now < lowest) lowest = now; if (now > most) most = now; }
    late = 100 * l / n;
}
#define IS(a) (fabsf(nr_res_scale() - (a)) < 0.01f)
#define SAY(s) printf("   " s ": %.0f %% now, %.0f %% at the least, %d changes, %.1f %% late, clock %.2f\n", nr_res_scale() * 100, lowest * 100, changes, late, clk)
static void fresh(double w) { steered = 1; share = 1; nr_res_host(1); nr_res_heat(1); topclk = clk = 1; asked = 1; saver = 0; work_ = 12; play(4); steered = 0; usleep(600000); work_ = w; pp_init(&P); }   // (the game steers for a moment: this renderer's scale is back at the top, its counts anew)
static tex_t tex(uint8_t *p, int w, int h, int fl) { tex_t t; memset(&t, 0, sizeof t); t.d.target = NVN_TEXTURE_TARGET_2D; t.d.format = NVN_FORMAT_RGBA8; t.d.width = w; t.d.height = h; t.d.depth = 1; t.d.levels = 1; t.d.flags = fl; t.mem = p; t.L.size = (uint64_t)w * h * 4; return t; }
int main(int c, char **v) {
    int mem = c > 1 && !strcmp(v[1], "mem"); if (mem) setenv("DM_NR_RES_MEM", "0.70", 1);
    int old = getenv("DM_NR_RES_UP") && !strcmp(getenv("DM_NR_RES_UP"), "0"); srand(5); setenv("DM_NR_RES_SCALE", "auto", 1); setenv("DM_NR_RES_MIN", "0.5", 1); setenv("DM_NR_RES_ASYNC", "0", 1); setenv("DM_FPS_TARGET", "30", 1); nr_init(); if (!N.dev) return 2;
    uint8_t *p = mmap(NULL, 32 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); nr_pool_add(p, 32 << 20); tex_t a = tex(p, 640, 360, 0); if (!nr_img_for(&a)) { puts("FAIL: no image"); return 1; }
    pp_init(&P); printf("== %s\n", old ? "DM_NR_RES_UP=0: the way up as until 12-31" : "the way up as it is");
#ifdef RES_MEM
    if (mem) { fresh(60); play(20); CHECK(nr_res_scale() < 0.65f, "a phone short of memory (70 %% at the most), too much: %.0f %%", nr_res_scale() * 100); work_ = 18; play(90); CHECK(IS(0.7f) && most < 0.71f, "back to its 70 %% and no higher: %.0f %%", nr_res_scale() * 100);
        printf("SUMMARY: %s\n", fails ? "FAILED" : "all right"); fflush(stdout); _exit(fails != 0); }
#endif
    fresh(18); play(120); CHECK(IS(1) && !changes, "a scene that fits: the full picture, no change");
    work_ = 60; play(20); SAY("a heavy moment"); CHECK(nr_res_scale() < 0.75f, "too much: lower"); work_ = 18; play(90); SAY("over");
    if (old) { CHECK(nr_res_scale() < 0.75f, "and it stays there, with the clock down at %.2f (the fault)", clk); printf("SUMMARY: %s\n", fails ? "FAILED" : "all right"); fflush(stdout); _exit(fails != 0); }
    CHECK(IS(1), "the full picture again within a minute and a half");
    fresh(18); topclk = 0.45; nr_res_heat(0.7f); play(120); SAY("warm, its clocks held"); CHECK(nr_res_scale() < 0.95f, "a warm phone that cannot: lower"); topclk = 1; play(120); SAY("the clocks free, still warm"); CHECK(IS(0.8f), "while it is warm no higher than 80 %%"); nr_res_heat(1); play(60); SAY("cool"); CHECK(IS(1), "cool again: the full picture");
    fresh(18); nr_res_host(0.85f); work_ = 60; play(20); CHECK(nr_res_scale() < 0.75f, "85 %% set, too much: %.0f %%", nr_res_scale() * 100); work_ = 18; play(90); CHECK(IS(0.85f) && most < 0.86f, "back to exactly what is set: %.0f %%", nr_res_scale() * 100);
    for (int w = 36; w <= 60; w += 12) { fresh(w); play(30); play(600); printf("   %d ms at the top clock\n", w); SAY("ten minutes"); CHECK(late < 4 && changes <= 24, "too much for good: few late frames, few changes"); }
    fresh(18); asked = 0; work_ = 60; play(20); float at = nr_res_scale(); work_ = 18; play(60); CHECK(nr_res_scale() <= at + 0.001f, "no clocks asked for: its time says 75 %% of the frame and nothing says there is room (as before)"); work_ = 5; play(5); topclk = 1; clk = 1; for (int i = 0; i < 40 && !IS(1); i++) { clk = 1; play(1); } CHECK(nr_res_scale() > at, "a quick GPU goes up all the same (%.0f %%)", nr_res_scale() * 100);
    fresh(18); saver = 1; work_ = 60; play(20); work_ = 18; play(90); SAY("battery saver, a heavy moment over"); CHECK(IS(1), "battery saver's clocks (85 %% of the frame) do not hold it down");
    fresh(60); steered = 1; share = 0.63f; play(60); CHECK(IS(1) && !changes, "the game steers: nothing moves here"); steered = 0; usleep(600000); play(4); CHECK(nr_res_scale() < 0.75f, "it stops, the scene still heavy: straight to %.0f %%", nr_res_scale() * 100); steered = 1; share = 1; work_ = 18; play(3); CHECK(IS(1), "it steers again: ours is out of the way at once"); play(60); CHECK(IS(1) && !changes, "and stays");
    printf("SUMMARY: %s\n", fails ? "FAILED" : "all right"); fflush(stdout); _exit(fails != 0);
}
