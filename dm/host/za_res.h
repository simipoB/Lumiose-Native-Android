// Legends: Z-A 2.0.2: one automatic resolution (za_res.c has the story)
#ifndef ZA_RES_H
#define ZA_RES_H
#include <stdint.h>
enum { ZR_LEVELS = 7, ZR_FIXED = 0x10, ZR_FORCED = 0x30, ZR_SUM = 0x18, ZR_CALLS = 0x28, ZR_LOW = 0x2c, ZR_LEVEL = 0x40, ZR_WAIT = 0x50, ZR_LEAST = 0xa0 };   // the game's controller object (main+0x612d7c0)
typedef struct { double ms, budget; float floor, ceiling; int hold; float heat; double target; int even; float cap; } zr_in;   // the GPU's time of the last frame and what a frame may take, ms; the least and the most the picture may be, of its full width;
                                                                               //   hold: loading, nothing is judged; heat: what the phone's heat leaves of the budget (1, or 0: all of it); target: the time the phone is asked to
                                                                               //   finish a frame's work in, by its clocks (0: nobody asks); even: the first level down looks as good as the full picture (nr_temporal.c);
                                                                               //   cap: the player's 3D size, of the full width, for the levels to carry (0: none)
typedef struct { int level, least, floor_level, need, changed, heat; double avg; } zr_now;   // (level: what the GPU's time asks for; heat: what the heat asks for; the larger one is drawn)
void zr_reset(float start);                      // the first level, from a share of the full width (1: full)
int zr_judge(const zr_in *in, int cur, int least);  // once a frame: the level wanted; cur: the level the game draws at, least: the scene's own least (the game sets it)
int zr_dynamic(const uint8_t *ctl);              // the game leaves the level to the GPU's time now (not a fixed one: some cutscenes, full-screen menus)
int zr_before(uint8_t *ctl, int want);           // the game's function brings the level to want and says so to its renderer; returns what zr_after puts back
void zr_after(uint8_t *ctl, int least);
float zr_share(int level);                       // a level's share of the full width and height, as one number
void zr_get(zr_now *s);
#endif
