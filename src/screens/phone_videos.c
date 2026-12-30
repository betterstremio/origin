/* Videos on a phone or a tablet: the addon's catalogues as chips, its own choices under them, then the videos as wide
   cards (one across on a phone, more on a tablet) or the channels as round pictures; and a channel's page. A tap plays
   a video or opens a channel, a long press has the rest, a pull asks again. The data is the TV's (vidfeed.c). */
#include "core/form.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/videos.h"
#include "platform/plat.h"
#include "screens/phone.h"
#include "screens/vidfeed.h"
#include "ui/gfx.h"
#include "ui/icon.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
  Scroller page, cats, opts;
  unsigned gen;
  int pullArmed, last;
  double refreshAt;
  /* where each row of cards begins, for what the list, the width and the language were: a row is as tall as its words
   */
  float *at;
  int rows, cap;
  unsigned rev, lang;
  float w;
} Pg;
static Pg V, H, S; /* the tab, a channel's page, Search among the videos */
static const VidList *found; /* what Search has */
static HitFn foundTap, foundHold;

static const VidList *list(const Pg *p) {
  return p == &S ? found : p == &H ? vc_list() : vf_list();
}
static void again_act(int chan, int b) {
  (void)b;
  if (chan)
    vc_refresh();
  else
    vf_refresh();
}
void phone_videos_top(int scr) {
  if (scr == SCR_VIDS)
    scroller_to(&V.page, 0);
}
static void cat_act(int i, int b) {
  (void)b;
  if (i != vf_cat())
    plat_haptic(HAPTIC_TICK);
  vf_set_cat(i);
  scroller_set(&V.opts, 0);
}
static void opt_act(int i, int b) {
  (void)b;
  if (i != vf_opt())
    plat_haptic(HAPTIC_TICK);
  vf_set_opt(i);
}
static void search_act(int a, int b) {
  (void)a;
  (void)b;
  vf_search();
}
static void back_act(int a, int b) {
  (void)a;
  (void)b;
  app_back();
}
static void lib_act(int a, int b) {
  (void)a;
  (void)b;
  int had = lib_has(vc_channel()->id);
  lib_toggle(vc_channel());
  app_refresh_boards();
  toast(T(had ? "Removed from your Library" : "Added to your Library"), 1800, NULL);
}
static void tap(int i, int chan) {
  const VidList *l = list(chan ? &H : &V);
  if (i < l->items.n)
    app_open_item(&l->items.items[i]);
}
static void hold(int i, int chan) {
  const VidList *l = list(chan ? &H : &V);
  if (i >= l->items.n)
    return;
  const Item *it = vf_held(&l->items.items[i]);
  if (it->ep) { /* a channel's video: its sources, with Mark as watched */
    phone_streams_show(it->type, it->id, it->videoId, it->name, it->epName, -1, 0);
    return;
  }
  float x, y, w, h;
  touch_hold_rect(&x, &y, &w, &h);
  phone_peek_open(it, x, y, w, h);
}

static void page_tick(Pg *p, float dt) {
  const VidList *l = list(p);
  if (p->gen != l->gen) {
    p->gen = l->gen;
    scroller_set(&p->page, 0);
  }
  if (p->page.drag)
    p->pullArmed = p->page.off <= -PH_PULL;
  else if (p->pullArmed) {
    p->pullArmed = 0;
    p->refreshAt = app_now();
    if (p == &H)
      vc_refresh();
    else
      vf_refresh();
  }
  if (p->refreshAt > 0 && app_now() - p->refreshAt > 0.8 && !list(p)->loading && !list(p)->asking)
    p->refreshAt = 0;
  scroller_tick(&p->page, dt);
  scroller_tick(&p->cats, dt);
  scroller_tick(&p->opts, dt);
}

