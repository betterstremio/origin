#pragma once
#include <math.h>
/* Where a list of the player is scrolled to (its trays: screens/player.c). With keys it follows the item in focus. Under
   a desktop's mouse it is free: it holds still while the pointer goes over it and moves with the wheel, until a key or
   a new list (ls_reset). Pure arithmetic, in layout units from the list's start. */
#define LS_COL 100.0f /* a notch of the wheel over a list that runs down (as in Settings) */
#define LS_ROW 180.0f /* over a row of cards (as on Home) */

typedef struct {
  int free;
  int shown; /* it has been drawn since the reset: there is a place to hold */
  float at;
} ListScroll;

static inline void ls_reset(ListScroll *s) {
  s->free = s->shown = 0;
}
static inline void ls_hold(ListScroll *s) {
  if (s->shown)
    s->free = 1;
}
/* once a frame: follow, where the item in focus wants it; max, the furthest it goes (0 or less: all of it fits) */
static inline float ls_at(ListScroll *s, float follow, float max) {
  if (!s->free)
    s->at = follow;
  s->at = fminf(s->at, max);
  s->at = fmaxf(s->at, 0);
  s->shown = 1;
  return s->at;
}
/* the wheel: up and to the left are towards the start. A row takes either direction (a mouse has one wheel), a column
   only a movement that is mostly up or down */
static inline void ls_wheel(ListScroll *s, float dx, float dy, int row) {
  int side = fabsf(dx) > fabsf(dy);
  if (side && !row)
    return;
  ls_hold(s);
  if (s->free)
    s->at = fmaxf(s->at + (side ? dx : -dy) * (row ? LS_ROW : LS_COL), 0);
}
