/* One line of typed text on a computer: the caret and the selection (ui/tedit.h) in a text that may be longer than its
   box, and the two buttons a mouse needs under it. A TV and a phone type in their own keyboards; there field_here() is
   0 and the screens draw the line alone (field_line). */
#ifndef SB_FIELD_H
#define SB_FIELD_H
#include <stdint.h>
#include "core/hit.h"
#include "ui/osk.h"
#include "ui/tedit.h"
typedef struct {
  TEdit te;
  int first; /* the first byte shown, when the text is longer than its box */
} Field;
/* a computer's keyboard types here, and no drawn keys are up (k: a gamepad's) */
int field_here(const Osk *k);
/* the field opens with another text: the caret goes to its end */
void field_begin(Field *f);
/* a screen's text handler: s typed or pasted into buf (at most max bytes), "\b" takes off a character (or
   the selection) */
void field_type(Field *f, char *buf, int max, const char *s);
/* a screen's edit handler (ui/tedit.h's commands): 1 = done here. secret: nothing of it goes to the clipboard */
int field_edit(Field *f, char *buf, int max, int cmd, int secret, const Osk *k);
/* the text in the box, its caret and selection. shown: what is drawn for buf (dots for a password), a character for
   each of buf's. align: ALIGN_LEFT or ALIGN_CENTER */
void field_draw(Field *f, const char *buf, const char *shown, float x, float y, float w, float h, int px, int weight,
                uint32_t color, int align);
/* the same for any device: caret is its colour, 0 for none. f NULL: a text that a system's keyboard or the drawn one
   types at its end, so the end is what stays in view. align: ALIGN_RIGHT and ALIGN_START (the app's direction) too */
void field_line(Field *f, const char *buf, const char *shown, float x, float y, float w, float h, int px, int weight,
                uint32_t color, uint32_t caret, int align);
/* the box itself, for the mouse: the text cursor over it, and a click there does nothing else */
void field_box(float x, float y, float w, float h);
/* under the field, centred on cx: act(1) for the first button, act(0) for the other */
void field_buttons(const char *yes, const char *no, float cx, float y, HitFn act);
#endif