/* a row of chips; returns its height */
static float chips(Scroller *s, int n, int on, const char *(*name)(int), HitFn act, float y) {
  float cx = PH_M - s->off, c0 = cx;
  touch_region(0, y - 6, SB_W, PH_TOUCH, s, NULL); /* (a 32 chip, a 44 target) */
  gfx_clip_push(0, y - 6, SB_W, PH_TOUCH);
  for (int i = 0; i < n; i++) {
    const char *t = name(i);
    float w = text_width(t, PH_TX_SMALL + 1, 700, 0) + 26;
    if (w > 260)
      w = 260;
    int pr = touch_pressed(NULL, act, i, 0);
    gfx_rrect(cx, y, w, 32, 16, i == on ? WHITE_A(255) : pr ? WHITE_A(60) : WHITE_A(20));
    text_draw(t, cx + w / 2, y + 16 - text_line_height(PH_TX_SMALL + 1) / 2.0f, PH_TX_SMALL + 1, 700,
              i == on ? RGB(18, 18, 20) : PH_TXT, 0, w - 20, ALIGN_CENTER);
    hit_act(cx - 4, y - 6, w + 8, PH_TOUCH, act, i, 0);
    cx += w + 8;
  }
  gfx_clip_pop();
  scroller_limits(s, 0, cx - c0 - 8 + 2 * PH_M - SB_W);
  return PH_TOUCH;
}
/* the grid: how many across, how wide a card is and how tall its picture */
typedef struct {
  int cols;
  float w, h, gap;
} Grid;
#define ROW_CH 72.0f /* a channel among videos on a phone: a line of its own */
static Grid grid_of(const VidList *l) {
  Grid g;
  float W = SB_W - 2 * PH_M;
  g.gap = l->channels ? 14 : 16;
  g.cols = (int)((W + g.gap) / (l->channels ? 128 : 300));
  if (g.cols < (l->channels ? 3 : 1))
    g.cols = l->channels ? 3 : 1;
  g.w = (W - (g.cols - 1) * g.gap) / g.cols;
  g.h = l->channels ? g.w : g.w * 9 / 16;
  return g;
}
static float card_height(const Item *it, const Grid *g, int channels) {
  char m[200];
  if (channels)
    return g->h + 42;
  if (it->video == VID_CHANNEL)
    return g->cols == 1 ? ROW_CH + 18 : g->h + 8 + 20 + 18;
  vid_meta(it, !it->ep || it->cw, m, sizeof m);
  return g->h + 8 + 20 * text_wrap_count(vid_title(it), g->w, 2, PH_TX_BODY + 1, 600, 0) + (m[0] ? 20 : 0) + 18;
}
static void rows_measure(Pg *p, const VidList *l, const Grid *g) {
  int rows = (l->items.n + g->cols - 1) / g->cols;
  if (p->at && p->rev == l->rev && p->lang == i18n_gen() && p->w == g->w && p->rows == rows)
    return;
  if (rows + 1 > p->cap) {
    float *a = realloc(p->at, (size_t)(rows + 64) * sizeof *a);
    if (!a) {
      p->rows = 0;
      return;
    }
    p->at = a;
    p->cap = rows + 64;
  }
  p->rev = l->rev;
  p->lang = i18n_gen();
  p->w = g->w;
  p->rows = rows;
  float y = 0;
  for (int r = 0; r < rows; r++) {
    float h = 0;
    p->at[r] = y;
    for (int i = r * g->cols; i < l->items.n && i < (r + 1) * g->cols; i++)
      h = fmaxf(h, card_height(&l->items.items[i], g, l->channels));
    y += h;
  }
  p->at[rows] = y;
}
static void card(const Pg *p, int i, float x, float y, const Grid *g) {
  const VidList *l = list(p);
  const Item *it = &l->items.items[i];
  char u[512], m[200];
  float pct, w = g->w, h = g->h;
  HitFn press = p == &S ? foundTap : tap, held = p == &S ? foundHold : hold;
  int seen = vid_state(l, i, &pct), pr = touch_pressed(NULL, press, i, p == &H);
  sb_poster_of(it, u, sizeof u);
  if (it->video == VID_CHANNEL && !l->channels && g->cols == 1) {
    phone_press_scale(pr, x, y, w, ROW_CH);
    phone_art(u, x, y, ROW_CH, ROW_CH, ROW_CH / 2);
    float tx = x + ROW_CH + 14, tw = w - ROW_CH - 14 - 28;
    text_draw(it->name, tx, y + ROW_CH / 2 - 21, PH_TX_ROW, 700, PH_TXT, 0, tw, ALIGN_LEFT);
    text_draw(T("Channel"), tx, y + ROW_CH / 2 + 3, PH_TX_SMALL + 1, 500, PH_TXT2, 0, tw, ALIGN_LEFT);
    icon_draw_rot("ph_back", x + w - 22, y + ROW_CH / 2 - 10, 20, PH_TXT2, gfx_mirrored() ? 0 : 180); /* (onwards) */
    gfx_scale_pop();
    hit_add_hold(x, y, w, ROW_CH, NULL, press, held, i, p == &H);
    return;
  }
  phone_press_scale(pr, x, y, w, h);
  if (it->video == VID_CHANNEL) {
    float d = l->channels ? w : h, cx = x + w / 2;
    phone_art(u, cx - d / 2, y, d, d, d / 2);
    gfx_scale_pop();
    text_draw(it->name, cx, y + h + 8, l->channels ? PH_TX_SMALL + 1 : PH_TX_BODY + 1, 600, PH_TXT, 0, w, ALIGN_CENTER);
    hit_add_hold(x, y, w, h + 28, NULL, press, held, i, p == &H);
    return;
  }
  phone_art(u, x, y, w, h, 12);
  if (seen)
    gfx_rrect(x, y, w, h, 12, BLACK_A(110));
  if (pct > 0.005f) {
    gfx_rrect(x + 10, y + h - 9, w - 20, 3, 1.5f, WHITE_A(80));
    gfx_rrect(x + 10, y + h - 9, (w - 20) * pct, 3, 1.5f, WHITE_A(235));
  }
  vid_length(it, m, sizeof m);
  if (m[0]) { /* how long it is, over the picture's lower corner (above the bar of what was watched) */
    float bw = text_width(m, PH_TX_SMALL, 700, 0) + 12, by = y + h - 8 - 21 - (pct > 0.005f ? 8 : 0);
    gfx_rrect(x + w - 8 - bw, by, bw, 21, 6, BLACK_A(190));
    text_draw(m, x + w - 8 - bw / 2, by + 10.5f - text_line_height(PH_TX_SMALL) / 2.0f, PH_TX_SMALL, 700, WHITE_A(240),
              0, bw, ALIGN_CENTER);
  }
  if (seen) {
    gfx_circle(x + w - 20, y + 20, 11, RGBA(0, 0, 0, 160));
    icon_draw("check", x + w - 28, y + 12, 16, WHITE_A(240));
  }
  gfx_scale_pop();
  vid_meta(it, !it->ep || it->cw, m, sizeof m);
  int n = text_draw_wrapped(vid_title(it), x, y + h + 8, w, 2, PH_TX_BODY + 1, 600, PH_TXT, 0, ALIGN_LEFT, 20);
  text_draw(m, x, y + h + 8 + n * 20 + 2, PH_TX_SMALL + 1, 500, PH_TXT2, 0, w, ALIGN_LEFT);
  hit_add_hold(x, y, w, h + 8 + n * 20 + (m[0] ? 20 : 0), NULL, press, held, i, p == &H);
}
/* the places of cards still to come */
static float waiting(const VidList *l, const Grid *g, float y, float bottom, int rows) {
  float row = g->h + (l->channels ? 42 : 66);
  for (int r = 0; r < rows; r++, y += row)
    for (int c = 0; c < g->cols && y < bottom; c++) {
      float x = PH_M + c * (g->w + g->gap);
      if (l->channels) {
        ph_circle(x + g->w / 2, y + g->h / 2, g->w / 2);
        ph_text(x + g->w * 0.2f, y + g->h + 8, g->w * 0.6f, 1, PH_TX_SMALL + 1, 20, ALIGN_LEFT);
      } else {
        ph_box(x, y, g->w, g->h, 12);
        ph_text(x, y + g->h + 8, g->w, 2, PH_TX_BODY + 1, 20, ALIGN_LEFT);
      }
    }
  return y;
}
/* the cards from y down, clipped at top; the page's end */
static float grid(Pg *p, float y, float top, float bottom) {
  const VidList *l = list(p);
  Grid g = grid_of(l);
  p->last = 0;
  if (l->loading) {
    phone_pending();
    return fminf(waiting(l, &g, y, bottom, 8), bottom - 12); /* (nothing to scroll to yet) */
  }
  rows_measure(p, l, &g);
  if (!p->rows)
    return y;
  for (int r = 0; r < p->rows; r++) {
    float yy = y + p->at[r];
    if (yy > bottom)
      break;
    for (int c = 0; c < g.cols && r * g.cols + c < l->items.n; c++) {
      p->last = r * g.cols + c;
      if (y + p->at[r + 1] > top)
        card(p, p->last, PH_M + c * (g.w + g.gap), yy, &g);
    }
  }
  y += p->at[p->rows];
  return l->more ? waiting(l, &g, y, bottom, 1) : y; /* the next page's, after the last ones */
}
float phone_videos_found(const VidList *l, float y, float top, float bottom, HitFn press, HitFn held) {
  found = l;
  foundTap = press;
  foundHold = held;
  return grid(&S, y, top, bottom);
}
/* nothing to show: why, and a way to ask again when the addon failed */
static void empty(const Pg *p, float y, float bottom) {
  const VidList *l = list(p);
  int none = p == &V && !vf_cats();
  float cx = SB_W / 2;
  y = fmaxf(y + 24, y + (bottom - y) / 2 - 100);
  gfx_circle(cx, y + 32, 32, WHITE_A(16));
  icon_draw(none ? "ph_search" : "ph_videos", cx - 15, y + 17, 30, PH_TXT2);
  y += 80;
  y += 22 * text_draw_wrapped(T(l->failed ? "The addon did not answer"
                                : none    ? "Search to find videos and channels"
                                          : "Nothing here yet"),
                              cx, y, SB_W - 4 * PH_M, 3, PH_TX_ROW, 600, PH_TXT2, 0, ALIGN_CENTER, 22) +
       16;
  if (l->failed) {
    float w = phone_button_w(T("Try again"));
    phone_button(T("Try again"), "refresh", cx - w / 2, y, w, 44, 0, again_act, p == &H, 0);
  }
}
static void pull(const Pg *p, float top) {
  float pulled = p->page.drag ? -p->page.off / PH_PULL : 0;
  if (p->refreshAt > 0 || pulled > 0.05f)
    phone_pull_draw(top + 10 + 30 * (p->refreshAt > 0 || pulled > 1 ? 1 : pulled), p->refreshAt > 0 ? 1 : pulled,
                    p->refreshAt > 0);
}

