#include "ui/field.h"
#include "core/app.h"
#include "core/form.h"
#include "platform/plat.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

int field_here(const Osk *k) {
#if SB_TEXT_EDIT
  return plat_text_input() && !form_touch() && !k->open;
#else
  (void)k;
  return 0;
#endif
}
void field_begin(Field *f) {
  f->te.len = -1;
  f->first = 0;
}
void field_type(Field *f, char *buf, int max, const char *s) {
  if (s[0] == '\b')
    tedit_cmd(&f->te, buf, max, TE_BACKSPACE, 0);
  else
    tedit_insert(&f->te, buf, max, s);
}
int field_edit(Field *f, char *buf, int max, int cmd, int secret, const Osk *k) {
  return field_here(k) && tedit_cmd(&f->te, buf, max, cmd, secret);
}

static int step(const char *s, int i) { /* the next character's start */
  if (s[i])
    i++;
  while (((unsigned char)s[i] & 0xc0) == 0x80)
    i++;
  return i;
}
static int back(const char *s, int i) {
  if (i > 0)
    i--;
  while (i > 0 && ((unsigned char)s[i] & 0xc0) == 0x80)
    i--;
  return i;
}
/* where buf's byte `at` is in what is shown: the same number of characters in */
static int shown_at(const char *buf, const char *shown, int at) {
  int o = 0;
  for (int i = 0; i < at && buf[i]; i = step(buf, i))
    o = step(shown, o);
  return o;
}
static float width(const char *s, int a, int b, int px, int wt) { /* of the bytes [a, b) */
  char t[1024];
  if (b <= a)
    return 0;
  snprintf(t, sizeof t, "%.*s", b - a, s + a);
  return text_width(t, px, wt, 0);
}
static float one(const char *s, int a, int px, int wt) {
  return width(s, a, step(s, a), px, wt);
}
static int runs_rtl(const char *s) { /* its first letter is Hebrew or Arabic: the line runs from the right */
  for (const unsigned char *p = (const unsigned char *)s; *p; p++)
    if (*p >= 0xd6 && *p <= 0xdb)
      return 1;
    else if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= 0xc3 && *p < 0xd6) || *p >= 0xe0)
      return 0;
  return 0;
}
/* The part of a text longer than its box that is drawn, [*a, *b): it follows the caret (at c). Measured character by
   character from the caret: a long address costs no more than what fits, and no line is wider than a texture */
static void window(const char *s, int c, int *a, int *b, float room, int px, int wt) {
  int n = (int)strlen(s), i, first = *a > n ? 0 : *a;
  while (first > 0 && ((unsigned char)s[first] & 0xc0) == 0x80)
    first--;
  float w = 0;
  if (c < first)
    first = c;
  for (i = c; i > first && w + one(s, back(s, i), px, wt) <= room; i = back(s, i))
    w += one(s, back(s, i), px, wt);
  first = i; /* (the caret had gone past the right edge) */
  for (i = c; i < n && w + one(s, i, px, wt) <= room; i = step(s, i))
    w += one(s, i, px, wt);
  *b = i;
  if (i == n) /* room left at the end (characters were deleted): more of the start */
    while (first > 0 && w + one(s, back(s, first), px, wt) <= room) {
      first = back(s, first);
      w += one(s, first, px, wt);
    }
  *a = first;
}
void field_draw(Field *f, const char *buf, const char *shown, float x, float y, float w, float h, int px, int weight,
                uint32_t color, int align) {
  field_line(f, buf, shown, x, y, w, h, px, weight, color, WHITE_A(240), align);
}
void field_line(Field *f, const char *buf, const char *shown, float x, float y, float w, float h, int px, int weight,
                uint32_t color, uint32_t caret, int align) {
  Field end; /* (typed on a system's keyboard or on the drawn one: at its end) */
  if (!f) {
    memset(&end, 0, sizeof end);
    field_begin(&end);
    f = &end;
  }
  tedit_sync(&f->te, buf);
  int sa, sb, c = shown_at(buf, shown, f->te.caret), a = 0, b = (int)strlen(shown);
  tedit_span(&f->te, &sa, &sb);
  sa = shown_at(buf, shown, sa);
  sb = shown_at(buf, shown, sb);
  float room = w - 4, lh = (float)text_line_height(px), ty = y + (h - lh) / 2;
  if (b < 300 && width(shown, 0, b, px, weight) <= room)
    f->first = 0;
  else {
    a = f->first;
    window(shown, c, &a, &b, room, px, weight);
    f->first = a;
  }
  char t[1024];
  snprintf(t, sizeof t, "%.*s", b - a, shown + a);
  float tw = text_width(t, px, weight, 0),
        x0 = align == ALIGN_CENTER                                                            ? x + (w - tw) / 2
             : align == ALIGN_RIGHT || (align == ALIGN_START && app_rtl() && !gfx_mirrored()) ? x + w - tw
                                                                                              : x;
  int rtl = runs_rtl(shown) != !!gfx_mirrored(); /* (a page drawn turned: places are, the words are not) */
  sa = sa < a ? a : sa > b ? b : sa;
  sb = sb < a ? a : sb > b ? b : sb;
  if (sa < sb) {
    float l = width(shown, a, sa, px, weight), r = width(shown, a, sb, px, weight);
    gfx_rect(rtl ? x0 + tw - r : x0 + l, ty, r - l, lh, col_alpha(ACC | 0xff000000u, 0.45f));
  }
  text_draw(t, x0, ty, px, weight, color, 0, 0, ALIGN_LEFT);
  if (caret && fmod(app_now(), 1.0) < 0.6) {
    float l = width(shown, a, c, px, weight);
    gfx_rect(rtl ? x0 + tw - l - 2 : x0 + l, ty + 2, 3, lh - 4, caret);
  }
}

static void stay(int a, int b) {
  (void)a;
  (void)b;
}
void field_box(float x, float y, float w, float h) {
  hit_act(x, y, w, h, stay, 0, 0);
  hit_text_last();
}
static float button_w(const char *s) {
  return fmaxf(170, text_width(s, 25, 600, 0) + 64);
}
static void button(const char *s, float x, float y, float w, int first, HitFn act) {
  float h = 60;
  int over = app_ptr_over(x, y, w, h);
  gfx_rrect(x, y, w, h, h / 2, WHITE_A(first ? (over ? 255 : 225) : (over ? 60 : 32)));
  text_draw(s, x + w / 2, y + (h - text_line_height(25)) / 2, 25, 600, first ? PAGE | 0xff000000u : WHITE_A(240), 0, 0,
            ALIGN_CENTER);
  hit_act(x, y, w, h, act, first, 0);
}
void field_buttons(const char *yes, const char *no, float cx, float y, HitFn act) {
  float wy = button_w(yes), wn = button_w(no), x = cx - (wy + 16 + wn) / 2;
  int rtl = app_rtl();
  button(yes, rtl ? x + wn + 16 : x, y, wy, 1, act);
  button(no, rtl ? x : x + wy + 16, y, wn, 0, act);
}
