// za_tap.c on the PC: planted lists, panes and layouts; a tap may press A only on the item under the finger, once, and only when the list's cursor is there
#include <stdatomic.h>
#include "../../host/za_tap.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int bad, pressed, events, lazy; static uint64_t now = 1000000000ull; static uint64_t SCI = 111, BND = 222;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); bad++; } } while (0)
static void P(uint8_t *p, int o, const void *v) { memcpy(p + o, &v, 8); } static void I(uint8_t *p, int o, int32_t v) { memcpy(p + o, &v, 4); } static void F(uint8_t *p, int o, float v) { memcpy(p + o, &v, 4); }
static int32_t gi(uint8_t *p, int o) { int32_t v; memcpy(&v, p + o, 4); return v; } static uint8_t *gp(uint8_t *p, int o) { uint8_t *v; memcpy(&v, p + o, 8); return v; }
static uint8_t *pane(uint8_t *up, const char *name, float x, float y, float w, float h) {
    uint8_t *p = calloc(1, 0x100); F(p, 0x30, x); F(p, 0x34, y); F(p, 0x48, 1); F(p, 0x4c, 1); F(p, 0x50, w); F(p, 0x54, h); p[0x58] = 1; p[0x59] = 255; strncpy((char *)p + 0xb0, name, 24);
    P(p, 0x20, p + 0x20); P(p, 0x28, p + 0x20);
    if (up) { P(p, 0x18, up); uint8_t *last = gp(up, 0x20); P(p, 8, last); P(p, 0x10, up + 0x20); if (last == up + 0x20) P(up, 0x28, p + 8); else P(last, 8, p + 8); P(up, 0x20, p + 8); } return p; }   // (node: previous at +0, next at +8)
enum { N = 6 }; typedef struct { uint8_t self[0x940], model[0x60], vec[0x30], items[N * 0x30], view[N][0x100], wrap[0x40], scr[8]; uint8_t *pane[N]; void *vt[40]; char name[N][16]; int kind; } L;
static L *all[8]; static int nall;
static L *of(uint8_t *self) { for (int i = 0; i < nall; i++) if (all[i]->self == self) return all[i]; return NULL; }
static uint8_t *view(uint8_t *self, const zt_key *k) { L *l = of(self); CHECK(!k->ref); for (int i = 0; l && i < N; i++) if (k->hash == 100u + i) return l->view[i]; return NULL; }
static uint8_t *pn(uint8_t *s, const zt_key *k) { CHECK(!k->ref); for (int j = 0; j < nall; j++) if (all[j]->scr == s && k->hash >= 500 && k->hash < 500 + N) return all[j]->pane[k->hash - 500]; return NULL; }
static void cur(L *l, int i) { if (!l->kind) I(l->model, 8, i); else { I(l->model, 0x10, i % 2); I(l->model, 0x14, i - i % 2 * 3); } }   // (scroll: index = +0x14 + 3 * +0x10)
static void ev(uint8_t *self, uint8_t *v, int what) { L *l = of(self); CHECK(what == 1); events++; for (int i = 0; i < N; i++) if (l->view[i] == v && !lazy) cur(l, i); }
static uint8_t *ROOT;
static L *mk(int kind, float x0, float y0, float w, float h, float dy) {
    L *l = calloc(1, sizeof *l); l->kind = kind; all[nall++] = l; l->vt[18] = (void *)ev; P(l->self, 0, l->vt); l->self[0xa2] = 1; I(l->self, 0xf0, 15); l->self[0x102] = 0x5f; l->self[0x698] = 1;
    for (int i = 0; i < N; i++) { sprintf(l->name[i], "Button_%02d", i); uint8_t *e = l->items + (kind ? 0x30 : 0x28) * i; uint64_t h_ = 100 + i; memcpy(e, &h_, 8); P(e, 8, l->name[i]); I(e, 0x10, 9); P(e, 0x18, (void *)77); if (kind) I(e, 0x24, i); else e[0x20] = 2;
        h_ = 500 + i; memcpy(l->view[i] + 0xa8, &h_, 8); P(l->view[i], 0xb0, "L_x"); P(l->view[i], 0xc0, (void *)77); P(l->view[i], 0xd0, ""); P(l->view[i], 0xe8, l->wrap); l->pane[i] = pane(ROOT, "L_x", x0, y0 - dy * i, w, h); }
    P(l->wrap, 0x30, l->scr); P(l->self, 0x368, l->model); P(l->self, 0x5c0, l->vec); P(l->self, 0x630, l->model);
    if (kind) { P(l->vec, 0, l->items); P(l->vec, 8, l->items + N * 0x30); I(l->model, 0x20, 3); } else { P(l->model, 0x40, l->vec); P(l->vec, 0x18, l->items); I(l->model, 0xc, 2); I(l->model, 0x10, 3); }
    return l; }
