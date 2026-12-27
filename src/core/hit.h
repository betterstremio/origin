/* What the pointer can land on: each screen registers its rectangles while it draws (the later one
   is on top), with what pointing at it does (focus) and what a click on it does (act, on release;
   without act a click is the OK key). A shield absorbs clicks (a sheet's body). */
#ifndef SB_HIT_H
#define SB_HIT_H
typedef void (*HitFn)(int a, int b);
typedef struct {
  float x, y, w, h;
  HitFn focus, act, hold;
  int a, b, shield, nav, peek;
  int mir; /* made while a page was drawn mirrored (right to left on a phone): the rectangle is the mirrored one */
  int text; /* a text field: a desktop window shows the text cursor over it (hit_text_last) */
} Hit; /* hold: a finger held on it (phones; core/touch.h) */
/* peek (a desktop window): only part of it shows (cut by a clip or the screen's edge), or the screen marked it
   (hit_peek_last): pointing at it does nothing, a click brings it into view (focus, no OK) */
void hit_begin(void); /* each frame, before drawing */
int hit_count(void); /* what is registered so far ... */
void hit_trim(int to); /* ... and dropping what came after (a page drawn only to be seen leaving) */
void hit_add(float x, float y, float w, float h, HitFn focus, HitFn act, int a, int b);
void hit_add_nav(float x, float y, float w, float h, HitFn focus, HitFn act, int a, int b);
void hit_peek_last(void); /* the last one added: a click brings it in, hovering does not */
void hit_text_last(void); /* the last one added is a text field */
void hit_add_hold(float x, float y, float w, float h, HitFn focus, HitFn act, HitFn hold, int a,
                  int b); /* a phone: a tap acts, a long press holds */
void hit_shield(float x, float y, float w, float h);
void hit_act(float x, float y, float w, float h, HitFn act, int a, int b); /* acts on release, no focus */
const Hit *hit_at(float x, float y); /* the topmost one, or NULL */
const Hit *hit_get(int i); /* the i-th registered, 0 to hit_count() - 1 */
int hit_same(const Hit *a, const Hit *b); /* the same element (not the same rect) */
/* set while a screen reader runs on a phone (core/reader.c): the list starts again; it was cut back to to */
extern void (*hit_began)(void);
extern void (*hit_trimmed)(int to);
#endif
