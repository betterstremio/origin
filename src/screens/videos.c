/* Videos on a TV or a desktop: the tab (the addon's catalogues as chips, its own choices under them, then the videos
   as wide cards or the channels as round pictures) and a channel's page (its picture, name and videos, newest first).
   A press plays a video or opens a channel; holding it has the rest. The data: screens/vidfeed.c. */
#include "core/hit.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/videos.h"
#include "screens/cwmenu.h"
#include "screens/vidfeed.h"
#include "ui/gfx.h"
#include "ui/icon.h"
#include "ui/img.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MX 62.0f /* the grid's side margin */
#define GAP 28.0f
#define TOP 124.0f
#define CHIP_H 56.0f
#define V_COLS 4
#define V_W ((SB_W - 2 * MX - (V_COLS - 1) * GAP) / V_COLS)
#define V_H (V_W * 9 / 16)
#define T_PX 25 /* a card's title, two lines */
#define T_LH 32.0f
#define V_META 36.0f /* the line under it */
#define V_ROW (V_H + 14 + 2 * T_LH + V_META + 28)
#define C_COLS 6 /* channels: round, six across */
#define C_W ((SB_W - 2 * MX - (C_COLS - 1) * GAP) / C_COLS)
#define C_D 224.0f
#define C_ROW (C_D + 18 + 34 + 40)
#define HEAD_H 236.0f /* a channel's own part, over its videos */

enum { Z_CATS, Z_OPTS, Z_GRID }; /* on a channel's page the first is its button */
typedef struct {
  int zone, chip, opt, idx;
  unsigned gen, rev;
  int onIdx;
  char on[144]; /* the entry at onIdx: the focus stays on it when the list is put in another order */
  int own; /* the first chip was Continue Watching */
  Tween y, cx, ox; /* the page's scroll; the two rows of chips slid along */
  Timer1 fade;
  Nudge nudge;
} Page;
static Page V, H; /* the tab's, a channel's */
static int chan(const Page *p) {
  return p == &H;
}
static const VidList *list(const Page *p) {
  return chan(p) ? vc_list() : vf_list();
}
static int cols(const Page *p) {
  return list(p)->channels ? C_COLS : V_COLS;
}
static int search_chip(void) { /* first of the chips: Search, among the videos */
  return sb_video_search_available();
}
static int chips_n(void) {
  return vf_cats() + search_chip();
}
static float row_h(const Page *p) {
  return list(p)->channels ? C_ROW : V_ROW - (list(p)->bare ? V_META : 0);
}
static float grid_top(const Page *p) { /* the first row's place on the page */
  return chan(p) ? HEAD_H : 12;
}
static float clip_top(const Page *p) {
  return chan(p) ? TOP - 10 : TOP + CHIP_H + 20 + (vf_opts() ? CHIP_H + 12 : 0);
}
/* where a card's picture is, before the scroll */
static void cell(const Page *p, int i, float *x, float *y, float *w, float *h) {
  int n = cols(p);
  float cw = list(p)->channels ? C_W : V_W;
  *x = MX + (i % n) * (cw + GAP);
  *y = grid_top(p) + (i / n) * row_h(p);
  *w = list(p)->channels ? C_D : V_W;
  *h = list(p)->channels ? C_D : V_H;
  *x += (cw - *w) / 2;
  if (app_rtl())
    *x = SB_W - *x - *w;
}