static int steps; static void orig(uint8_t *s, void *t) { (void)s; (void)t; steps++; } static int drawn; static const uint8_t *vis_of; static int vis_ = 1; static void odraw(uint8_t *l, void *a, void *b) { (void)l; (void)a; (void)b; drawn++; vis_ = vis_of ? vis_of[0x58] & 1 : 1; }   // (vis_: was that pane drawn)
static void press(void) { pressed++; } static uint64_t clk(void) { return now; } static int rd(const void *f, void *t, int n) { if ((uintptr_t)f < 4096) return 0; strncpy(t, f, n); return 1; }
static void frames(int n) { while (n--) { now += 33000000; for (int i = 0; i < nall; i++) (all[i]->kind ? zt_list : zt_grid)(all[i]->self, NULL); } }
static int at(L *l) { return l->kind ? gi(l->model, 0x14) + 3 * gi(l->model, 0x10) : gi(l->model, 8); }
static void focus(L *l) { for (int i = 0; i < nall; i++) I(all[i]->self, 0xf0, all[i] == l ? 15 : 7); }
int main(void) {
    CHECK(!zt_ready() && !zt_menu()); zt_tap(0, 0);
    zt_init(&(zt_game){ orig, orig, odraw, view, pn, SCI, BND, press, clk, rd }); ROOT = pane(NULL, "RootPane", 0, 0, 1920, 1080);
    L *g = mk(0, -400, 300, 500, 90, 100), *s = mk(1, 400, 300, 500, 90, 100), *under = mk(0, -400, 300, 500, 90, 100); focus(g);
    CHECK(!zt_menu()); frames(1); CHECK(zt_menu() && steps == 3);
    for (int k = 0; k < 2; k++) { L *l = k ? s : g; float x = k ? 400 : -400; focus(l);
        for (int i = N - 1; i >= 0; i--) { pressed = events = 0; zt_tap(x + 200, 300 - 100 * i + 30); frames(1); CHECK(at(l) == i && events == 1 && !pressed); frames(3); CHECK(pressed == 1 && events == 1 && at(under) == 0); }
        pressed = events = 0; zt_tap(x, 300); frames(4); CHECK(pressed == 1 && events == 0);                      // on it already: A alone
        pressed = 0; zt_tap(x, 251.f); frames(20); CHECK(!pressed && at(l) == 0);                                // between two
        zt_tap(-x, 100); frames(20); CHECK(!pressed && at(l) == 0 && at(under) == 0);                             // another list's place
        lazy = 1; zt_tap(x, 100); frames(40); CHECK(!pressed); lazy = 0; frames(5); CHECK(!pressed);              // the cursor does not follow: never A
        zt_tap(x, 100); frames(1); focus(NULL); frames(40); CHECK(!pressed); focus(l); frames(3); CHECK(!pressed); cur(l, 0);   // the list loses the choice meanwhile
        if (k) I(l->self, 0x750, 2); else l->self[0x102] = 3; zt_tap(x, 100); frames(5); CHECK(at(l) == 0 && !pressed); if (k) I(l->self, 0x750, 0); else l->self[0x102] = 0x5f; frames(3); CHECK(at(l) == 2 && pressed == 1);   // busy: waits
        pressed = 0; l->pane[1][0x58] = 0; zt_tap(x, 200); frames(20); CHECK(!pressed); l->pane[1][0x58] = 1; ROOT[0x59] = 0; zt_tap(x, 200); frames(20); CHECK(!pressed); ROOT[0x59] = 255; cur(l, 0); }   // hidden, itself or above
    // a button pressed while a tap is on its way (waiting for the list, or the cursor just sent there): no A after it; the next tap works
    focus(g); pressed = 0; cur(g, 0); zt_tap(-400, 100); zt_cancel(); frames(20); CHECK(!pressed && at(g) == 0); zt_tap(-400, 100); frames(1); CHECK(at(g) == 2 && !pressed); zt_cancel(); frames(20); CHECK(!pressed); zt_cancel(); zt_tap(-400, 0); frames(4); CHECK(pressed == 1 && at(g) == 3); cur(g, 0);
    focus(g); pressed = 0;
    uint8_t *f = pane(ROOT, "frame", 0, 100, 1900, 300); zt_tap(-400, -100); frames(20); CHECK(pressed == 1); pressed = 0; cur(g, 0); P(f, 0, (void *)(uintptr_t)BND);   // a scroll list's window cuts the rows outside it
    zt_tap(-400, -100); frames(20); CHECK(!pressed); zt_tap(-400, 100); frames(4); CHECK(pressed == 1 && at(g) == 2); P(f, 0, NULL); pressed = 0; cur(g, 0);
    P(ROOT, 0, (void *)(uintptr_t)SCI); F(ROOT, 0x54, 300); zt_tap(-400, -200); frames(20); CHECK(!pressed); P(ROOT, 0, NULL); F(ROOT, 0x54, 1080);              // ... and one that cuts
    F(g->pane[3], 0x34, 300 - 260); zt_tap(-400, 60); frames(4); CHECK(at(g) == 3 && pressed == 1); pressed = 0; F(g->pane[3], 0x34, 0); cur(g, 0);          // over each other: the nearer middle
    g->pane[4][0x5b] = 1 | 1 << 2; zt_tap(-400 + 490, -100 - 80); frames(4); CHECK(at(g) == 4 && pressed == 1); pressed = 0; cur(g, 0);                        // placed by its left upper corner
    F(g->pane[5], 0x30, NAN); zt_tap(-400, -200); frames(20); CHECK(!pressed); P(g->view[0], 0xe8, NULL); zt_tap(-400, 300); frames(20); CHECK(!pressed);
    // on a move's name: an item under it wins; none: told once, and soon
    pressed = 0; cur(g, 1); P(g->view[0], 0xe8, g->wrap); CHECK(!zt_missed()); zt_tap_or(-400, 300); frames(6); CHECK(pressed == 1 && at(g) == 0 && !zt_missed());
    pressed = 0; zt_tap_or(400, 100); frames(1); CHECK(!zt_missed()); frames(4); CHECK(zt_missed() && !zt_missed() && !pressed);
    zt_tap(400, 100); frames(20); CHECK(!zt_missed()); zt_tap_or(400, 100); now += 150000000; CHECK(!zt_missed()); now += 100000000; CHECK(zt_missed() && !zt_missed()); frames(20); CHECK(!pressed);
    zt_tap(400, 100); now += 900000000; CHECK(!zt_missed()); frames(1);
    now += 1000000000ull; CHECK(!zt_menu());
    // what is drawn
    uint8_t lay[0x100] = { 0 }, l2[0x100] = { 0 }; uint8_t *r = pane(NULL, "RootPane", 0, 0, 1920, 1080), *a = pane(r, "all", 0, 0, 0, 0), *k0 = pane(a, "N_keep_00", 0, 0, 0, 0), *pos = pane(a, "N_pos_00", 559, -338, 30, 40), *io = pane(pos, "N_inout", 0, 0, 0, 0); (void)k0;
    CHECK(zt_move_at(559, -290) == -1); P(lay, 0x18, r); P(lay, 0x30, "btl_app_waza_00"); zt_draw(lay, 0, 0); CHECK(drawn == 1 && zt_moves());
    static const struct { float x, y; int k; } M[] = { { 0, 46, 0 }, { 0, 119, 0 }, { 150, 119, 0 }, { -150, 119, 0 }, { 54, -9, 1 }, { 237, -9, 1 }, { 400, 5, 1 }, { -54, -9, 2 }, { -283, -9, 2 }, { 0, -62, 3 }, { 140, -135, 3 }, { 0, -200, -1 }, { 300, 100, -1 }, { 500, 0, -1 }, { 0, 200, -1 } };
    for (unsigned i = 0; i < sizeof M / sizeof *M; i++) CHECK(zt_move_at(559 + M[i].x, -338 + M[i].y) == M[i].k);
    F(a, 0x30, -100); zt_draw(lay, 0, 0); CHECK(zt_move_at(459, -292) == 0); F(a, 0x30, 0); now += 1000000000ull; CHECK(!zt_moves() && zt_move_at(459, -292) == -1); a[0x59] = 0; zt_draw(lay, 0, 0); CHECK(!zt_moves()); a[0x59] = 255; io[0x58] = 0; zt_draw(lay, 0, 0); CHECK(!zt_moves());
    P(l2, 0x18, r); P(l2, 0x30, "msg_btl_00"); zt_draw(l2, 0, 0); CHECK(!zt_message()); P(l2, 0x30, "msg_00"); zt_draw(l2, 0, 0); CHECK(zt_message()); now += 1000000000ull; a[0x58] = 0; zt_draw(l2, 0, 0); CHECK(!zt_message()); a[0x58] = 1; P(l2, 0x30, NULL); zt_draw(l2, 0, 0); CHECK(!zt_message()); P(l2, 0x18, NULL); P(l2, 0x30, "msg_00"); zt_draw(l2, 0, 0); CHECK(!zt_message() && drawn == 9);
    // the HUD (hud_pokelist_00, btl_app_gauge_00, hud_minimap_top_00, field_action_help_00 as the game's files lay them out)
    now += 1000000000ull; int out = 5; CHECK(zt_hud_at(-780, 360) == ZT_NONE && zt_party_sel(&out) == -1 && !zt_help() && !zt_minimap() && !zt_map());
    uint8_t *up[6], *dn[6], *io3, *h = pane(NULL, "RootPane", 0, 0, 1920, 1080), *q = pane(h, "all", 0, 0, 0, 0); q = pane(q, "N_inout_00", 0, 0, 0, 0); io3 = q; q = pane(q, "N_scale_00", -960, -540, 106, 74); q = pane(q, "N_switch_00", 960, 530, 0, 0); q = pane(q, "N_change_pos_00", 0, 10, 0, 0); q = pane(q, "N_poke_list_00", -659, -447, 0, 0);
    static const char *const B[6] = { "L_btn_00", "L_btn_01", "L_btn_02", "L_btn_03", "L_btn_04", "L_btn_05" }; uint8_t *kl = pane(q, "L_key_l_00", -239, 0, 128, 144), *kr = pane(q, "L_key_r_00", 242, -1, 128, 144), *b3 = NULL; F(kr, 0x48, -.85f); F(kr, 0x4c, .85f); F(kl, 0x48, .85f); F(kl, 0x4c, .85f);
    for (int i = 0; i < 6; i++) { uint8_t *b = pane(q, B[i], -190 + 76 * i, -6, 187, 258), *c = pane(b, "RootPane", 0, 0, 1920, 1080), *u, *d; c = pane(c, "all", 0, 0, 0, 0); c = pane(c, "N_key_chan_00", 0, 0, 30, 40); c = pane(c, "N_key_sel_00", 0, 0, 30, 40); c = pane(c, "N_psv_01", 0, 0, 0, 0); c = pane(c, "N_psv_btn_00", 0, 0, 0, 0);
        u = pane(c, "N_sel_00", 0, -53, 0, 0); d = pane(c, "N_btn_key_pos_00", 0, -38, 0, 0); up[i] = pane(u, "P_icon_up_00", 0, 8, 28, 28); dn[i] = pane(d, "P_icon_down_00", 0, -8, 28, 28); up[i][0x58] = dn[i][0x58] = 0; if (i == 3) b3 = b; }
#define DRAW(r, n) do { now += 41000000; P(l2, 0x18, r); P(l2, 0x30, n); zt_draw(l2, 0, 0); } while (0)
    DRAW(h, "hud_pokelist_00"); CHECK(zt_party_sel(&out) == -1 && zt_hud_at(-849, -447) == ZT_PARTY && zt_hud_at(-849 + 76 * 5, -440) == ZT_PARTY + 5 && zt_hud_at(-898, -447) == ZT_PARTY_L && zt_hud_at(-412, -447) == ZT_PARTY_R && zt_hud_at(-600, -350) == ZT_NONE && zt_hud_at(0, 0) == ZT_NONE);
    dn[3][0x58] = 1; DRAW(h, "hud_pokelist_00"); CHECK(zt_party_sel(&out) == 3 && out == 1); dn[3][0x58] = 0; up[4][0x58] = 1; DRAW(h, "hud_pokelist_00"); CHECK(zt_party_sel(&out) == 4 && out == 0); up[1][0x58] = 1; DRAW(h, "hud_pokelist_00"); CHECK(zt_party_sel(&out) == -1); up[1][0x58] = 0; up[4][0x59] = 0; DRAW(h, "hud_pokelist_00"); CHECK(zt_party_sel(&out) == -1); up[4][0x59] = 255;
    b3[0x58] = 0; DRAW(h, "hud_pokelist_00"); CHECK(zt_hud_at(-849 + 76 * 3, -447) == ZT_NONE && zt_party_sel(&out) == 4); io3[0x59] = 0; DRAW(h, "hud_pokelist_00"); now += 250000000; CHECK(zt_hud_at(-849, -447) == ZT_NONE && zt_party_sel(&out) == -1);
    uint8_t *m = pane(NULL, "RootPane", 0, 0, 1920, 1080), *ma = pane(m, "all", 0, 0, 0, 0), *mi = pane(ma, "N_inout_00", -780, 360, 0, 0); pane(mi, "N_map_00", 0, 0, 0, 0); DRAW(m, "hud_minimap_top_00"); CHECK(zt_minimap() && zt_hud_at(-700, 400) == ZT_MINIMAP && zt_hud_at(-600, 360) == ZT_NONE); mi[0x59] = 0; now += 250000000; DRAW(m, "hud_minimap_top_00"); CHECK(!zt_minimap() && zt_hud_at(-780, 360) == ZT_NONE);
    uint8_t *e = pane(NULL, "RootPane", 0, 0, 1920, 1080), *ea = pane(e, "all", 0, 0, 0, 0), *en = pane(ea, "N_pos_00", 826, -448, 0, 0); ea = pane(en, "N_select_00", 0, 0, 0, 0); ea = pane(ea, "N_inout", 0, 0, 0, 0); pane(ea, "N_main_00", 0, 0, 0, 0); F(en, 0x48, .95f); F(en, 0x4c, .95f); DRAW(e, "btl_app_gauge_00"); CHECK(zt_hud_at(826, -448) == ZT_MEGA && zt_hud_at(760, -420) == ZT_MEGA && zt_hud_at(740, -448) == ZT_NONE);
    uint8_t *y = pane(NULL, "RootPane", 0, 0, 1920, 1080), *ya = pane(y, "all", 0, 0, 0, 0), *yi = pane(ya, "L_interact_00", 39, -68, 492, 228), *yr = pane(yi, "RootPane", 0, 0, 1920, 1080), *yn; ya = pane(yr, "all", 0, 0, 0, 0); yn = pane(ya, "N_interact_00", 0, 0, 0, 0); pane(yn, "W_bg_00", -90, 0, 312, 140); yn[0x59] = 0; DRAW(y, "field_action_help_00"); CHECK(!zt_help()); yn[0x59] = 255; DRAW(y, "field_action_help_00"); CHECK(zt_help()); now += 250000000; CHECK(!zt_help());
    uint8_t *g1 = pane(NULL, "RootPane", 0, 0, 1920, 1080), *g2 = pane(g1, "all", 0, 0, 0, 0); g2 = pane(g2, "N_pos_00", 0, -510, 0, 0); g2 = pane(g2, "N_inout_00", 0, 0, 0, 0); CHECK(!zt_asks()); DRAW(g1, "hud_tips_00"); CHECK(zt_asks() == 1); DRAW(g1, "btl_app_run_00"); CHECK(zt_asks() == 3); g2[0x59] = 0; now += 250000000; DRAW(g1, "hud_guide_00"); DRAW(g1, "btl_app_run_00"); CHECK(!zt_asks());
    uint8_t *w1 = pane(NULL, "RootPane", 0, 0, 1920, 1080), *w2 = pane(pane(pane(w1, "all", 0, 0, 0, 0), "N_pos_00", 0, -400, 30, 40), "L_msg_00", 0, 30, 1650, 366), *w3 = pane(pane(w2, "RootPane", 0, 0, 1920, 1080), "all", 0, 0, 0, 0), *wb = pane(pane(pane(w3, "N_window_00", 0, 0, 0, 0), "N_nomal_00", 0, 0, 0, 0), "W_base_00", 0, 0, 1060, 248),
        *wc = pane(pane(pane(w3, "N_msg_00", 0, 0, 1056, 246), "L_cursor_00", -44, -88, 108, 116), "RootPane", 0, 0, 108, 116), *wk = pane(pane(pane(wc, "all", 0, 0, 0, 0), "N_inout_00", 0, 0, 0, 0), "P_cursor_00", 0, 0, 36, 30);
    wk[0x58] = 0; DRAW(w1, "msg_body_01"); CHECK(zt_message() && !zt_talk()); wk[0x58] = 1; DRAW(w1, "msg_body_01"); CHECK(zt_talk()); wk[0x58] = 0; for (int i = 0; i < 60; i++) DRAW(w1, "msg_body_01"); CHECK(zt_talk());   // (the next line is written)
    wb[0x58] = 0; for (int i = 0; i < 12; i++) DRAW(w1, "msg_body_01"); CHECK(!zt_talk()); wb[0x58] = 1; DRAW(w1, "msg_body_01"); CHECK(!zt_talk()); wk[0x58] = 1; w2[0x59] = 0; DRAW(w1, "msg_body_01"); CHECK(!zt_talk());
    uint8_t *k1 = pane(NULL, "RootPane", 0, 0, 1920, 1080), *k2 = pane(pane(k1, "all", 0, 0, 0, 0), "N_ptn_tips_00", 0, 0, 30, 40); pane(pane(k2, "N_bg_00", 0, 0, 0, 0), "P_bg_02", 0, 0, 960, 270); k2[0x58] = 0; DRAW(k1, "loading_timer_00"); CHECK(!zt_load()); k2[0x58] = 1; DRAW(k1, "loading_timer_00"); CHECK(zt_load()); k2[0x59] = 0; for (int i = 0; i < 12; i++) DRAW(k1, "loading_timer_00"); CHECK(!zt_load());
    uint8_t *q1 = pane(NULL, "RootPane", 0, 0, 1920, 1080), *q2 = pane(g1 = q1, "all", 0, 0, 0, 0), *q3 = pane(pane(q2, "N_inout_00", 0, 0, 0, 0), "N_text_00", 0, -342, 0, 0); pane(q3, "P_key_00", 0, 0, 640, 64);
    CHECK(!zt_title()); DRAW(q1, "title_menu_00"); CHECK(zt_title() && (q3[0x58] & 1) && vis_ == 1); atomic_store(&zt_title_own, 1); vis_of = q3; DRAW(q1, "title_menu_00"); CHECK(vis_ == 0 && (q3[0x58] & 1)); atomic_store(&zt_title_own, 0); DRAW(q1, "title_menu_00"); CHECK(vis_ == 1); vis_of = NULL; q3[0x59] = 0; now += 1600000000; DRAW(q1, "title_menu_00"); CHECK(!zt_title());
    uint8_t *z = pane(NULL, "RootPane", 0, 0, 1920, 1080), *za = pane(z, "all", 0, 0, 0, 0); pane(za, "N_inout_00", 0, 0, 0, 0); DRAW(z, "map_top_00"); CHECK(zt_map()); now += 250000000; CHECK(!zt_map());
    printf(bad ? "%d wrong\n" : "t_za_tap: all right\n", bad); return bad != 0;
}
