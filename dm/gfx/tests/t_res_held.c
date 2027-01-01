// 60 chosen and not reached: what the automatic resolution judges a frame against then (nr_tex.c res_held), on a phone made up here: nr_tex.c itself on lavapipe, the hold of nvn_fstep.h, the GPU's
//   time told by this file. Frames that do not fit in one refresh are each shown for two, and the phone's GPU slows down until a frame takes three quarters of that. Against 16.7 ms every picture
//   looked too slow then, and the scale sank to its floor while 60 came no nearer: DM_NR_RES_HELD=0 shows it.   t_res_held.sh
#define nr_frame_held_ms test_held_ms   // (this file's own, not nr_api.c's and gfx_state.c's, which are linked in)
#define g_nvn_game_work_avg_ns test_work_ns
#define g_nvn_step_wait test_step_wait
#include "../native/nr_tex.c"
#include "../nvn/nvn_fstep.h"
#include <sys/mman.h>
uint32_t gr_za_unmapped; int rsel_native(void) { return 1; } int gr_pool_del_try(void) { return 1; } void gr_pool_del_end(void) {} int dm_fps_goal(void) { return 60; }
static int fails;
#define CHECK(c, ...) do { int ok_ = (c); printf("%s: ", ok_ ? "ok" : "FAIL"); printf(__VA_ARGS__); puts(""); fflush(stdout); fails += !ok_; } while (0)
static nvn_fstep hold; static double period = 1000 / 60., work_, cpu_ms = 5, clk = 1, gms = -1, late; static int pinned, changes; static float lowest;
double nr_gpu_last_ms(void) { return gms; }
double dm_clock_target_ms(void) { return 0.75 * period; }
double nr_frame_held_ms(void) { return period; } _Atomic uint64_t g_nvn_game_work_avg_ns, g_nvn_step_wait; static int hitch; static double back_at;
static void play(double sec) {
    static int busy = 24; static double g1, g2; const double v = 1000 / 60.; double at = 0, l = 0; back_at = -1; int n = 0; changes = 0; lowest = 2;
    while (at < sec * 1000) {
        float s = nr_res_scale(), was = s; double w = work_ * (0.3 + 0.7 * s * s) * (1 + 0.04 * (rand() / (double)RAND_MAX * 2 - 1)), t = w / clk, to = w / dm_clock_target_ms(), m;
        to = to > 1 ? 1 : to < 0.12 ? 0.12 : to; clk += (to - clk) * (to > clk ? 0.3 : 0.08); if (pinned) clk = 1;   // (up in a few frames, down slower; pinned: a phone's performance mode)
        g2 = g1; g1 = gms; gms = t; double work = hitch > 0 ? 50 : cpu_ms; if (hitch > 0) hitch--; m = t > work ? t : work; double shown = m > period ? ceil(m / v - 0.02) * v : period; l += m > 1.02 * period; n++; at += shown; atomic_store(&g_nvn_game_work_avg_ns, (uint64_t)(cpu_ms * 1e6));
        nvn_fstep_next(&hold, shown / v, (g2 > work ? g2 : work) / v, 1, 2, 0); period = hold.k * v; if (hold.k > 1) back_at = -1; else if (back_at < 0) back_at = at / 1000;   // (the hold sees the newest finished frame's time)
        atomic_store(&g_nvn_step_wait, hold.once > 1 || hold.trial ? UINT64_MAX : 0);
        if (busy) { busy--; nr_sub_begin(); nr_sub_commit(); }   // (submissions only while images are being replaced: the old ones are kept 8 frames)
        nr_res_frame();
        float now = nr_res_scale(); if (now != was) { changes++; busy = 24; } if (now < lowest) lowest = now; }
    late = 100 * l / n;
}
#define SAY(s) printf("   " s ": %.0f %% of the width (at the least %.0f), %d changes, GPU %.1f ms, %.1f %% late, %d fps\n", nr_res_scale() * 100, lowest * 100, changes, gms, late, 60 / hold.k)
int main(void) {
    int old = getenv("DM_NR_RES_HELD") && !strcmp(getenv("DM_NR_RES_HELD"), "0"); srand(5); setenv("DM_NR_RES_SCALE", "auto", 1); setenv("DM_NR_RES_MIN", "0.5", 1); setenv("DM_NR_RES_ASYNC", "0", 1); setenv("DM_FPS_TARGET", "60", 1); nr_init(); if (!N.dev) return 2;
    uint8_t *p = mmap(NULL, 32 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); nr_pool_add(p, 32 << 20); tex_t a; memset(&a, 0, sizeof a);
    a.d.target = NVN_TEXTURE_TARGET_2D; a.d.format = NVN_FORMAT_RGBA8; a.d.width = 640; a.d.height = 360; a.d.depth = a.d.levels = 1; a.mem = p; a.L.size = 640 * 360 * 4; if (!nr_img_for(&a)) { puts("FAIL: no image"); return 1; }
    printf("== %s\n", old ? "DM_NR_RES_HELD=0: against 16.7 ms always, as until 12-31" : "as it is");
    hold.noonce = old;   // (nvn_fstep.h without its tries, as it was then)
    work_ = 9; play(30); CHECK(hold.k == 1 && nr_res_scale() > 0.99f, "60 fps and the full picture where the GPU has the time");
    if (!old) { int bad = 0; static const double w[] = { 2.4, 3, 3.4, 5, 9, 12 }; for (int i = 0; i < 6; i++) { work_ = w[i]; play(30); int ok = hold.k == 1; hitch = 4; play(15); if (!ok || hold.k != 1 || back_at < 0 || back_at > 2.5 || changes) { bad++; SAY("one hitch"); } }
        CHECK(!bad, "one hitch: 60 again within 2.5 s, the picture as it was"); work_ = 9; play(20); }
    work_ = 28; play(60); play(120); SAY("fast enough for 30 only");
    if (old) { CHECK(nr_res_scale() < 0.55f && hold.k == 2, "down to the floor, and 30 fps all the same (the fault)"); printf("SUMMARY: %s\n", fails ? "FAILED" : "all right"); fflush(stdout); _exit(fails != 0); }
    CHECK(nr_res_scale() > 0.99f && hold.k == 2 && !changes, "30 fps, and the full picture");
    work_ = 55; play(60); play(180); SAY("too slow for 30 as well"); CHECK(nr_res_scale() < 0.75f && late < 6 && changes <= 12, "smaller then: few late frames, few changes");
    work_ = 3; play(90); SAY("a light scene"); CHECK(hold.k == 1 && nr_res_scale() > 0.99f, "60 again, and the full picture");
    cpu_ms = 22; work_ = 12; play(180); SAY("the game itself needs 22 ms"); CHECK(hold.k == 2 && nr_res_scale() > 0.99f, "no picture would bring 60: it stays full"); cpu_ms = 5;
    pinned = 1; work_ = 19; play(60); play(120); SAY("clocks that do not go down"); CHECK(hold.k == 1 && nr_res_scale() > 0.59f && late < 5, "a smaller picture brings 60 back");
    printf("SUMMARY: %s\n", fails ? "FAILED" : "all right"); fflush(stdout); _exit(fails != 0);
}