/* ---- keys ---- */
static int retry_there(const Page *p) { /* the addon did not answer: Try again stands in the grid's place */
  return list(p)->failed && !list(p)->items.n;
}
static int zone_ok(const Page *p, int z) {
  return z == Z_GRID   ? list(p)->items.n > 0 || retry_there(p)
         : chan(p)     ? z == Z_CATS
         : z == Z_CATS ? chips_n() > 0
                       : vf_opts() > 0;
}
static void zone_go(Page *p, int dir, int k) {
  int z = p->zone + dir;
  while (z >= Z_CATS && z <= Z_GRID && !zone_ok(p, z))
    z += dir;
  if (z < Z_CATS)
    topnav_focus();
  else if (z > Z_GRID)
    nudge_start(&p->nudge, k);
  else {
    p->zone = z;
    if (z == Z_CATS && !chan(p))
      p->chip = vf_cats() ? vf_cat() + search_chip() : 0;
    if (z == Z_OPTS)
      p->opt = vf_opt();
  }
}
static void library_toggle(void) {
  const Item *it = vc_channel();
  int in = lib_has(it->id);
  lib_toggle(it);
  cwmenu_fx_lib(!in, it);
  app_refresh_boards();
}
static void again(Page *p) { /* asked for anew */
  if (chan(p))
    vc_refresh();
  else
    vf_refresh();
}
static int press(Page *p) {
  if (p->zone == Z_CATS) {
    if (chan(p))
      library_toggle();
    else if (search_chip() && !p->chip)
      vf_search();
    else if (p->chip - search_chip() == vf_cat()) /* the one shown: what is new in it */
      again(p);
    else
      vf_set_cat(p->chip - search_chip());
  } else if (p->zone == Z_OPTS) {
    if (p->opt == vf_opt())
      again(p);
    else
      vf_set_opt(p->opt);
  } else if (retry_there(p))
    again(p);
  else if (p->idx < list(p)->items.n)
    app_open_item(&list(p)->items.items[p->idx]);
  return 1;
}
static int page_key(Page *p, int k) {
  int n = list(p)->items.n;
  if (k == K_BACK) {
    if (p->zone == Z_GRID && p->idx >= cols(p)) { /* from deep in the list: its top first */
      p->idx = 0;
      return 1;
    }
    return 0;
  }
  if (k == K_OK)
    return press(p);
  if (p->zone != Z_GRID) {
    int *at = p->zone == Z_CATS ? &p->chip : &p->opt, last = p->zone == Z_OPTS ? vf_opts() - 1
                                                             : chan(p)         ? 0
                                                                               : chips_n() - 1;
    if (k == K_UP || k == K_DOWN)
      zone_go(p, k == K_DOWN ? 1 : -1, k);
    else if (k == K_RIGHT && *at < last)
      ++*at;
    else if (k == K_LEFT && *at > 0)
      --*at;
    else
      nudge_start(&p->nudge, k);
    return 1;
  }
  int c = cols(p), was = p->idx;
  if (k == K_RIGHT && p->idx + 1 < n)
    p->idx++;
  else if (k == K_LEFT && p->idx > 0)
    p->idx--;
  else if (k == K_DOWN)
    p->idx = p->idx + c < n ? p->idx + c : p->idx / c < (n - 1) / c ? n - 1 : p->idx;
  else if (k == K_UP) {
    if (p->idx < c) {
      zone_go(p, -1, k);
      return 1;
    }
    p->idx -= c;
  }
  if (p->idx == was)
    nudge_start(&p->nudge, k);
  return 1;
}
static const Item *page_focused(const Page *p) {
  return p->zone == Z_GRID && p->idx < list(p)->items.n ? &list(p)->items.items[p->idx] : NULL;
}

