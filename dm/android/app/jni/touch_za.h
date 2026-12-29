// Legends: Z-A's own touch controls, as a phone game has them (DM_TOUCH_STYLE, Controls -> Touch style: "mobile" this; "" or "switch" the Switch's buttons, the standard: the user went back to them 12-28). Included by touch_ui.c.
// What is on the screen follows what the game shows (za_look.c: the player steers; za_tap.c: what it draws):
//   walking        the stick comes to the left thumb and follows it (past its ring: Dash); right: roll, the ball, focus (ZL), crouch, and the hand while the game says what A does.
//                  The game's own HUD are buttons: the round map (+), a Pokemon in the strip (chosen and sent out; the one that is out: called back), the Mega ring (the right stick's press)
//   focus          the moves are their own buttons (za_plate); focus, the ball and + (a Plus Move) stay
//   a menu         a tap chooses, a drag goes through the list, the arrow is back; the keys the menus use besides (A X Y L R ZL ZR + -) small at the sides, beside the picture where there is room
//   a message      nothing but the arrow: a tap anywhere goes on
//   the big map    a drag moves it, two fingers zoom
//   loading        nothing
//   the title      "Touch to start" in place of the game's "Press A"; a tap anywhere
//   anything else  (scenes, loading, the title) nothing until touched, then the menus' keys; a tap is A
// The game goes on naming keys ("Press Y", an A over a door): every picture has its letter, and what has no picture (B L - +) comes while the game shows its hint box or bar (zt_asks)
// The ball: held it aims (the finger turns the camera), lifted it throws, lifted on the cross it is put away. Tests: GalarArceus-Kit/engine-tools/za-look/touch
enum { S_PAD, S_FIELD, S_FOCUS, S_MENU, S_TALK, S_MAP, S_OTHER, S_EDIT, S_TITLE, S_LOAD };   // (S_PAD: the Switch's buttons)
extern int zt_hud_at(float x, float y) __attribute__((weak)); extern int zt_party_sel(int *out) __attribute__((weak)); extern int zt_help(void) __attribute__((weak));
extern int zt_title(void) __attribute__((weak)); extern _Atomic int zt_title_own __attribute__((weak)); extern int zt_asks(void) __attribute__((weak)); extern int zt_minimap(void) __attribute__((weak)); extern int zt_map(void) __attribute__((weak));
enum { HUD_NONE, HUD_MAP, HUD_MEGA, HUD_L, HUD_R, HUD_POKE };               // (za_tap.h's ZT_*)
static int g_mob = -1; static double g_st_t = -1e9, g_st_t0;                // g_st_t0: since when this one is laid out; what is laid out, and since when something else would be right
static int mobile(void) {
    g_mob = 0;   // (not offered here: its pictures are not in overlay/ovl_font.h)
    return g_mob && ZA_MOVES && zt_hud_at && zt_ready && zt_ready() && dm_look_ready && dm_look_ready();
}
static int state_for(void) {
    if (g_edit) return S_EDIT;
    if (zt_load && zt_load()) return S_LOAD;
    if (zt_title() && !za_field() && !zt_message()) return S_TITLE;
    if (zt_map()) return S_MAP;
    if (za_field() || (zt_moves() && !za_menu())) return (g_btn & DM_BTN_ZL) || zt_moves() ? S_FOCUS : S_FIELD;
    return za_menu() ? zt_message() ? S_TALK : S_MENU : zt_message() ? S_TALK : S_OTHER;
}
static int state_step(double t) {   // the state to lay out: a change to nothing known waits 0.4 s, one between known ones 0.1 s (between two lines of talk, while a menu slides in); walking and focus at once
    if (&zt_title_own) atomic_store(&zt_title_own, mobile() && g_visible);   // (with a controller the game's own words)
    if (!mobile()) return g_st = S_PAD;
    int to = state_for(); if (to == g_st) { g_st_t = t; return g_st; }
    double wait = to == S_OTHER ? 0.4 : to == S_FIELD || to == S_FOCUS || to == S_EDIT || to == S_TITLE || to == S_LOAD || g_st == S_LOAD || g_st == S_PAD || g_st == S_EDIT || g_st == S_OTHER ? 0 : 0.1;
    if (t - g_st_t >= wait) { static int n; if (n++ < 200) fprintf(stderr, "[touch] the screen: %s\n", (const char *[]){ "buttons", "walking", "focus", "menu", "message", "map", "other", "editor", "title", "loading" }[to]); g_st = to; g_st_t = g_st_t0 = t; } return g_st;
}
static int in_list(void) { return g_st == S_MENU || (g_st == S_TALK && za_menu()); }
// ---------- where things are, in screen heights
static void put(int c, float x, float y, float r, int glyph) { g_c[c].cx = x; g_c[c].cy = y; g_c[c].r = r; g_c[c].glyph = glyph; g_c[c].shown = 1; }
static void lay_mobile(int st, float w, float h) {
    float s = h, b[4]; pic_box(b); float bar = b[0], in = bar > 0.13f * s ? bar / 2 : 0.075f * s, kr = 0.050f * s;   // (bar: the empty strip beside the picture; its middle, if it is wide enough for a button)
    for (int c = C_A; c < NCTL; c++) g_c[c].shown = 0;
    g_c[C_RSTICK].shown = 0; g_c[C_STICK].cx = 0.30f * s; g_c[C_STICK].cy = h - 0.44f * s; g_c[C_STICK].r = 0.125f * s; g_c[C_STICK].shown = 1;
    if (bar > 0.13f * s) put(C_MENU, in, 0.10f * s, 0.040f * s, OVL_G_NONE); else put(C_MENU, w * 0.5f - 0.06f * s, 0.05f * s, 0.036f * s, OVL_G_NONE);
    if (st == S_TITLE || st == S_LOAD) { g_c[C_STICK].shown = 0; return; }
    if (st == S_FIELD || st == S_FOCUS || st == S_EDIT) {
        put(C_ZL, w - 0.19f * s, h - 0.53f * s, 0.066f * s, OVL_I_FOCUS); put(C_ZR, w - 0.41f * s, h - 0.45f * s, 0.066f * s, OVL_I_BALL);
        if (st != S_FOCUS) {
            put(C_Y, w - 0.21f * s, h - 0.31f * s, 0.088f * s, OVL_I_ROLL); put(C_A, w - 0.43f * s, h - 0.25f * s, 0.066f * s, OVL_I_HAND); put(C_L3, w - 0.60f * s, h - 0.36f * s, 0.046f * s, OVL_I_CROUCH);
            if (bar > 0.13f * s) put(C_X, w - in, 0.10f * s, 0.052f * s, OVL_I_MENU); else put(C_X, w * 0.5f + 0.06f * s, 0.05f * s, 0.042f * s, OVL_I_MENU);
            if (st == S_EDIT) { put(C_MINUS, w * 0.5f + 0.17f * s, 0.05f * s, 0.040f * s, OVL_G_MINUS); g_c[C_B].shown = g_c[C_L].shown = 0; }   // (the editor's: held it saves, with + it resets)
            put(C_L, w - 0.76f * s, h - 0.38f * s, 0.046f * s, OVL_G_L); put(C_B, w - 0.76f * s, h - 0.25f * s, 0.052f * s, OVL_G_B);   // (both only while the game names keys, there(); the editor can keep L)
            put(C_PLUS, w * 0.5f + (st == S_EDIT ? 0.28f : 0.17f) * s, 0.05f * s, 0.040f * s, st == S_EDIT ? OVL_G_PLUS : OVL_I_MAP);   // (walking: only where the game shows no round map, live_())
        } else put(C_PLUS, w - 0.60f * s, h - 0.43f * s, 0.050f * s, OVL_G_PLUS);
        if (st != S_EDIT) put(C_MINUS, w - 0.76f * s, h - 0.51f * s, 0.046f * s, OVL_G_MINUS);   // (while the game names it)
        put(C_BACK, w - 0.62f * s, h - 0.62f * s, 0.060f * s, OVL_I_CROSS);   // (only while the ball is held, live_())
        return; }
    put(C_B, w - in, h - 0.12f * s, 0.062f * s, OVL_I_BACK); if (st == S_TALK) return;
    static const struct { int c, right; float y; } K[] = { { C_A, 1, 0.27f }, { C_X, 1, 0.40f }, { C_Y, 1, 0.53f }, { C_R, 1, 0.66f }, { C_ZR, 1, 0.79f }, { C_PLUS, 1, 0.92f }, { C_L, 0, 0.66f }, { C_ZL, 0, 0.53f }, { C_MINUS, 0, 0.40f }, { C_R3, 0, 0.27f }, { C_L3, 0, 0.14f } };
    static const int G[NCTL] = { [C_A] = OVL_G_A, [C_X] = OVL_G_X, [C_Y] = OVL_G_Y, [C_R] = OVL_G_R, [C_ZR] = OVL_G_ZR, [C_PLUS] = OVL_G_PLUS, [C_L] = OVL_G_L, [C_ZL] = OVL_G_ZL, [C_MINUS] = OVL_G_MINUS, [C_R3] = OVL_G_R3, [C_L3] = OVL_G_L3 };
    for (unsigned i = 0; i < sizeof K / sizeof *K; i++) put(K[i].c, K[i].right ? w - in : in, h - K[i].y * s, kr, G[K[i].c]);
    if (st == S_OTHER) { float x = 0.42f * s, y = h - 0.19f * s, d = 0.090f * s, r = 0.046f * s; put(C_UP, x, y - d, r, OVL_G_NONE); put(C_DOWN, x, y + d, r, OVL_G_NONE); put(C_LEFT, x - d, y, r, OVL_G_NONE); put(C_RIGHT, x + d, y, r, OVL_G_NONE); }   // (a menu's drag and the party strip are these elsewhere)
}
// the player may place these; everything else goes with what the game shows
static int movable(int c) { return c == C_STICK || c == C_MENU || c == C_A || c == C_X || c == C_Y || c == C_L || c == C_ZL || c == C_ZR || c == C_L3; }
static void lay_player(float w, float h) {
    if (g_st != S_FIELD && g_st != S_FOCUS && g_st != S_EDIT) return;
    for (int c = 0; c < NCTL; c++) if (g_ov[c].set && movable(c)) { int is = g_c[c].shown; if (g_st == S_FOCUS && !is) continue;
        g_c[c].cx = g_ov[c].fx * w; g_c[c].cy = g_ov[c].fy * h; g_c[c].r = g_ov[c].fr * h; g_c[c].shown = g_ov[c].shown; }   // (L hidden in the editor stays away; not touched there: with the hints)
}
static int ball_finger(void) { for (int i = 0; i < 10; i++) if (g_ptr[i].id >= 0 && g_ptr[i].target == C_ZR) return i; return -1; }
static int live_(int c) {            // a control that is laid out: is it there just now?
    if (g_st != S_FIELD && g_st != S_FOCUS) return 1;
    if (c == C_BACK) { int i = ball_finger(); return i >= 0 && now_s() - g_ptr[i].t0 > 0.2; }
    if (c == C_MINUS) return zt_asks(); if (c == C_B || (c == C_L && !g_ov[C_L].set)) return zt_asks() & 1;
    if (g_st == S_FIELD) { if (c == C_A) return zt_help(); if (c == C_PLUS) return !zt_minimap() || (zt_asks() & 1); }
    return 1;
}
// ---------- fingers
static int hud_at(float x, float y) { float mx, my; win_to_mid(x, y, &mx, &my); return zt_hud_at(mx, my); }
static int target_mobile(float x, float y) {
    int fld = g_st == S_FIELD || g_st == S_FOCUS;
    for (int c = C_A; c < NCTL; c++) if (live_(c) && hit(c, x, y, 1.0f)) return c;
    if (fld) { int k = hud_at(x, y); if (k != HUD_NONE && !(k == HUD_MAP && g_st == S_FOCUS)) return C_SEL;   // (in focus + is the Plus Move)
        int p = za_plate(x, y); if (p >= 0) return g_btn & DM_BTN_ZL ? p : C_CAM; }                          // (without ZL: a tap holds it around the press, touch_ui_event)
    int best = -1; float near = 1.3f; for (int c = C_A; c < NCTL; c++) if (g_c[c].shown && live_(c)) { float d = hypotf(x - g_c[c].cx, y - g_c[c].cy) / g_c[c].r; if (d < near) { near = d; best = c; } }   // thumbs miss: the nearest within 1.3 times the drawing
    if (best >= 0) return best;
    return (fld || g_st == S_OTHER) && x < g_w * 0.45f && y > g_h * 0.16f ? C_STICK : C_CAM;
}
// the party strip: its own arrows are pressed until it has chosen the Pokemon that was tapped, then that one is sent out
static int g_pk = -1; static double g_pk_t, g_pk_next;
static void press(uint64_t b) { dm_input_press_frames(b, 60000000ull, 2); }
static void party_step(double t) {
    if (g_pk < 0) return; int out = 0, at = zt_party_sel(&out);
    if (t - g_pk_t > 2.0) { fprintf(stderr, "[touch] the strip did not get to place %d (at %d)\n", g_pk, at); g_pk = -1; return; }
    if (t < g_pk_next || at < 0) return;
    if (at == g_pk) { if (!out) press(DM_BTN_UP); g_pk = -1; return; }
    press(g_pk > at ? DM_BTN_RIGHT : DM_BTN_LEFT); g_pk_next = t + 0.18;
}
static void hud_tap(int k, double t) {
    int out = 0, at = zt_party_sel(&out); static int n; if (n++ < 60) fprintf(stderr, "[touch] the game's HUD tapped: %d (chosen %d%s)\n", k, at, out ? ", out" : "");
    if (k == HUD_MAP) press(DM_BTN_PLUS); else if (k == HUD_MEGA) press(DM_BTN_RS); else if (k == HUD_L) press(DM_BTN_LEFT); else if (k == HUD_R) press(DM_BTN_RIGHT);
    else if (k - HUD_POKE == at) press(out ? DM_BTN_DOWN : DM_BTN_UP);
    else if (at >= 0) { g_pk = k - HUD_POKE; g_pk_t = t; g_pk_next = 0; }
    else return;
    click_locked();
}
static void stick_at(float x, float y) { g_stick_on = 1; g_stick_x = float_on() ? x : g_c[C_STICK].cx; g_stick_y = float_on() ? y : g_c[C_STICK].cy; }   // (right under the thumb, also at an edge: a ring kept on the screen would walk at once)
static void hud_move(int i, double t) {   // a finger on the HUD that is no tap: sideways over the strip chooses the next one; else it walks or looks as beside the HUD
    float dx = g_ptr[i].x - g_ptr[i].x0, dy = g_ptr[i].y - g_ptr[i].y0; int k = g_ptr[i].hk;
    if (fabsf(dx) < g_h * 0.03f && fabsf(dy) < g_h * 0.03f && t - g_ptr[i].t0 < 0.3) return;
    if (k >= HUD_L && fabsf(dx) > 2 * fabsf(dy) && t - g_ptr[i].t0 < 0.3) { press(dx > 0 ? DM_BTN_RIGHT : DM_BTN_LEFT); click_locked(); g_ptr[i].hk = HUD_NONE; return; }
    if (k == HUD_NONE) return;            // (its swipe is done)
    if (g_ptr[i].x0 < g_w * 0.45f && g_ptr[i].y0 > g_h * 0.16f) { g_ptr[i].target = C_STICK; stick_at(g_ptr[i].x0, g_ptr[i].y0); } else g_ptr[i].target = C_CAM;
}
// a drag in a menu: a row for every 7 % of the screen's height, the list going with the finger; a flick adds some
static uint64_t g_row; static int g_rows; static double g_row_next;
static void rows(uint64_t b, int n) { if (b != g_row) { g_row = b; g_rows = 0; } g_rows = g_rows + n > 6 ? 6 : g_rows + n; }
static void rows_step(double t) { if (g_rows > 0 && !in_list()) g_rows = 0; if (g_rows > 0 && t >= g_row_next) { press(g_row); g_rows--; g_row_next = t + 0.12; } }
static void list_drag(int i) {
    float st = g_h * 0.07f; if (!in_list()) return;
    while (fabsf(g_ptr[i].y - g_ptr[i].sy) >= st) { int up = g_ptr[i].y < g_ptr[i].sy; g_ptr[i].sy += up ? -st : st; g_ptr[i].sx = g_ptr[i].x; rows(up ? DM_BTN_DOWN : DM_BTN_UP, 1); }
    while (fabsf(g_ptr[i].x - g_ptr[i].sx) >= st * 1.4f) { int lf = g_ptr[i].x < g_ptr[i].sx; g_ptr[i].sx += lf ? -st * 1.4f : st * 1.4f; g_ptr[i].sy = g_ptr[i].y; rows(lf ? DM_BTN_RIGHT : DM_BTN_LEFT, 1); }
}
static void list_flick(int i) { if (in_list() && now_s() - g_cam_t < 0.05 && fabsf(g_cam_vy) > g_h * 1.8f && fabsf(g_cam_vy) > fabsf(g_cam_vx) && now_s() - g_ptr[i].t0 < 0.35) rows(g_cam_vy < 0 ? DM_BTN_DOWN : DM_BTN_UP, 3); }
static void follow(int i) {         // the ring comes after a thumb that went far beyond it: turning back then acts at once
    float dx = g_ptr[i].x - g_stick_x, dy = g_ptr[i].y - g_stick_y, d = hypotf(dx, dy), far = g_c[C_STICK].r * 1.6f; if (g_st == S_PAD || !float_on() || d <= far) return;
    g_stick_x += dx * (1 - far / d); g_stick_y += dy * (1 - far / d);
}
static double g_zoom_t; static float g_zoom, g_pinch0;
static void map_step(double t, float *lx, float *ly, float *ry) {   // the big map: the finger's speed on the left stick (it goes with the finger), a pinch as pushes of the right one
    int n = 0, f[2]; for (int i = 0; i < 10; i++) if (g_ptr[i].id >= 0 && g_ptr[i].target == C_CAM) { if (n < 2) f[n] = i; n++; }
    if (n == 1) { float v = g_h / 0.5f; *lx = clampf(-g_cam_vx / v, -1, 1); *ly = clampf(g_cam_vy / v, -1, 1); }
    if (n == 2) { float d = hypotf(g_ptr[f[0]].x - g_ptr[f[1]].x, g_ptr[f[0]].y - g_ptr[f[1]].y); if (g_pinch0 <= 0) g_pinch0 = d;
        if (d > g_pinch0 + g_h * 0.12f || d < g_pinch0 - g_h * 0.12f) { g_zoom = d > g_pinch0 ? 1 : -1; g_zoom_t = t; g_pinch0 = d; click_locked(); } }
    else g_pinch0 = 0;
    *ry = t - g_zoom_t < 0.15 ? g_zoom : 0;
}
static int ball_up(int i) {         // the ball's finger lifts: on the cross it is put away (B while ZR is still held)
    if (now_s() - g_ptr[i].t0 <= 0.2 || !hit(C_BACK, g_ptr[i].x, g_ptr[i].y, 1.4f)) return 0;
    g_held_until[C_ZR] = now_s() + 0.25; press(DM_BTN_B); fprintf(stderr, "[touch] the ball is put away\n"); return 1;
}
