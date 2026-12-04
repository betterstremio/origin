/* A question before something with a cost, in the look of the other cards (the sheets' glass). OK says yes, Back says
   no, the other keys do nothing: a key flicking through a setting must not answer it by accident. */
#include "screens/confirmcard.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/hit.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/glass.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
  int open, info; /* info: a text to read, closed with OK or Back (no question) */
  float ch;
  double at, outAt;
  char title[120], body[480], yes[64], no[64];
  char *full, *page; /* info: the whole text, and the page shown */
  size_t *start, next; /* where each known page starts in full; where the page after the shown one starts */
  int pages, cap, at_page, total; /* pages known so far; start's size; the count once the last page has been reached */
  ConfirmCb cb;
  void *ud;
} C;
static SGlass glass;
#define CW 1040.0f
#define CH0 380.0f /* the question card's height */
#define PAD 56.0f
#define INFO_LINES 12 /* a page: text_draw_wrapped's most */
static void finish(int yes) {
  if (!C.open)
    return;
  C.open = 0;
  C.outAt = app_now();
  ConfirmCb cb = C.cb;
  C.cb = NULL;
  if (cb)
    cb(yes, C.ud);
}
static char *page_cut(const char *full, size_t from, size_t *to) {
  size_t n;
  text_wrap_page(full + from, CW - 2 * PAD, INFO_LINES, 28, 400, 0, &n);
  if (n == 0)
    n = strlen(full + from);
  char *page = malloc(n + 1);
  if (!page)
    return NULL;
  memcpy(page, full + from, n);
  page[n] = 0;
  *to = from + n;
  return page;
}
static void info_free(void) {
  free(C.full);
  C.full = NULL;
  free(C.start);
  C.start = NULL;
  free(C.page);
  C.page = NULL;
}
static void detach(void) {
  info_free();
  app_overlay = NULL;
}
static int page_set(int p) {
  size_t to;
  char *page = page_cut(C.full, C.start[p], &to);
  if (!page)
    return 0;
  int more = C.full[to] != 0;
  if (more && p + 1 == C.pages) {
    if (C.pages == C.cap) {
      size_t *grown = realloc(C.start, 2 * C.cap * sizeof *C.start);
      if (!grown) {
        free(page);
        return 0;
      }
      C.start = grown;
      C.cap *= 2;
    }
    C.start[C.pages++] = to;
  }
  free(C.page);
  C.page = page;
  C.next = to;
  C.at_page = p;
  if (!more)
    C.total = p + 1;
  return 1;
}
static void page_step(int d) {
  int p = C.at_page + d;
  if (p >= 0 && p < C.pages && p != C.at_page)
    page_set(p);
}
static int key(int k) {
  if (!C.open) {
    detach();
    app_key(app_mirror_key(k), 1, 0);
    return 1;
  } /* on its way out: the key is the page's */
  int m = app_mirror_key(k);
  if (C.info && (k == K_DOWN || m == K_RIGHT))
    page_step(1);
  else if (C.info && (k == K_UP || m == K_LEFT))
    page_step(-1);
  else if (k == K_OK)
    finish(1);
  else if (k == K_BACK)
    finish(0);
  return 1;
}
static void tick(float dt) {
  sglass_tick(&glass, dt);
  if (!C.open && app_now() - C.outAt >= 0.32 && app_overlay == &confirmCard)
    detach();
}
static void on_page(int a, int b) {
  (void)a;
  (void)b;
  if (C.at_page + 1 < C.pages)
    page_step(1);
  else
    page_set(0);
}
static void on_click(int a, int b) {
  (void)b;
  finish(a);
}
static float ease_q(float x) {
  return x <= 0 ? 0 : x >= 1 ? 1 : 1 - powf(1 - x, 4);
}
static void draw(void) {
  float op, dy, sc;
  if (C.open) {
    float k = ease_q((float)(app_now() - C.at) / 0.3f);
    op = k;
    dy = 18 * (1 - k);
    sc = 0.97f + 0.03f * k;
  } else {
    float t = (float)(app_now() - C.outAt), k = ease_q(t / 0.22f), o = t / 0.18f;
    o = o > 1 ? 1 : o;
    op = 1 - (o < 0.5f ? 2 * o * o : 1 - powf(-2 * o + 2, 2) / 2);
    dy = 14 * k;
    sc = 1 - 0.03f * k;
  }
  if (op <= 0.001f)
    return;
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float CH = C.ch, x = SB_W / 2 - CW / 2, y = SB_H / 2 - CH / 2, P = PAD, tw = CW - 2 * P,
        tx = rtl ? x + CW - P : x + P, ty = y + P;
  if (C.open)
    hit_act(0, 0, SB_W, SB_H, on_click, 0, 0); /* a click outside: no */
  gfx_opacity_push(op);
  gfx_offset_push(0, dy);
  gfx_scale_push(sc, sc, SB_W / 2, y + CH / 2);
  if (glass.ok && glass.a.v >= 0.999f)
    gfx_shadow_under(x, y + 30, CW, CH, 32, 80, BLACK_A(150), x, y, CW, CH, 32);
  else
    gfx_shadow(x, y + 30, CW, CH, 32, 80, BLACK_A(150));
  sglass_draw(&glass, x, y, CW, CH, 32);
  gfx_ring(x, y, CW, CH, 32, 1, WHITE_A(22));
  text_draw(C.title, tx, ty, 40, 700, WHITE_A(255), -0.5f, tw, al);
  ty += text_line_height(40) + 18;
  text_draw_wrapped(C.info ? C.page : C.body, tx, ty, tw, C.info ? INFO_LINES : 5, 28, 400, WHITE_A(215), 0, al,
                    28 * 1.42f);
  float hy = y + CH - P + 6;
  if (C.info) { /* Back closes (OK too); with several pages, the page number says which one and Down turns it */
    char pg[24];
    if (C.total)
      snprintf(pg, sizeof pg, "%d / %d", C.at_page + 1, C.total);
    else
      snprintf(pg, sizeof pg, "%d", C.at_page + 1);
    float w2 = key_hint(tx, hy, K_BACK, C.no, WHITE_A(220), rtl), px = rtl ? x + P : x + CW - P,
          wp = C.pages > 1 ? key_hint(px, hy, K_DOWN, pg, WHITE_A(200), !rtl) : 0;
    if (C.open) {
      hit_act(x, y, CW, CH, NULL, 0, 0);
      hit_act(rtl ? tx - w2 : tx, hy - 30, w2, 60, on_click, 0, 0);
      if (C.pages > 1)
        hit_act(rtl ? px : px - wp, hy - 30, wp, 60, on_page, 0, 0);
    }
  } else {
    float w1 = key_hint(tx, hy, K_OK, C.yes, WHITE_A(240), rtl), gap = 56, hx2 = rtl ? tx - w1 - gap : tx + w1 + gap,
          w2 = key_hint(hx2, hy, K_BACK, C.no, WHITE_A(200), rtl);
    if (C.open) {
      hit_act(x, y, CW, CH, NULL, 0, 0);
      hit_act(rtl ? tx - w1 : tx, hy - 30, w1, 60, on_click, 1, 0);
      hit_act(rtl ? hx2 - w2 : hx2, hy - 30, w2, 60, on_click, 0, 0);
    }
  }
  gfx_scale_pop();
  gfx_offset_pop();
  gfx_opacity_pop();
}
Screen confirmCard = { NULL, NULL, key, tick, draw, NULL, NULL, NULL };
static int info_load(const char *text) {
  char *full = strdup(text);
  size_t *start = malloc(8 * sizeof *start), to = 0;
  char *page = full && start ? page_cut(full, 0, &to) : NULL;
  if (!page) {
    free(full);
    free(start);
    return 0;
  }
  info_free();
  C.full = full;
  C.start = start;
  C.page = page;
  C.cap = 8;
  C.start[0] = 0;
  C.pages = 1;
  C.at_page = 0;
  C.next = to;
  C.total = 0;
  if (full[to])
    C.start[C.pages++] = to;
  else
    C.total = 1;
  return 1;
}
static void show(int info, const char *title, const char *body, const char *yes, const char *no, ConfirmCb cb,
                 void *ud) {
  if (info && !info_load(body))
    return;
  snprintf(C.title, sizeof C.title, "%s", title);
  snprintf(C.yes, sizeof C.yes, "%s", yes);
  snprintf(C.no, sizeof C.no, "%s", no);
  C.cb = cb;
  C.ud = ud;
  C.info = info;
  C.ch = CH0;
  C.at = app_now();
  C.open = 1;
  if (info) { /* as tall as its first page (the fullest) */
    int lines = text_wrap_count(C.page, CW - 2 * PAD, INFO_LINES, 28, 400, 0);
    C.ch = 2 * PAD + text_line_height(40) + 18 + lines * 28 * 1.42f + 12;
    if (C.ch > SB_H - 100)
      C.ch = SB_H - 100;
    glass.ok = 0; /* a solid card: the bake would rebuild its targets for the new height before the card shows */
  } else {
    snprintf(C.body, sizeof C.body, "%s", body);
    sglass_bake(&glass, SB_W / 2 - CW / 2, SB_H / 2 - C.ch / 2, CW, C.ch);
  }
  app_overlay = &confirmCard;
}
void confirm_show(const char *title, const char *body, const char *yes, const char *no, ConfirmCb cb, void *ud) {
  show(0, title, body, yes, no, cb, ud);
}
void info_show(const char *title, const char *body, const char *close) {
  show(1, title, body, "", close, NULL, NULL);
}