/* ---- time ---- */
static void entry_key(const Item *it, char *out, size_t cap) {
  snprintf(out, cap, "%s %s", it->id, it->ep && !it->cw ? it->videoId : "");
}
static void page_tick(Page *p, float dt) {
  const VidList *l = list(p);
  if (!chan(p) && p->own != vf_own()) { /* a chip more or less before the others: the focus stays on its own */
    if (p->zone == Z_CATS && p->chip >= search_chip()) {
      p->chip += vf_own() - p->own;
      p->chip = p->chip < search_chip() ? search_chip() : p->chip;
    }
    p->own = vf_own();
  }
  if (p->gen != l->gen) { /* the list started over */
    p->gen = l->gen;
    p->idx = 0;
    tween_set(&p->y, 0);
    p->fade.on = 0;
  } else if (p->rev != l->rev && p->idx == p->onIdx)
    for (int i = 0; i < l->items.n; i++) {
      char k[sizeof p->on];
      entry_key(&l->items.items[i], k, sizeof k);
      if (!strcmp(k, p->on)) {
        p->idx = i;
        break;
      }
    }
  p->rev = l->rev;
  if (l->loading || !l->items.n)
    timer_start(&p->fade, 0.3f); /* (it runs from the first cards) */
  if (p->idx >= l->items.n && l->items.n) /* (one of Continue Watching was finished or taken off) */
    p->idx = l->items.n - 1;
  p->onIdx = p->idx;
  p->on[0] = 0;
  if (p->idx < l->items.n)
    entry_key(&l->items.items[p->idx], p->on, sizeof p->on);
  if (!zone_ok(p, p->zone) && !topNav.active && !l->loading)
    p->zone = zone_ok(p, Z_GRID) ? Z_GRID : Z_CATS;
  timer_tick(&p->fade, dt);
  tween_tick(&p->y, dt);
  tween_tick(&p->cx, dt);
  tween_tick(&p->ox, dt);
  nudge_tick(&p->nudge, dt);
  float y = 0;
  if (p->zone == Z_GRID && p->idx / cols(p) > 0)
    y = grid_top(p) + (p->idx / cols(p)) * row_h(p) - (chan(p) ? 40 : 12);
  float end =
      grid_top(p) + ((l->items.n + cols(p) - 1) / cols(p) + (l->more != 0)) * row_h(p) + 20 - (SB_H - clip_top(p));
  if (y > end)
    y = end > 0 ? end : 0;
  if (!app_scroll_hold())
    tween_to(&p->y, y, 0.3f, EASE_OUT);
}
static int last_seen(const Page *p) {
  return (int)((p->y.v + SB_H) / row_h(p) + 1) * cols(p);
}

