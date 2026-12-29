// The app's own wraps.c / dt.c / za_res.c put into Legends: Z-A's prepared code, and the game's resolution function called through it (t_za_res_hook.sh, qemu-aarch64)
#include "dt.h"
#include "za_res.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
static int bad; static void ck(int ok, const char *w) { printf("%s: %s\n", ok ? "ok" : "WRONG", w); bad += !ok; }
static double gpu = 20; static int told_n, told_low, load; static float told_share = -1;
static int *lv; static double now_(void) { static const double AR[7] = { 1, .8, .64, .52, .4225, .4225, .3025 }; return gpu * (0.3 + 0.7 * AR[lv ? *lv : 0]); }
double nr_gpu_last_ms(void) { return now_(); } int rsel_native(void) { return 1; } int dm_loading(void) { return load; } float nr_res_heat_left(void) { return 1; } double dm_clock_target_ms(void) { return 25; }
int nr_res_limits(double *b, float *lo, float *hi) { *b = 33.333; *lo = 0.55f; *hi = 1; return 1; } void nr_res_game(float s, int low) { told_n++; told_share = s; told_low = low; }
static int yes(uint64_t o, uint32_t n) { (void)o; (void)n; return 1; } static int no(uint64_t o, uint32_t n) { (void)o; (void)n; return 0; }
static uint8_t *B; static int sent; static void f_set(void) { sent++; } static uint8_t set_[64]; static void *f_get(void) { return set_; }
static void at(uint64_t o, void *v) { memcpy(B + o, &v, 8); }
int main(int argc, char **argv) {
    enum { LEN = 0x6200000, TEXT = 0x3160000 }; (void)argc; dt_area a = { 0 }; FILE *f = fopen(argv[1], "rb"); B = dt_map(&a, LEN); if (!B || !f) return 2;
    if (fread(B, 1, LEN, f) < TEXT) return 2;
    static uint8_t was[TEXT]; memcpy(was, B, TEXT); ck(!dm_wraps(B, TEXT, &a, 4, no) && !memcmp(was, B, TEXT), "a place another patch holds: refused, nothing changed");
    ck(dm_wraps(B, TEXT, &a, 4, yes) == 4, "in: the resolution and three of the cameras'"); int diff = 0, first = 0; for (int i = 0; i < TEXT; i += 4) diff += memcmp(was + i, B + i, 4) != 0;
    static const unsigned W[4] = { 0x112e74, 0xd36c74, 0x370e20, 0xdf69c0 }; for (int i = 0; i < 4; i++) first += memcmp(was + W[i], B + W[i], 4) != 0; ck(diff == 4 && first == 4, "four words of the game changed, the first of each function"); ck(dt_seal(&a), "sealed");
    static uint8_t tm[0x200], vs[0x200], rn[0x100], ring[0x1000], c[0x100], dt[64]; static void *vt[16], *vt2[8]; uint64_t v = 16666667;
    at(0x3f7fa18, tm); *(void **)(tm + 0x70) = vs; at(0x3f7fa10, rn); *(void **)(rn + 0x30) = vt; vt[8] = (void *)f_get; *(void **)set_ = vt2; vt2[2] = (void *)f_set; memcpy(vs + 0x118, &v, 8); v = 33333; memcpy(dt + 8, &v, 8);
    uint32_t j[2] = { 0x58000050u, 0xd61f0200u }; void *fn = (void *)f_set; memcpy(B + 0x141c48, j, 8); memcpy(B + 0x141c50, &fn, 8);
    mprotect(B, 0x3bc2000 & ~0xffff, PROT_READ | PROT_EXEC); __builtin___clear_cache((char *)B, (char *)B + TEXT);
    *(int *)(c + 0x10) = 1; *(int *)(c + 0x30) = 10; *(void **)(c + 0x60) = ring; *(void **)(c + 0x68) = ring + 0x1e0; *(void **)(c + 0x70) = ring; *(void **)(c + 0x78) = ring; *(uint64_t *)(c + 0x80) = 60;
    void (*step)(void *, void *) = (void *)(B + 0x112e74); lv = (int *)(c + ZR_LEVEL);
#define PLAY(n) for (int i = 0; i < (n); i++) { uint64_t t = (uint64_t)(now_() * 1e6); memcpy(tm + 0x138, &t, 8); step(c, dt); }
    PLAY(300); ck(*lv == 0 && told_n == 300 && told_share == 1, "a light scene: full size, the renderer told every frame");
    gpu = 50; load = 1; PLAY(100); ck(*lv == 0, "a loading screen: nothing moves"); load = 0; PLAY(30); int l = *lv; ck(l == 4 && told_share < 0.7f && sent >= 2, "50 ms: straight to the level that fits, and the game tells its renderer");
    int moves = 0; for (int k = 0; k < 600; k++) { int o = *lv; PLAY(1); moves += o != *lv; } ck(!moves, "and it stays there"); gpu = 15; PLAY(900); ck(*lv == 0, "light again: back to full size");
    *(int *)(c + 0x30) = 5; int n = told_n; PLAY(50); ck(told_n == n && *lv == 0, "a level the scene has fixed: the game's own");
    printf(bad ? "%d WRONG\n" : "t_za_res_hook: all right\n", bad); return bad != 0;
}