/* ---- the tab ---- */
static void v_enter(const void *q) {
  (void)q;
  vf_enter();
}
static void v_tick(float dt) {
  vf_tick(V.last);
  page_tick(&V, dt);
}
static void v_page(void) {
  float bottom = phone_bottom(), top = phone_content_top();
  gfx_rect(0, 0, SB_W, SB_H, PAGE);
  text_draw(T("Videos"), PH_M, top + PH_TOPBAR / 2 - text_line_height(22) / 2.0f, 22, 800, PH_TXT, -0.4f, SB_W / 2,
            ALIGN_LEFT);
  if (sb_video_search_available()) {
    float x = SB_W - PH_M - 36, cy = top + PH_TOPBAR / 2;
    int pr = touch_pressed(NULL, search_act, 0, 0);
    gfx_circle(x + 18, cy, 18, pr ? WHITE_A(60) : WHITE_A(20));
    icon_draw("ph_search", x + 7, cy - 11, 22, PH_TXT);
    hit_act(x - 6, top + 6, 48, 44, search_act, 0, 0);
  }
  float y = top + PH_TOPBAR + 6;
  if (vf_cats() > 1)
    y += chips(&V.cats, vf_cats(), vf_cat(), vf_cat_name, cat_act, y);
  if (vf_opts())
    y += chips(&V.opts, vf_opts(), vf_opt(), vf_opt_name, opt_act, y);
  touch_region(0, y, SB_W, bottom - y, NULL, &V.page);
  gfx_clip_push(0, y, SB_W, bottom - y);
  float end = grid(&V, y + 6 - V.page.off, y, bottom);
  if (!vf_list()->loading && !vf_list()->items.n)
    empty(&V, y, bottom);
  gfx_clip_pop();
  scroller_limits(&V.page, 0, end + V.page.off + 12 - bottom);
  pull(&V, y);
}
static void v_draw(void) {
  int m = ph_mirror_begin();
  v_page();
  ph_mirror_end(m);
}
static int key(int k) {
  (void)k;
  return 0;
}
Screen phoneVideos = { v_enter, NULL, key, v_tick, v_draw, NULL, NULL, NULL, NULL };

