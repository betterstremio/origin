/* A whole list on a phone or a tablet (a row's See all, a collection of films): the list's name, what can be chosen in
   it (a genre, a year) as chips, then its titles in a grid that goes on as it is scrolled. The data is the TV page's
   (catgrid.c). A tap opens a title, a long press its card. */
#include "screens/phone.h"
#include "screens/catgrid.h"
#include "core/hit.h"
#include "core/keys.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>

static struct {
  Scroller page, chips;
  unsigned gen;
} C;
static void enter(const void *p) {
  catScreen.enter(p);
  if (p) {
    scroller_set(&C.page, 0);
    scroller_set(&C.chips, 0);
  }
}
static int key(int k) {
  if (k == K_BACK)
    catScreen.key(k); /* (the list is let go) */
  return 0;
}
static void tick(float dt) {
  if (C.gen != cat_gen()) {
    C.gen = cat_gen();
    scroller_set(&C.page, 0);
  }
  scroller_tick(&C.page, dt);
  scroller_tick(&C.chips, dt);
}
static void back_act(int a, int b) {
  (void)a;
  (void)b;
  app_back();
}
static void tap(int i, int b) {
  (void)b;
  if (i < cat_items()->n)
    app_open_item(&cat_items()->items[i]);
}
static void hold(int i, int b) {
  (void)b;
  float x, y, w, h;
  if (i >= cat_items()->n)
    return;
  touch_hold_rect(&x, &y, &w, &h);
  phone_peek_open(&cat_items()->items[i], x, y, w, h);
}
static void retry_act(int a, int b) {
  (void)a;
  (void)b;
  cat_retry();
}
static void opt_act(int i, int b) {
  (void)b;
  cat_set_opt(i);
}
static void chips(float y) {
  float cx = PH_M - C.chips.off, c0 = cx;
  static unsigned shown;
  touch_region(0, y - 6, SB_W, PH_TOUCH, &C.chips, NULL); /* (a 32 chip, a 44 target) */
  gfx_clip_push(0, y - 6, SB_W, PH_TOUCH);
  for (int i = 0; i < cat_opts(); i++) {
    const char *t = cat_opt_name(i);
    float w = fminf(text_width(t, PH_TX_SMALL + 1, 700, 0) + 26, 260);
    int on = i == cat_opt(), pr = touch_pressed(NULL, opt_act, i, 0);
    if (cx < SB_W && cx + w > 0) {
      gfx_rrect(cx, y, w, 32, 16, on ? WHITE_A(255) : pr ? WHITE_A(60) : WHITE_A(20));
      text_draw(t, cx + w / 2, y + 16 - text_line_height(PH_TX_SMALL + 1) / 2.0f, PH_TX_SMALL + 1, 700,
                on ? RGB(18, 18, 20) : PH_TXT, 0, w - 20, ALIGN_CENTER);
      hit_act(cx - 4, y - 6, w + 8, PH_TOUCH, opt_act, i, 0);
    }
    if (on && shown != C.gen) { /* a list opened on a choice out of sight: the strip brings it in */
      shown = C.gen;
      if (cx + w + PH_M > SB_W)
        scroller_to(&C.chips, cx + w + PH_M - c0 + PH_M - SB_W);
    }
    cx += w + 8;
  }
  gfx_clip_pop();
  scroller_limits(&C.chips, 0, cx - c0 - 8 + 2 * PH_M - SB_W);
}
static void draw_page(void) {
  const ItemList *l = cat_items();
  float bottom = phone_bottom(), y = phone_top_inset(), W = SB_W - 2 * PH_M; /* (no tabs over this page) */
  gfx_rect(0, 0, SB_W, SB_H, PAGE);
  text_draw(cat_title(), 60, y + PH_TOPBAR / 2 - text_line_height(20) / 2.0f, 20, 800, PH_TXT, -0.3f, SB_W - 76,
            ALIGN_LEFT);
  gfx_circle(PH_M + 18, y + PH_TOPBAR / 2, 18, touch_pressed(NULL, back_act, 0, 0) ? WHITE_A(60) : WHITE_A(20));
  ph_icon_dir("ph_back", PH_M + 6, y + PH_TOPBAR / 2 - 12, 24, PH_TXT);
  hit_act(0, y, 64, PH_TOPBAR, back_act, 0, 0);
  y += PH_TOPBAR + 4;
  if (cat_opts()) {
    chips(y);
    y += PH_TOUCH;
  }
  touch_region(0, y, SB_W, bottom - y, NULL, &C.page);
  gfx_clip_push(0, y, SB_W, bottom - y);
  int cols = (int)((W + 8) / 126), last = -1;
  if (cols < 3)
    cols = 3;
  float gap = 8, cw = (W - (cols - 1) * gap) / cols, ch = cw * 1.5f, rowH = ch + 34, gy = y + 4 - C.page.off;
  if (cat_loading()) {
    phone_pending();
    for (int i = 0; i < cols * 6; i++)
      gfx_rrect(PH_M + i % cols * (cw + gap), gy + i / cols * rowH, cw, ch, PH_R, PH_SURF);
  }
  for (int i = 0; i < l->n; i++) {
    float x = PH_M + i % cols * (cw + gap), yy = gy + i / cols * rowH;
    if (yy + rowH < y || yy > bottom)
      continue;
    last = i;
    phone_press_scale(touch_pressed(NULL, tap, i, 0), x, yy, cw, ch);
    phone_poster(&l->items[i], x, yy, cw, ch);
    gfx_scale_pop();
    text_draw(phone_name(&l->items[i]), x, yy + ch + 6, PH_TX_SMALL, 600, PH_TXT2, 0, cw, ALIGN_LEFT);
    hit_add_hold(x, yy, cw, ch + 24, NULL, tap, hold, i, 0);
  }
  if (last >= 0 || cat_no_answer())
    cat_need(last < 0 ? 0 : last);
  if (cat_no_answer()) {
    text_draw(T("The addon did not answer"), SB_W / 2, y + 40, PH_TX_BODY, 600, PH_TXT2, 0, W, ALIGN_CENTER);
    float bw = phone_button_w(T("Try again"));
    if (bw < 140)
      bw = 140;
    phone_button(T("Try again"), NULL, SB_W / 2 - bw / 2, y + 80, bw, 44, 1, retry_act, 0, 0);
  } else if (!l->n && !cat_loading())
    text_draw(T("Nothing found."), SB_W / 2, y + 40, PH_TX_BODY, 600, PH_TXT2, 0, W, ALIGN_CENTER);
  gfx_clip_pop();
  scroller_limits(&C.page, 0, ((l->n + cols - 1) / cols) * rowH + 12 - (bottom - y));
}
static void draw(void) {
  int m = ph_mirror_begin();
  draw_page();
  ph_mirror_end(m);
}
Screen phoneCat = { enter, NULL, key, tick, draw, NULL, NULL, NULL, NULL };