/* ---- drawing ---- */
static void grid_focus(int i, int b) {
  Page *p = b ? &H : &V;
  topnav_leave();
  p->zone = Z_GRID;
  p->idx = i;
}
static void chip_focus(int i, int z) {
  topnav_leave();
  if (z == 2) {
    H.zone = Z_CATS;
    return;
  }
  V.zone = z;
  *(z ? &V.opt : &V.chip) = i;
}
void vid_card(const VidList *l, int i, unsigned long long lk, float x, float y, float w, float h, int f, float hp) {
  const Item *it = &l->items.items[i];
  float pct;
  int rtl = app_rtl(), round = it->video == VID_CHANNEL, seen = vid_state(l, i, &pct);
  float cx = x + w / 2, r = round ? C_D / 2 : CARD_R, px = x, pw = w, ph = h, py = y;
  if (round && w > h) { /* a channel among videos: its circle in the card's place */
    pw = ph = h - 8;
    px = cx - pw / 2;
    py = y + 4;
    r = pw / 2;
  }
  lift_begin(lk, f, f ? hp : 0, px, py, pw, ph, r);
  char u[512];
  sb_poster_of(it, u, sizeof u);
  GLuint t = u[0] ? img_get_shaped(u, (int)pw, (int)ph, r, 1) : 0;
  if (!t && (!u[0] || img_shaped_failed(u, (int)pw, (int)ph, r, 1)))
    ph_surface(px, py, pw, ph, r);
  else
    ph_picture(t, px, py, pw, ph, r, WHITE_A(seen ? 150 : 255));
  if (pct > 0.005f) {
    float bw = pw - 28, fw = bw * pct;
    gfx_rrect_v(px, py + ph - 44, pw, 44, r, BLACK_A(0), BLACK_A(170));
    gfx_rrect(px + 14, py + ph - 19, bw, 6, 3, WHITE_A(61));
    gfx_rrect(rtl ? px + 14 + bw - fw : px + 14, py + ph - 19, fw, 6, 3, WHITE_A(235));
  }
  char m[200];
  vid_length(it, m, sizeof m);
  if (m[0] && !round) { /* how long it is, over the picture's lower corner (above the bar of what was watched) */
    float bw = text_width(m, 21, 700, 0) + 20, bx = rtl ? px + 10 : px + pw - 10 - bw;
    float by = py + ph - 10 - 32 - (pct > 0.005f ? 20 : 0);
    gfx_rrect(bx, by, bw, 32, 8, BLACK_A(190));
    text_draw(m, bx + bw / 2, by + 16 - text_line_height(21) / 2.0f, 21, 700, WHITE_A(240), 0, bw, ALIGN_CENTER);
  }
  if (seen) {
    float bx = rtl ? px + 12 : px + pw - 12 - 42;
    gfx_circle(bx + 21, py + 12 + 21, 21, ACC | 0xff000000u);
    icon_draw("check", bx + 9, py + 12 + 9, 24, ACC_FG);
  }
  if (f && hp > 0)
    hold_trace_draw(px, py, pw, ph, r, ease_apply(EASE_IN_OUT, hp));
  lift_end(lk, px, py, pw, ph, r);
  uint32_t c = f ? WHITE_A(255) : WHITE_A(217);
  if (round) {
    text_draw(it->name, cx, y + h + 18, 26, 600, c, 0, w > h ? w : C_W, ALIGN_CENTER);
    return;
  }
  vid_meta(it, !it->ep || it->cw, m, sizeof m);
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float tx = rtl ? x + w - 2 : x + 2, ty = y + h + 14;
  int n = text_draw_wrapped(vid_title(it), tx, ty, w - 4, 2, T_PX, 600, c, 0, al, T_LH);
  text_draw(m, tx, ty + (n < 2 ? 1 : 2) * T_LH + 6, 22, 500, WHITE_A(150), 0, w - 4, al);
}
static void card(const Page *p, int i, int f, float hp) {
  float x, y, w, h;
  cell(p, i, &x, &y, &w, &h);
  hit_add(x, y, w, h, grid_focus, NULL, i, chan(p));
  vid_card(list(p), i, lift_key(p, i), x, y, w, h, f, hp);
}
/* a row of chips: `on` is chosen, `f` focused (-1 none); slid along so that the focused one shows whole */
static void chips(int z, int n, int on, int f, float y, Tween *sl) {
  int rtl = app_rtl(), s = z == Z_CATS ? search_chip() : 0;
  float x = MX, want = sl->to, at[2] = { 0, 0 };
  gfx_clip_push(0, y - 10, SB_W, CHIP_H + 20);
  for (int i = 0; i < n; i++) {
    int glass = s && !i;
    const char *t = glass ? "" : z ? vf_opt_name(i) : vf_cat_name(i - s);
    float w = glass ? CHIP_H + 16 : text_width(t, 26, 600, 0) + 52, dx = x - sl->v + (i == f ? nudge_x(&V.nudge) : 0);
    int sel = i - s == on && !glass;
    if (w > 560)
      w = 560;
    if (i == f)
      at[0] = x, at[1] = w;
    if (rtl)
      dx = SB_W - dx - w;
    if (dx < SB_W && dx + w > 0) {
      gfx_rrect(dx, y, w, CHIP_H, CHIP_H / 2, i == f ? WHITE_A(235) : sel ? WHITE_A(64) : WHITE_A(20));
      if (glass)
        icon_draw("ph_search", dx + w / 2 - 15, y + CHIP_H / 2 - 15, 30, i == f ? RGB(20, 20, 20) : WHITE_A(217));
      else
        text_draw(t, dx + w / 2, y + CHIP_H / 2 - text_line_height(26) / 2.0f, 26, 600,
                  i == f ? RGB(20, 20, 20) : WHITE_A(sel ? 255 : 200), 0, w - 40, ALIGN_CENTER);
      hit_add(dx, y, w, CHIP_H, chip_focus, NULL, i, z);
      if (dx < 0 || dx + w > SB_W)
        hit_peek_last();
    }
    x += w + 12;
  }
  gfx_clip_pop();
  if (f >= 0 && !app_scroll_hold()) {
    if (at[0] - want < MX)
      want = at[0] - MX;
    if (at[0] + at[1] - want > SB_W - MX)
      want = at[0] + at[1] - SB_W + MX;
    tween_to(sl, want, 0.25f, EASE_OUT);
  }
}
static void head(const Page *p, int act) { /* a channel's own part */
  const Item *it = vc_channel();
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT, f = act && p->zone == Z_CATS;
  float D = 176, x = rtl ? SB_W - MX - D : MX, tx = rtl ? x - 36 : x + D + 36;
  char u[512];
  sb_poster_of(it, u, sizeof u);
  GLuint t = u[0] ? img_get_shaped(u, (int)D, (int)D, D / 2, 1) : 0;
  if (!t && (!u[0] || img_shaped_failed(u, (int)D, (int)D, D / 2, 1)))
    ph_surface(x, 12, D, D, D / 2);
  else
    ph_picture(t, x, 12, D, D, D / 2, WHITE_A(255));
  const char *lb = T(lib_has(it->id) ? "Remove from Library" : "Add to Library");
  float bw = text_width(lb, 26, 600, 0) + 100, W = SB_W - 2 * MX - D - 36 - bw - 48;
  text_draw(it->name, tx, 10, 46, 800, WHITE_A(255), -0.6f, W, al);
  text_draw(vc_count(), tx, 74, 25, 600, WHITE_A(179), 0, W, al);
  text_draw_wrapped(it->description, tx, 112, W, 2, 24, 400, WHITE_A(160), 0, al, 33);
  float bx = rtl ? MX : SB_W - MX - bw, by = 12 + D / 2 - 32;
  gfx_rrect(bx, by, bw, 64, 32, f ? WHITE_A(235) : WHITE_A(34));
  uint32_t c = f ? RGB(20, 20, 20) : WHITE_A(230);
  icon_draw(lib_has(it->id) ? "check" : "plus", rtl ? bx + bw - 28 - 28 : bx + 28, by + 18, 28, c);
  text_draw(lb, rtl ? bx + bw - 70 : bx + 70, by + 32 - text_line_height(26) / 2.0f, 26, 600, c, 0, bw - 90, al);
  hit_add(bx, by, bw, 64, chip_focus, NULL, 0, 2);
}
/* the cards' places from the a-th to before the z-th, while what goes there comes */
static void waiting_draw(const Page *p, int a, int z) {
  int rtl = app_rtl(), round = list(p)->channels;
  for (int i = a; i < z; i++) {
    float x, y, w, h;
    cell(p, i, &x, &y, &w, &h);
    if (y - p->y.v > SB_H)
      return;
    if (round) {
      ph_circle(x + w / 2, y + h / 2, w / 2);
      ph_text(x + w / 2 - 70, y + h + 18, 140, 1, 26, 34, ALIGN_CENTER);
    } else {
      ph_box(x, y, w, h, CARD_R);
      ph_text(rtl ? x + w - 2 : x + 2, y + h + 14, w - 4, 2, T_PX, T_LH, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    }
  }
}
static void retry_focus(int i, int b) {
  (void)i;
  topnav_leave();
  (b ? &H : &V)->zone = Z_GRID;
}
/* nothing to show: why, in the middle of the page, and a way to ask again when the addon failed */
static void empty_draw(const Page *p, int act) {
  const VidList *l = list(p);
  int none = !chan(p) && !vf_cats();
  float room = SB_H - clip_top(p) - grid_top(p), y = grid_top(p) + room / 2 - 150, cx = SB_W / 2;
  gfx_circle(cx, y + 56, 56, WHITE_A(16));
  icon_draw(none ? "ph_search" : "ph_videos", cx - 27, y + 29, 54, WHITE_A(170));
  text_draw(T(l->failed ? "The addon did not answer"
              : none    ? "Search to find videos and channels"
                        : "Nothing here yet"),
            cx, y + 140, 32, 600, WHITE_A(217), 0, SB_W - 2 * MX, ALIGN_CENTER);
  if (!l->failed)
    return;
  const char *t = T("Try again");
  int f = act && p->zone == Z_GRID;
  float w = text_width(t, 26, 600, 0) + 100, x = cx - w / 2;
  uint32_t c = f ? RGB(20, 20, 20) : WHITE_A(230);
  y += 206;
  gfx_rrect(x, y, w, 64, 32, f ? WHITE_A(235) : WHITE_A(34));
  icon_draw("refresh", app_rtl() ? x + w - 56 : x + 28, y + 18, 28, c);
  text_draw(t, app_rtl() ? x + w - 70 : x + 70, y + 32 - text_line_height(26) / 2.0f, 26, 600, c, 0, w - 90,
            app_rtl() ? ALIGN_RIGHT : ALIGN_LEFT);
  hit_add(x, y, w, 64, retry_focus, NULL, 0, chan(p));
}
static void page_draw(Page *p) {
  const VidList *l = list(p);
  int act = !topNav.active;
  if (!chan(p)) {
    chips(Z_CATS, chips_n(), vf_cat(), act && p->zone == Z_CATS ? p->chip : -1, TOP, &p->cx);
    if (vf_opts())
      chips(Z_OPTS, vf_opts(), vf_opt(), act && p->zone == Z_OPTS ? p->opt : -1, TOP + CHIP_H + 12, &p->ox);
  }
  float top = clip_top(p), y0 = top - p->y.v;
  gfx_clip_push(0, top - 8, SB_W, SB_H - top + 8);
  gfx_offset_push(p->zone == Z_GRID ? nudge_x(&p->nudge) : 0, y0 + (p->zone == Z_GRID ? nudge_y(&p->nudge) : 0));
  if (chan(p) && p->y.v < HEAD_H)
    head(p, act);
  if (l->loading)
    waiting_draw(p, 0, 3 * cols(p));
  else if (!l->items.n)
    empty_draw(p, act);
  else {
    int fi = act && p->zone == Z_GRID ? p->idx : -1, c = cols(p);
    int a = (int)((p->y.v - grid_top(p)) / row_h(p)) * c, z = a + ((int)(SB_H / row_h(p)) + 3) * c;
    a = a < 0 ? 0 : a;
    z = z > l->items.n ? l->items.n : z;
    if (l->more) /* the next page's, after the last ones */
      waiting_draw(p, l->items.n > a ? l->items.n : a, (l->items.n / c + 2) * c);
    gfx_opacity_push(p->fade.on ? 1 - powf(1 - timer_x(&p->fade), 2) : 1);
    for (int i = a; i < z; i++)
      if (i != fi)
        card(p, i, 0, 0);
    if (fi >= a && fi < z)
      card(p, fi, 1, app_hold_progress()); /* last: over its neighbours as it grows */
    gfx_opacity_pop();
  }
  gfx_offset_pop();
  gfx_clip_pop();
}
static int page_origin(const Page *p, float *ox, float *oy) {
  float x, y, w, h;
  if (topNav.active || p->zone != Z_GRID || p->idx >= list(p)->items.n)
    return 0;
  cell(p, p->idx, &x, &y, &w, &h);
  *ox = x + w / 2;
  *oy = clip_top(p) - p->y.v + y + h / 2;
  return 1;
}

/* ---- the tab ---- */
static void v_enter(const void *q) {
  (void)q;
  bg_set(NULL, 0, NULL); /* (not the backdrop of the title one came from) */
  vf_enter();
}
static int v_key(int k) {
  return page_key(&V, k);
}
static void v_tick(float dt) {
  vf_tick(last_seen(&V));
  page_tick(&V, dt);
}
static void v_draw(void) {
  page_draw(&V);
}
static const Item *v_focused(void) {
  return page_focused(&V);
}
static int v_origin(float *x, float *y) {
  return page_origin(&V, x, y);
}
void videos_from_bar(void) {
  if (SCR == SCR_CHAN) {
    H.zone = Z_CATS;
    return;
  }
  V.zone = Z_CATS;
  V.own = vf_own();
  V.chip = vf_cats() ? vf_cat() + search_chip() : 0;
  if (!chips_n())
    V.zone = Z_GRID;
}
Screen videosScreen = { v_enter, NULL, v_key, v_tick, v_draw, v_focused, NULL, NULL, v_origin };

/* ---- a channel's page ---- */
static void c_enter(const void *q) {
  bg_set(NULL, 0, NULL);
  vc_open(q);
  if (q) {
    H.zone = Z_GRID;
    H.idx = 0;
    tween_set(&H.y, 0);
  }
}
static int c_key(int k) {
  return page_key(&H, k);
}
static void c_tick(float dt) {
  vc_tick();
  page_tick(&H, dt);
}
static void c_draw(void) {
  page_draw(&H);
}
static const Item *c_focused(void) {
  return page_focused(&H);
}
static int c_origin(float *x, float *y) {
  return page_origin(&H, x, y);
}
Screen channelScreen = { c_enter, NULL, c_key, c_tick, c_draw, c_focused, NULL, NULL, c_origin };