/* ---- a channel's page ---- */
static void c_enter(const void *q) {
  vc_open(q);
}
static void c_tick(float dt) {
  vc_tick();
  page_tick(&H, dt);
}
static void c_page(void) {
  float bottom = phone_bottom(), top = phone_content_top(), bar = top + PH_TOPBAR;
  const Item *it = vc_channel();
  gfx_rect(0, 0, SB_W, SB_H, PAGE);
  touch_region(0, bar, SB_W, bottom - bar, NULL, &H.page);
  gfx_clip_push(0, bar, SB_W, bottom - bar);
  float y = bar + 8 - H.page.off, d = 76, tx = PH_M + d + 16, W = SB_W - tx - PH_M;
  char u[512];
  sb_poster_of(it, u, sizeof u);
  phone_art(u, PH_M, y, d, d, d / 2);
  int nl = text_wrap_count(it->name, W, 2, 21, 800, -0.3f);
  float ny = y + d / 2 - (nl * 26 + 20) / 2;
  text_draw_wrapped(it->name, tx, ny, W, 2, 21, 800, PH_TXT, -0.3f, ALIGN_LEFT, 26);
  text_draw(vc_count(), tx, ny + nl * 26 + 2, PH_TX_SMALL + 1, 600, PH_TXT2, 0, W, ALIGN_LEFT);
  y += d + 14;
  if (it->description[0])
    y += 20 * text_draw_wrapped(it->description, PH_M, y, SB_W - 2 * PH_M, 3, PH_TX_BODY, 400, PH_TXT2, 0, ALIGN_LEFT,
                                20) +
         12;
  int in = lib_has(it->id);
  phone_button(T(in ? "Remove from Library" : "Add to Library"), in ? "check" : "plus", PH_M, y,
               fminf(SB_W - 2 * PH_M, 420), 44, 0, lib_act, 0, 0);
  y += 44 + 20;
  float end = grid(&H, y, bar, bottom);
  if (!vc_list()->loading && !vc_list()->items.n)
    empty(&H, y - 20, bottom);
  gfx_clip_pop();
  scroller_limits(&H.page, 0, end + H.page.off + 12 - bottom);
  pull(&H, bar);
  int pr = touch_pressed(NULL, back_act, 0, 0);
  gfx_circle(PH_M + 18, top + PH_TOPBAR / 2, 18, pr ? WHITE_A(60) : WHITE_A(20));
  ph_icon_dir("ph_back", PH_M + 6, top + PH_TOPBAR / 2 - 12, 24, PH_TXT);
  hit_act(0, top, 64, PH_TOPBAR, back_act, 0, 0);
  if (H.page.off > d) /* the name in the bar once it has scrolled away */
    text_draw(it->name, 60, top + PH_TOPBAR / 2 - text_line_height(18) / 2.0f, 18, 700, PH_TXT, 0, SB_W - 76,
              ALIGN_LEFT);
}
static void c_draw(void) {
  int m = ph_mirror_begin();
  c_page();
  ph_mirror_end(m);
}
Screen phoneChannel = { c_enter, NULL, key, c_tick, c_draw, NULL, NULL, NULL, NULL };
