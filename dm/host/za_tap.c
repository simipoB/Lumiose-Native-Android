// Direct taps for Legends: Z-A 2.0.2: a menu's item under the finger is chosen, and a battle move's name is its button
// Menus. Every menu, list and pop-up of the game is one of two kinds of list: a grid (tables main+0x3bd07e8 and +0x3bd0e60) or a scroll list (+0x3bd1e00). Both have a step a frame (slot 24) and a
//   slot 18 (list, item, what) that the game's own buttons call when the pointer comes over one (what = 1): the list then puts its cursor there, with its own sound, scrolling and limits. So:
//   - a tap waits until the list that has the player's choice (+0xf0's low four bits and +0xa2) makes its step. The list's items are gone through: each knows the path of its pane, and the list's own
//     layout gives that pane; the one under the finger is meant. Nothing is searched for in memory and nothing is guessed from another menu that lies under this one
//   - slot 18 is called for it, and A is pressed only once the list says that its cursor is on that very item. If that does not come, nothing is pressed
// Moves. Layout::Draw passes here, so the move plates' layouts (btl_app_waza_00, the last battle's btl_app_waza_last_00 / _01) and message windows are known the moment they are drawn. The plates lie around
//   one pane as A B X Y do; which one a finger is on follows from that pane's place
// tests: t_za_tap.c (this file on the PC), and with the game's own lists in an emulator (GalarArceus-Kit/engine-tools/za-tap)
#include "za_tap.h"
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
static zt_game G; static _Atomic int g_ready;
static _Atomic uint64_t t_list, t_msg, t_moves;                  // when a list with the choice stepped, a message window and the moves were drawn
static _Atomic uint32_t g_mx, g_my, g_ms;                        // the moves' middle and scale (floats)
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int g_phase;                                      // 0 nothing, 1 a tap waits for its list, 2 its item was chosen: A when the cursor is there
static float g_x, g_y; static uint64_t g_t; static uint8_t *g_self; static uint64_t g_item; static int g_steps;
#define MS 1000000ull
static int g_or; static _Atomic int g_miss;                      // the tap is on a move's name too; it found no item
enum { FRESH = 200, WAIT = 350, WAIT_OR = 100, HOLD = 900 };     // ms
static uint8_t *ptr(const uint8_t *p, int o) { uint8_t *v; memcpy(&v, p + o, 8); return v; }
static int32_t i32(const uint8_t *p, int o) { int32_t v; memcpy(&v, p + o, 4); return v; }
static float f32(const uint8_t *p, int o) { float v; memcpy(&v, p + o, 4); return v; }
static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; } static float unbits(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
void zt_init(const zt_game *g) { G = *g; atomic_store(&t_list, 0); atomic_store(&t_msg, 0); atomic_store(&t_moves, 0); atomic_store(&g_phase, 0); atomic_store(&g_ready, 1); }
int zt_ready(void) { return atomic_load(&g_ready); }
static int fresh(_Atomic uint64_t *t) { uint64_t v = atomic_load(t); return v && zt_ready() && G.now() - v < FRESH * MS; }
int zt_menu(void) { return fresh(&t_list); } int zt_message(void) { return fresh(&t_msg); } int zt_moves(void) { return fresh(&t_moves); }
static void tap_at(float x, float y, int or_) {
    if (!zt_ready()) return;
    pthread_mutex_lock(&mu); if (g_phase == 1 && G.now() - g_t > WAIT * MS) { static int n; if (n++ < 20) fprintf(stderr, "[tap] nothing to choose there\n"); }
    g_x = x; g_y = y; g_t = G.now(); g_self = NULL; g_steps = 0; g_or = or_; atomic_store(&g_miss, 0); atomic_store(&g_phase, 1); pthread_mutex_unlock(&mu);
}
void zt_tap(float x, float y) { tap_at(x, y, 0); } void zt_tap_or(float x, float y) { tap_at(x, y, 1); }
int zt_missed(void) {
    if (atomic_exchange(&g_miss, 0)) return 1;
    if (atomic_load(&g_phase) != 1 || !zt_ready()) return 0;
    pthread_mutex_lock(&mu); int r = atomic_load(&g_phase) == 1 && g_or && G.now() - g_t > 2 * WAIT_OR * MS; if (r) atomic_store(&g_phase, 0); pthread_mutex_unlock(&mu); return r;   // (its list went away meanwhile)
}
// where a pane is: x0 y0 x1 y1 from the picture's middle, y up; cut by the panes over it that cut and by a scroll list's window (a pane "frame" beside its rows). 0: hidden
static void edges(const uint8_t *q, float x, float y, float sx, float sy, float a[4]) {   // (x y: its own place, sx sy with its own scale)
    float w = fabsf(f32(q, 0x50) * sx), h = fabsf(f32(q, 0x54) * sy); int b = q[0x5b], u = b >> 2 & 3; b &= 3;
    a[0] = b == 1 ? x : b == 2 ? x - w : x - w / 2; a[2] = a[0] + w; a[3] = u == 1 ? y : u == 2 ? y + h : y + h / 2; a[1] = a[3] - h;
}
static void cut_by(float r[4], const float a[4]) { for (int k = 0; k < 2; k++) { if (!(a[k] <= r[k])) r[k] = a[k]; if (!(a[k + 2] >= r[k + 2])) r[k + 2] = a[k + 2]; } }
static int is(const uint8_t *q, uint64_t vt) { return vt && (uint64_t)(uintptr_t)ptr(q, 0) == vt; }
static int place(const uint8_t *p, float r[4], float *scale, float *cx, float *cy) {
    const uint8_t *c[64]; int n = 0; for (; p && n < 64; p = ptr(p, 0x18)) c[n++] = p;
    if (!n || p) return 0;
    float x = 0, y = 0, sx = 1, sy = 1, a[4], cut[4] = { -960, -540, 960, 540 };
    for (int i = n - 1; i >= 0; i--) { const uint8_t *q = c[i]; if (!(q[0x58] & 1) || !q[0x59]) return 0;
        x += sx * f32(q, 0x30); y += sy * f32(q, 0x34); sx *= f32(q, 0x48); sy *= f32(q, 0x4c);
        if (!i || is(q, G.scissor)) { edges(q, x, y, sx, sy, a); cut_by(cut, a); }
        if (i) { const uint8_t *k = ptr(q, 0x28); for (int j = 0; k && k != q + 0x20 && j < 64; j++, k = ptr(k, 8)) { const uint8_t *f = k - 8; if (!is(f, G.bounding) || memcmp(f + 0xb0, "frame", 5)) continue;
            edges(f, x + sx * f32(f, 0x30), y + sy * f32(f, 0x34), sx * f32(f, 0x48), sy * f32(f, 0x4c), a); cut_by(cut, a); } } }
    memcpy(r, cut, 16); if (scale) *scale = sx; if (cx) *cx = x; if (cy) *cy = y;
    return cut[0] < cut[2] && cut[1] < cut[3];                    // (false for what is not a number too)
}
enum { GRID, LIST };
typedef struct { zt_key name; } item;                             // (a grid marks some as not to be had, +0x20: the game sees to that itself once the cursor is there)
static int item_at(int kind, const uint8_t *self, int i, item *o) {   // 1 an item, 0 an empty place, -1 past the last
    const uint8_t *e;
    if (kind == GRID) { const uint8_t *m = ptr(self, 0x368), *v; if (!m || !(v = ptr(m, 0x40)) || !(e = ptr(v, 0x18))) return -1;
        int64_t n = (int64_t)i32(m, 0xc) * i32(m, 0x10); if (i >= n || n > 4096) return -1; e += 0x28 * i; }
    else { const uint8_t *v = ptr(self, 0x5c0), *b, *end; if (!v || !(b = ptr(v, 0))) return -1;
        end = ptr(v, 8); if (i >= 4096 || end < b || i >= (end - b) / 0x30) return -1; e = b + 0x30 * i; }
    memcpy(&o->name, e, sizeof o->name); o->name.ref = NULL; return o->name.name && o->name.name[0];
}
static uint64_t cursor(int kind, const uint8_t *self) {           // the name (hash) the list's cursor is on; 0: none
    int at; item it;
    if (kind == GRID) { const uint8_t *m = ptr(self, 0x368); if (!m || (at = i32(m, 8)) < 0) return 0; return item_at(kind, self, at, &it) > 0 ? it.name.hash : 0; }
    const uint8_t *m = ptr(self, 0x630), *v = ptr(self, 0x5c0); if (!m || !v) return 0;
    at = i32(m, 0x14) + i32(m, i32(m, 0x28) ? 0x24 : 0x20) * i32(m, 0x10);
    for (int i = 0, k; (k = item_at(kind, self, i, &it)) >= 0; i++) if (k && i32(ptr(v, 0) + 0x30 * i, 0x24) == at) return it.name.hash;
    return 0;
}
static int busy(int kind, const uint8_t *self) { return kind == GRID ? self[0x102] != 0x5f : !self[0x698] || i32(self, 0x750) != 0; }   // (its lock is held; the list is not set up, or still moves)
static uint8_t *item_under(int kind, uint8_t *self, item *o) {
    uint8_t *best = NULL; float area = 1e30f; item it;
    for (int i = 0, k; (k = item_at(kind, self, i, &it)) >= 0; i++) { if (!k) continue;
        uint8_t *v = G.view(self, &it.name), *s, *p; float r[4]; int got = 0; if (!v || !(s = ptr(v, 0xe8)) || !(s = ptr(s, 0x30))) continue;
        for (int o2 = 0xc8; !got && o2 >= 0xa8; o2 -= 0x20) { zt_key path; memcpy(&path, v + o2, sizeof path); path.ref = NULL;   // its outline ("bounding") where it has one, else the whole part
            got = path.name && path.name[0] && (p = G.pane(s, &path)) && place(p, r, NULL, NULL, NULL); }
        if (!got) continue;
        float w = r[2] - r[0], h = r[3] - r[1], u = (g_x - r[0]) / w * 2 - 1, d = (g_y - r[1]) / h * 2 - 1, a = w * h;
        if (fabsf(u) > 1 || fabsf(d) > 1 || a > 1920 * 1080 * .6f || (a *= .25f + u * u + d * d) >= area) continue;   // (items may lie over each other: the smaller one, the one whose middle is nearer)
        area = a; best = v; *o = it; }
    return best;
}
static void step(int kind, uint8_t *self) {
    if ((i32(self, 0xf0) & 15) != 15 || !self[0xa2]) return;      // not the one the player chooses in
    uint64_t t = G.now(); atomic_store(&t_list, t); if (!atomic_load(&g_phase)) return;
    int press = 0; uint8_t *to = NULL; item it; static int said;
    pthread_mutex_lock(&mu);
    if (g_phase == 1) {
        if (t - g_t > (g_or ? WAIT_OR : WAIT) * MS) { atomic_store(&g_phase, 0); if (g_or) atomic_store(&g_miss, 1); if (said++ < 40) fprintf(stderr, "[tap] nothing to choose at %.0f %.0f%s\n", g_x, g_y, zt_moves() ? " (the moves show)" : ""); }
        else if (!busy(kind, self) && (to = item_under(kind, self, &it))) {
            if (said++ < 40) fprintf(stderr, "[tap] %s \"%.*s\"\n", kind == GRID ? "grid" : "list", (int)(it.name.len < 40 ? it.name.len : 40), it.name.name);
            g_self = self; g_item = it.name.hash; g_steps = 0; g_t = t; atomic_store(&g_phase, 2); if (cursor(kind, self) == g_item) to = NULL; } }
    else if (g_phase == 2 && t - g_t > HOLD * MS) { atomic_store(&g_phase, 0); if (said++ < 40) fprintf(stderr, "[tap] the cursor did not get there: nothing pressed\n"); }
    else if (g_phase == 2 && g_self == self && !busy(kind, self) && cursor(kind, self) == g_item && g_steps++) { press = 1; atomic_store(&g_phase, 0); }   // (there for a step already: the item has taken it)
    pthread_mutex_unlock(&mu);
    if (to) ((void (*)(uint8_t *, uint8_t *, int))(void *)ptr(ptr(self, 0), 18 * 8))(self, to, 1);
    if (press) G.press();
}
void zt_cancel(void) { pthread_mutex_lock(&mu); if (g_phase) { atomic_store(&g_phase, 0); fprintf(stderr, "[tap] a button: the tap before it is forgotten\n"); } pthread_mutex_unlock(&mu); }
void zt_grid(uint8_t *self, void *t) { step(GRID, self); G.grid(self, t); }
void zt_list(uint8_t *self, void *t) { step(LIST, self); G.list(self, t); }

// ---------- what is drawn
enum { K_NONE = 1, K_MSG, K_MOVES, K_PARTY, K_MEGA, K_MINI, K_HELP, K_MAP, K_ASK, K_RUN, K_TITLE, K_BODY, K_LOAD };
static const char *const ANCHOR[2] = { "N_pos_00", "N_pos_01" };
static int kind_of(uint8_t *lay) {                               // from the layout's name (+0x30), kept by layout and name: looked at again every 256th time
    static struct { uint8_t *lay; const char *name; uint8_t kind, n; } C[256]; const char *nm = (const char *)ptr(lay, 0x30); unsigned h = (unsigned)((uintptr_t)lay >> 4) * 2654435761u >> 24;
    if (C[h].lay == lay && C[h].name == nm && ++C[h].n) return C[h].kind;
    char b[16] = { 0 }; int k = K_NONE; if (nm && G.peek(nm, b, 13)) k = !memcmp(b, "btl_app_waza_", 13) ? K_MOVES : !memcmp(b, "msg_body_0", 10) ? K_BODY : !memcmp(b, "msg_", 4) && memcmp(b, "msg_btl", 7) && memcmp(b, "msg_comm", 8) ? K_MSG : !memcmp(b, "hud_pokelist_", 13) ? K_PARTY :
        !memcmp(b, "btl_app_gauge", 13) ? K_MEGA : !memcmp(b, "hud_minimap_t", 13) ? K_MINI : !memcmp(b, "field_action_", 13) ? K_HELP : !memcmp(b, "map_top_00", 10) ? K_MAP :
        !memcmp(b, "hud_tips_00", 11) || !memcmp(b, "hud_guide_00", 12) ? K_ASK : !memcmp(b, "btl_app_run_0", 13) ? K_RUN : !memcmp(b, "title_menu_00", 13) ? K_TITLE : !memcmp(b, "loading_timer", 13) ? K_LOAD : K_NONE;
    C[h].lay = lay; C[h].name = nm; C[h].kind = (uint8_t)k; C[h].n = 0; return k;
}
static const uint8_t *named(const uint8_t *p, const char *a, int deep) {   // a pane under p, not far down
    if (!strncmp((const char *)p + 0xb0, a, 24)) return p;
    const uint8_t *head = p + 0x20, *q = ptr(p, 0x28); if (deep <= 0) return NULL;
    for (int i = 0; q && q != head && i < 64; i++, q = ptr(q, 8)) { const uint8_t *r = named(q - 8, a, deep - 1); if (r) return r; }
    return NULL;
}
// The HUD's own parts, looked at every 40 ms at most: where they are now, for a finger on them
static struct { float x, y, s; } H_mini, H_mega, H_btn[8];        // (H_btn: the six places, then the strip's two arrows; s 0: not there)
static int H_sel = -1, H_out; static pthread_mutex_t hm = PTHREAD_MUTEX_INITIALIZER; static _Atomic uint64_t t_party, t_mega, t_mini, t_help, t_map, t_ask, t_run, t_title, t_talk, t_load;
static int where(const uint8_t *p, float *x, float *y, float *s) { float r[4]; *s = 0; *x = NAN; if (p) place(p, r, s, x, y); if (*s < 0) *s = -*s; return *s > 0.05f && *x > -2000 && *x < 2000 && *y > -2000 && *y < 2000; }   // (no size needed; hidden: 0. The right arrow is the left one mirrored)
static void party(const uint8_t *root) {
    static const char *const N[8] = { "L_btn_00", "L_btn_01", "L_btn_02", "L_btn_03", "L_btn_04", "L_btn_05", "L_key_l_00", "L_key_r_00" };
    const uint8_t *l = named(root, "N_poke_list_00", 8); float x, y, s; int sel = -1, out = 0, n = 0, many = 0; if (!l) return;
    pthread_mutex_lock(&hm);
    for (int i = 0; i < 8; i++) { const uint8_t *b = named(l, N[i], 1); H_btn[i].s = 0; if (!where(b, &x, &y, &s)) continue;
        H_btn[i].x = x; H_btn[i].y = y; H_btn[i].s = s; n++; if (i > 5) continue;
        int dn = where(named(b, "P_icon_down_00", 14), &x, &y, &s) || where(named(b, "L_btn_key_00", 14), &x, &y, &s), up = where(named(b, "P_icon_up_00", 14), &x, &y, &s) || where(named(b, "L_btn_key_01", 14), &x, &y, &s);
        if (dn || up) { many += sel >= 0; sel = i; out = dn && !up; } }
    H_sel = many ? -1 : sel; H_out = out; pthread_mutex_unlock(&hm);
    if (n && !atomic_exchange(&t_party, G.now())) fprintf(stderr, "[tap] the party strip shows: %d parts, chosen %d%s\n", n, sel, out ? " (out)" : "");
}
static void hud(int k, const uint8_t *root) {
    float x, y, s, r[4];
    if (k == K_PARTY) { party(root); return; }
    if (k == K_ASK || k == K_RUN) { const uint8_t *a = named(root, "N_inout_00", 4);
        if (!a) a = named(root, "N_inout", 4);
        if (!a) a = named(root, "all", 1);
        if (where(a, &x, &y, &s) && !atomic_exchange(k == K_ASK ? &t_ask : &t_run, G.now())) fprintf(stderr, "[tap] the game names keys (%s)\n", k == K_ASK ? "hints" : "run"); return; }
    if (k == K_MAP) { if (where(named(root, "N_inout_00", 2), &x, &y, &s) && !atomic_exchange(&t_map, G.now())) fprintf(stderr, "[tap] the map is open\n"); return; }
    if (k == K_HELP) { const uint8_t *a = named(root, "N_interact_00", 10), *w = a ? named(a, "W_bg_00", 2) : NULL; if (w && place(w, r, NULL, NULL, NULL) && !atomic_exchange(&t_help, G.now())) fprintf(stderr, "[tap] the game says what A does\n"); return; }
    if (!where(named(root, k == K_MINI ? "N_map_00" : "N_main_00", 7), &x, &y, &s)) return;
    pthread_mutex_lock(&hm); if (k == K_MINI) { H_mini.x = x; H_mini.y = y; H_mini.s = s; } else { H_mega.x = x; H_mega.y = y; H_mega.s = s; } pthread_mutex_unlock(&hm);
    if (!atomic_exchange(k == K_MINI ? &t_mini : &t_mega, G.now())) fprintf(stderr, "[tap] the %s shows at %.0f %.0f\n", k == K_MINI ? "round map" : "Mega ring", x, y);
}
int zt_talk(void) { return fresh(&t_talk); }
int zt_load(void) { return fresh(&t_load); }
int zt_title(void) { uint64_t v = atomic_load(&t_title); return v && zt_ready() && G.now() - v < 1500 * MS; }   // (the words come and go: 1.5 s)
int zt_asks(void) { return (fresh(&t_ask) ? 1 : 0) | (fresh(&t_run) ? 2 : 0); }
int zt_help(void) { return fresh(&t_help); } int zt_minimap(void) { return fresh(&t_mini); } int zt_map(void) { return fresh(&t_map); }
int zt_party_sel(int *out) { if (!fresh(&t_party)) return -1; pthread_mutex_lock(&hm); int s = H_sel; if (out) *out = H_out; pthread_mutex_unlock(&hm); return s; }
int zt_hud_at(float x, float y) {
    int k = ZT_NONE; pthread_mutex_lock(&hm);
    if (fresh(&t_mini) && hypotf(x - H_mini.x, y - H_mini.y) < 135 * H_mini.s) k = ZT_MINIMAP;
    else if (fresh(&t_mega) && hypotf(x - H_mega.x, y - H_mega.y) < 80 * H_mega.s) k = ZT_MEGA;
    else if (fresh(&t_party)) for (int i = 0; i < 8; i++) { float s = H_btn[i].s; if (s > 0 && fabsf(x - H_btn[i].x) <= 38 * s && fabsf(y - H_btn[i].y) <= 58 * s) { k = i < 6 ? ZT_PARTY + i : i == 6 ? ZT_PARTY_L : ZT_PARTY_R; break; } }
    pthread_mutex_unlock(&hm); return k;
}
// the talk window: it is a wait from when its arrow is first there until the window goes (while the next line is written the arrow is gone); a window without one goes on by itself
static void body(const uint8_t *root) {
    static const char *const PART[2] = { "L_msg_00", "L_msg_sys_00" }, *const BASE[2] = { "W_base_00", "W_base_01" }; float r[4]; int win = 0, arrow = 0;
    for (int i = 0; i < 2; i++) { const uint8_t *p = named(root, PART[i], 4), *c; if (!p) continue;
        for (int j = 0; j < 2; j++) { const uint8_t *w = named(p, BASE[j], 6); if (w && place(w, r, NULL, NULL, NULL)) win = 1; }
        if ((c = named(p, "L_cursor_00", 6)) && (c = named(c, "P_cursor_00", 6)) && place(c, r, NULL, NULL, NULL)) arrow = 1; }
    if (win && (arrow || fresh(&t_talk)) && !atomic_exchange(&t_talk, G.now())) fprintf(stderr, "[tap] a line of talk waits\n");
}
_Atomic int zt_title_own;
void zt_draw(uint8_t *lay, void *info, void *cmd) {
    int k = kind_of(lay); const uint8_t *root;
    if (k != K_NONE && (root = ptr(lay, 0x18))) {
        float r[4], s, x, y;
        if (k == K_TITLE) {                                     // the picture of "Press A": drawn without it when the front end has its own words; the pane is as it was afterwards
            uint8_t *t = (uint8_t *)named(root, "N_text_00", 4); const uint8_t *key = t ? named(t, "P_key_00", 2) : NULL;
            if (key && place(key, r, NULL, NULL, NULL) && !atomic_exchange(&t_title, G.now())) fprintf(stderr, "[tap] the title waits\n");
            if (t && atomic_load(&zt_title_own)) { uint8_t was = t[0x58]; t[0x58] = was & ~1; G.draw(lay, info, cmd); t[0x58] = was; return; } }
        else if (k == K_LOAD) { const uint8_t *w = named(root, "P_bg_02", 6); if (w && place(w, r, NULL, NULL, NULL) && !atomic_exchange(&t_load, G.now())) fprintf(stderr, "[tap] the loading screen shows\n"); }   // (its wheel alone also turns while the game saves)
        else if (k == K_MSG || k == K_BODY) { if (k == K_BODY) body(root); const uint8_t *all = named(root, "all", 2); if (place(root, r, NULL, NULL, NULL) && (!all || (all[0x58] & 1 && all[0x59]))) atomic_store(&t_msg, G.now()); }
        else if (k >= K_PARTY) { static uint64_t seen[K_RUN + 1]; uint64_t t = G.now(); if (k == K_HELP || k == K_ASK || t - seen[k] >= 40 * MS) { seen[k] = t; hud(k, root); } }   // (of the prompts there are several at once)
        else for (int i = 0; i < 2; i++) { const uint8_t *a = named(root, ANCHOR[i], 4), *in; if (!a) continue;
            if (!place(a, r, &s, &x, &y) || ((in = named(a, "N_inout", 1)) && !((in[0x58] & 1) && in[0x59]))) break;
            atomic_store(&g_mx, bits(x)); atomic_store(&g_my, bits(y)); atomic_store(&g_ms, bits(s)); if (!atomic_exchange(&t_moves, G.now())) fprintf(stderr, "[tap] the moves show, middle %.0f %.0f\n", x, y);
            break; } }
    G.draw(lay, info, cmd);
}
// The plates, from their middle: a type's sign at 46 to 62 each way, the name beyond it (to the sides 87 to 433, over and under 172 to each side)
int zt_move_at(float x, float y) {
    if (!zt_moves()) return -1;
    float s = unbits(atomic_load(&g_ms)), dx = x - unbits(atomic_load(&g_mx)), dy = y - unbits(atomic_load(&g_my)) + 5; if (!(s > .1f)) return -1;
    dx /= s; dy /= s; float ax = fabsf(dx), ay = fabsf(dy); if (ax > 440 || ay > 165) return -1;
    if (ax >= 24 && ay <= 36) return dx > 0 ? 1 : 2;
    return ax <= 190 ? dy > 0 ? 0 : 3 : ay <= 80 ? dx > 0 ? 1 : 2 : -1;   // (a finger beside a side's name, where the upper and lower ones do not reach)
}
