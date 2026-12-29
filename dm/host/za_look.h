// za_look.c: Legends: Z-A 2.0.2's cameras take a finger's movement directly
#ifndef ZA_LOOK_H
#define ZA_LOOK_H
#include <stdint.h>
enum { ZL_STEERS = 0x158, ZL_TURNS = 0x24, ZL_HAS_TARGET = 0xa10, ZL_YAW = 0x158, ZL_HEIGHT = 0x15c, ZL_ON = 0x158, ZL_T_YAW = 0x15c, ZL_T_PITCH = 0x160 };
typedef void (*zl_step)(uint8_t *self, void *ctx);
typedef struct {
    zl_step input, orbit, target;            // the game's own three
    uint8_t *(*record)(uint8_t *self);       // main+0xc7da0: the record a step belongs to
    void (*take)(float *x, float *y);        // what the finger moved since the last time, in screen heights, right and up positive
    void (*seen)(int rest);                  // a camera that takes it steps now
    float turn, height;                      // radians and orbit heights a screen height's drag turns
} zl_game;
void zl_init(const zl_game *g);
void zl_input(uint8_t *self, void *ctx); void zl_orbit(uint8_t *self, void *ctx); void zl_target(uint8_t *self, void *ctx);
#endif
