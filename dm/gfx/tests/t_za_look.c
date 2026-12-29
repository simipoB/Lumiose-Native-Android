// za_look.c on the PC: what the finger moved goes to each camera once, only while the player steers, and nothing is left over
#include "../../host/za_look.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
static uint8_t R[0xb00], R2[0xb00], in[0x200], orb[0x200], tar[0x200], *owner = R; static float px, py, yaw, h, sx; static int uses = 1, seen, rest, bad;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); bad++; } } while (0)
static float g(uint8_t *p, int o) { float v; memcpy(&v, p + o, 4); return v; } static void s(uint8_t *p, int o, float v) { memcpy(p + o, &v, 4); }
static void i_(uint8_t *self, void *c) { (void)c; memset(R, 0, 0x36); if (self[ZL_STEERS]) { s(R, 0, sx); R[ZL_TURNS] = sx != 0; } }
static void o_(uint8_t *self, void *c) { (void)c; if (!uses) return; yaw += g(self, ZL_YAW); h += g(self, ZL_HEIGHT); s(self, ZL_YAW, 0); s(self, ZL_HEIGHT, 0); }
static void t_(uint8_t *self, void *c) { (void)self; (void)c; }
static uint8_t *rec(uint8_t *self) { (void)self; return owner; }
static void take(float *x, float *y) { *x = px; *y = py; px = py = 0; } static void sn(int r) { seen++; rest = r; }
static int near_(float a, float b) { return fabsf(a - b) < 1e-5f; }
int main(void) {
    zl_init(&(zl_game){ i_, o_, t_, rec, take, sn, 2.f, .5f });
    zl_orbit(orb, 0); CHECK(!seen);                                             // before the pad was ever read
    in[ZL_STEERS] = 1; zl_input(in, 0); zl_orbit(orb, 0); CHECK(seen == 1 && rest && yaw == 0 && !R[ZL_TURNS]);
    px = .1f; py = .2f; zl_input(in, 0); CHECK(R[ZL_TURNS]); zl_orbit(orb, 0); CHECK(near_(yaw, -.2f) && near_(h, -.1f)); zl_orbit(orb, 0); CHECK(near_(yaw, -.2f));   // once a frame
    zl_input(in, 0); zl_orbit(orb, 0); CHECK(near_(yaw, -.2f) && !R[ZL_TURNS]);  // nothing left
    uses = 0; s(orb, ZL_YAW, .03f); px = .1f; zl_input(in, 0); zl_orbit(orb, 0); CHECK(near_(g(orb, ZL_YAW), .03f)); uses = 1; zl_input(in, 0); zl_orbit(orb, 0); CHECK(near_(yaw, -.17f));   // a step that did not use it: dropped, the game's own extra kept
    yaw = 0; px = .1f; py = .1f; zl_input(in, 0); zl_target(tar, 0); CHECK(g(tar, ZL_T_YAW) == 0);                                      // not in use
    tar[ZL_ON] = 1; zl_target(tar, 0); CHECK(g(tar, ZL_T_YAW) == 0); R[ZL_HAS_TARGET] = 1; zl_target(tar, 0); CHECK(near_(g(tar, ZL_T_YAW), -.2f) && near_(g(tar, ZL_T_PITCH), .2f)); zl_orbit(orb, 0); CHECK(near_(yaw, -.2f));   // both cameras
    yaw = 0; px = .1f; zl_input(in, 0); owner = R2; zl_orbit(orb, 0); CHECK(yaw == 0); owner = R;                                       // another record's camera
    in[ZL_STEERS] = 0; px = .1f; zl_input(in, 0); int n = seen; zl_orbit(orb, 0); zl_target(tar, 0); CHECK(yaw == 0 && seen == n && px == 0);   // the player does not steer: dropped
    in[ZL_STEERS] = 1; sx = .5f; zl_input(in, 0); zl_orbit(orb, 0); CHECK(!rest && R[ZL_TURNS] && yaw == 0);                             // the stick: the game's own
    printf(bad ? "%d wrong\n" : "t_za_look: all right\n", bad); return bad != 0;
}
