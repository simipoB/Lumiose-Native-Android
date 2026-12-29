// za_tap.c: Legends: Z-A 2.0.2's menus and battle moves take a finger directly
#ifndef ZA_TAP_H
#define ZA_TAP_H
#include <stdint.h>
typedef struct { uint64_t hash; const char *name; uint64_t len; void *ref; } zt_key;   // the game's hashed name (ref: its counter; none here)
typedef struct {
    void (*grid)(uint8_t *self, void *t), (*list)(uint8_t *self, void *t);   // the game's own frame steps of its two kinds of list
    void (*draw)(uint8_t *layout, void *info, void *cmd);                    // nn::ui2d::Layout::Draw
    uint8_t *(*view)(uint8_t *self, const zt_key *name);                     // an item by its name
    uint8_t *(*pane)(uint8_t *screen, const zt_key *path);                   // a pane by its path in the list's own layout
    uint64_t scissor, bounding;                                             // the vtables of the panes that cut what is under them, and of outlines
    void (*press)(void);                                                    // A, once
    uint64_t (*now)(void);                                                  // ns
    int (*peek)(const void *from, void *to, int n);                         // a read that may fail: 1 = done
} zt_game;
void zt_init(const zt_game *g);
void zt_grid(uint8_t *self, void *t); void zt_list(uint8_t *self, void *t); void zt_draw(uint8_t *layout, void *info, void *cmd);   // in the places of the game's three
// for touch_ui.c; x right, y up from the middle of the 1920 x 1080 picture
int zt_ready(void);             // the three are in
int zt_menu(void);              // a list of the game's has the player's choice now
int zt_message(void);           // a message window shows
void zt_tap(float x, float y);  // choose what is there
void zt_tap_or(float x, float y);   // the same, on a move's name: answered sooner, zt_missed says when no item was there
int zt_missed(void);            // 1 once: the last zt_tap_or found no item
int zt_moves(void);             // the four moves show
int zt_move_at(float x, float y);   // 0 up (X), 1 right (A), 2 left (Y), 3 down (B); -1: none there
// the game's own HUD as buttons (touch_za.h), as it was last drawn
enum { ZT_NONE, ZT_MINIMAP, ZT_MEGA, ZT_PARTY_L, ZT_PARTY_R, ZT_PARTY };   // (ZT_PARTY + 0 to 5: a place in the party strip)
int zt_hud_at(float x, float y);
int zt_party_sel(int *out);     // the place the strip has chosen (-1: not known), and whether that Pokemon is out: the game's own arrow under it (up: send out, down: call back)
int zt_help(void);              // the game shows what A does here (Talk, Pick Up, Enter)
int zt_minimap(void);           // the round map shows
void zt_cancel(void);           // a button was pressed: a tap still on its way to its item is forgotten
int zt_talk(void);              // a line of talk that waits for a button (its arrow has shown): the player does not walk, whatever the camera says
int zt_load(void);              // the loading screen with its hint
int zt_title(void);             // the title screen waits for a button; zt_title_own: its "press A" is left out (the front end says "touch to start")
extern _Atomic int zt_title_own;
int zt_asks(void);              // the game names keys while the player walks or fights: 1 its hint box or bar, 2 "run" (-), 3 both
int zt_map(void);               // the big map is open
#endif
