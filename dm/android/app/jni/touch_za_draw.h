// Legends: Z-A's own touch controls, drawn (touch_za.h says what they are): thin, see-through, with pictures for what they do
static void flat(dm_ovl_item *it, int *n, int max, const ctl *c, int on, int lit, float a) {
    float r = on ? c->r * 0.93f : c->r, th = g_h / 1080.0f; int w = lit ? 246 : on ? 150 : 14;
    add(it, n, max, c->cx, c->cy, r, OVL_DISC, w, w, w + 4, (lit ? 0.88f : on ? 0.45f : 0.36f) * a);
    dm_ovl_item *o = add(it, n, max, c->cx, c->cy, r, OVL_RING, 255, 255, 255, (on || lit ? 0.95f : 0.55f) * a); if (o) o->ring = clampf(2.2f * th / r, 0.02f, 0.2f);
    o = add(it, n, max, c->cx, c->cy, r, OVL_DISC, 0, 0, 0, 0); if (o) { o->glyph = c->glyph; o->gscale = c->glyph >= OVL_I_HAND ? 0.66f : c->glyph == OVL_G_ZL || c->glyph == OVL_G_ZR ? 0.62f : 0.55f; o->galpha = 0.95f * a; o->gdark = lit ? 0.85f : 0; }
}
// the key a picture stands for, small at its edge, as the game draws its own: white with a dark letter
static void letter(dm_ovl_item *it, int *n, int max, float x, float y, float r, int glyph, float a) {
    dm_ovl_item *o; add(it, n, max, x, y, r * 1.14f, OVL_DISC, 0, 0, 0, 0.45f * a); o = add(it, n, max, x, y, r, OVL_DISC, 242, 242, 246, 0.95f * a); if (o) { o->glyph = glyph; o->gscale = glyph == OVL_G_ZL || glyph == OVL_G_ZR || glyph == OVL_G_L3 ? 0.74f : 0.66f; o->galpha = a; o->gdark = 0.9f; }
}
// the title: the hand and "Touch to start" where the game had "Press A", in the game's language (rows of the atlas: titles.py), breathing slowly
static int start_row(void) {
    static const char *const L[] = { "en", "fr", "de", "it", "es", "ja", "ko", "zh-Hans", "zh-Hant" }; const char *e = getenv("DM_LANG"); if (!e || !*e) return 0;
    if (!strcmp(e, "zh-CN")) return 7; if (!strcmp(e, "zh-TW")) return 8; for (int i = 0; i < 9; i++) if (!strncmp(e, L[i], strlen(L[i]))) return i; return 0;
}
static void draw_title(dm_ovl_item *it, int *n, int max, double t) {
    float b[4]; pic_box(b); float k = b[3], c = 64 * k, x0 = b[0] + 960 * b[2] - 8 * c, y = b[1] + (540 + 342) * k, a = 0.70f + 0.30f * (float)sin(t * 2.6); int row = OVL_T_START + 16 * start_row();
    // (the title's picture is nearly white: a dark pill behind white words, the hand beside them, clear of the logo; 12-28 on the S26+ white on white was hard to read)
    static const float HALF[9] = { 139, 260, 194, 174, 189, 193, 138, 131, 130 }; float hw = HALF[(row - OVL_T_START) / 16], ph = 46 * k, cx = b[0] + 960 * b[2], pw = (hw + 80) * k;
    dm_ovl_item *o = add(it, n, max, cx, y, ph, OVL_RRECT, 24, 26, 36, 0.80f); if (o) { o->x = cx - pw; o->w = 2 * pw; o->y = y - ph; o->h = 2 * ph; o->radius = 1; }
    o = add(it, n, max, cx - (hw + 28) * k, y, 34 * k, OVL_DISC, 0, 0, 0, 0); if (o) { o->glyph = OVL_I_HAND; o->gscale = 1; o->galpha = a; }
    x0 += 26 * k; for (int i = 0; i < 16; i++) { o = add(it, n, max, x0 + (i + 0.5f) * c, y, c / 2, OVL_RRECT, 0, 0, 0, 0); if (o) { o->radius = 0; o->glyph = row + i; o->gscale = 1; o->galpha = a; } }
}
static void draw_mobile(dm_ovl_item *it, int *n, int max, int idle, double t) {
    if (g_st == S_TITLE) draw_title(it, n, max, t);
    float ia = g_st == S_OTHER ? 0 : g_st == S_TALK ? 0.35f : 0.70f, all = idle ? ia : g_st == S_MENU || g_st == S_MAP || g_st == S_OTHER || g_st == S_TALK ? 0.75f : 1;
    for (int c = C_A; c < NCTL; c++) { if (!g_c[c].shown || !live_(c)) continue;
        int on = (g_btn & g_c[c].btn) != 0 && c != C_BACK, lit = c == C_ZL && g_st == S_FOCUS && on; float a = c == C_A && g_st == S_FIELD ? 1 : on ? 1 : all;
        if (c == C_ZR && on && (g_st == S_FIELD || g_st == S_FOCUS)) lit = 1;
        if (c == C_BACK) { int i = ball_finger(); on = i >= 0 && hit(C_BACK, g_ptr[i].x, g_ptr[i].y, 1.4f); a = 1; }
        if (c == C_MENU) { a = idle ? (g_st == S_OTHER ? 0 : 0.35f) : 0.8f; flat(it, n, max, &g_c[c], 0, 0, a); float bw = g_c[c].r * 0.90f, bh = g_c[c].r * 0.12f;
            for (int k = -1; k <= 1; k++) { dm_ovl_item *o = add(it, n, max, g_c[c].cx, g_c[c].cy, g_c[c].r, OVL_RRECT, 255, 255, 255, 0.95f * a); if (o) { o->x = g_c[c].cx - bw / 2; o->y = g_c[c].cy + k * g_c[c].r * 0.28f - bh / 2; o->w = bw; o->h = bh; o->radius = 0.5f; } }
            continue; }
        flat(it, n, max, &g_c[c], on, lit, a);
        if (c >= C_UP && c <= C_RIGHT) { float r = g_c[c].r, ox = c == C_LEFT ? -0.42f : c == C_RIGHT ? 0.42f : 0, oy = c == C_UP ? -0.42f : c == C_DOWN ? 0.42f : 0; add(it, n, max, g_c[c].cx + ox * r, g_c[c].cy + oy * r, r * 0.22f, OVL_DISC, 255, 255, 255, 0.9f * a); }
        static const int L[NCTL] = { [C_A] = OVL_G_A, [C_Y] = OVL_G_Y, [C_X] = OVL_G_X, [C_B] = OVL_G_B, [C_BACK] = OVL_G_B, [C_ZL] = OVL_G_ZL, [C_ZR] = OVL_G_ZR, [C_L3] = OVL_G_L3, [C_PLUS] = OVL_G_PLUS };
        if (g_c[c].glyph >= OVL_I_HAND) { float r = fmaxf(g_c[c].r * 0.30f, g_h * 0.019f), d = g_c[c].r * 0.72f; letter(it, n, max, g_c[c].cx + d, g_c[c].cy + d, r, L[c], a); } }
    if (g_stick_on || (!idle && g_st == S_FIELD)) {   // the stick: under the thumb; at rest only a hint of where to put it. Gold while past the ring (Dash)
        float r = g_c[C_STICK].r, th = g_h / 1080.0f, d = hypotf(g_knob_x - g_stick_x, g_knob_y - g_stick_y), a = g_stick_on ? 1 : 0.35f; int dash = g_stick_on && (g_btn & DM_BTN_B) && d > 0.9f * r;
        add(it, n, max, g_stick_x, g_stick_y, r, OVL_DISC, 14, 14, 18, 0.26f * a);
        dm_ovl_item *o = add(it, n, max, g_stick_x, g_stick_y, r, OVL_RING, 255, dash ? 208 : 255, dash ? 84 : 255, (dash ? 0.95f : 0.50f) * a); if (o) o->ring = clampf((dash ? 5.0f : 2.2f) * th / r, 0.01f, 0.2f);
        add(it, n, max, g_knob_x, g_knob_y, r * 0.44f, OVL_DISC, 255, 255, 255, (g_stick_on ? 0.62f : 0.40f) * a);
        if (g_st == S_FIELD && edge_run()) letter(it, n, max, g_stick_x + r * 0.71f, g_stick_y - r * 0.71f, g_h * 0.019f, OVL_G_B, a); }   // (past the ring is B)
    (void)t;
}
