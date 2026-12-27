#include "screens/livepage.h"
#include "screens/board.h"
#include "screens/confirmcard.h"
#include "screens/livelist.h"
#include "screens/player.h"
#include "core/a11y.h"
#include "core/app.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/iptv.h"
#include "core/iptv_lists.h"
#include "core/json.h"
#include "core/keys.h"
#include "core/livetv.h"
#include "core/reltime.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define X0 48.0f
#define FULL_W (SB_W - 96)
#define HEAD_Y 124.0f
#define LOGO_W 420.0f
#define LOGO_H 118.0f
#define COVER 330.0f
#define BTN_H 76.0f /* detail.c's round buttons */
#define GAP 28.0f
#define PG_W 589.0f /* an episode's card's width */
#define PG_R 18.0f
#define NPG 48 /* the next day's shows */
#define RED RGB(0xe5, 0x48, 0x4d)
enum { Z_GUIDE = 1, Z_MORE };

static struct {
  char id[64], type[16];
  double at;
  int zone, pg, mo; /* the focus: which row, and its place in each */
  LiveShow s[NPG];
  char desc[NPG][240];
  int n;
  unsigned stamp;
  int row, col, rn; /* the category it is in (-1: not loaded), and its place there */
  int firstG, firstM; /* the first card of each row in view */
  Tween up, offG, offM, in;
  float guideY, moreY, endY; /* where they stand, before the page has moved up */
  float ox, oy;
} P = { .row = -1 };

void livepage_open(const char *id) {
  P.at = app_now();
  P.stamp = 0;
  if (app_motion_reduced())
    tween_set(&P.in, 1);
  else {
    tween_set(&P.in, 0);
    tween_to(&P.in, 1, 0.4f, EASE_CSS_EASEOUT);
  }
  if (!strcmp(P.id, id))
    return;
  snprintf(P.id, sizeof P.id, "%s", id);
  P.zone = P.pg = P.mo = P.n = P.rn = P.firstG = P.firstM = 0;
  P.row = -1;
  tween_set(&P.up, 0);
  tween_set(&P.offG, 0);
  tween_set(&P.offM, 0);
}
/* what the guide, or the addon, says of a show */
static void desc_of(const Item *it, const LiveShow *s, char *out, size_t cap) {
  *out = 0;
  if (iptv_is_id(it->id)) {
    iptv_channel_desc(it->id, s->start, out, cap);
    return;
  }
  const cJSON *v;
  cJSON_ArrayForEach(v, js_arr(sb_meta_cached(it->type, it->id), "videos")) {
    time_t a;
    if (sb_parse_release(js_str(v, "startTime", ""), &a) && a == s->start) {
      snprintf(out, cap, "%s", js_str(v, "overview", js_str(v, "description", "")));
      return;
    }
  }
}
/* the day's shows, made again when the minute, the guide or the details change; the focus stays on its show */
static void shows_make(const Item *it, time_t now) {
  unsigned st = ((unsigned)(now / 60) * 2654435761u ^ iptv_generation() * 31 ^ sb_meta_version()) | 1;
  if (st == P.stamp)
    return;
  P.stamp = st;
  time_t was = P.pg < P.n ? P.s[P.pg].start : 0;
  P.n = live_fill_shows(it, now, P.s, NPG);
  P.pg = 0;
  for (int i = 0; i < P.n; i++) {
    desc_of(it, &P.s[i], P.desc[i], sizeof P.desc[i]);
    if (was && P.s[i].start == was)
      P.pg = i;
  }
}
static void more_make(const Item *it) {
  LiveRow r;
  static double next;
  if (P.row >= 0 && board_live_row(P.row, &r) && P.col < r.n && !strcmp(r.items[P.col].id, it->id)) {
    P.rn = r.n - 1; /* (still there) */
    return;
  }
  if (P.row < 0 && app_now() < next)
    return;
  next = app_now() + 0.5;
  P.rn = 0;
  if (!board_live_find(it->id, &P.row, &P.col) || !board_live_row(P.row, &r))
    P.row = -1;
  else
    P.rn = r.n - 1;
  if (P.mo >= P.rn)
    P.mo = P.rn > 0 ? P.rn - 1 : 0;
}
/* the others of its category, those after it first */
static const Item *more_item(int i) {
  LiveRow r;
  if (P.row < 0 || i < 0 || i >= P.rn || !board_live_row(P.row, &r) || r.n < 2)
    return NULL;
  return &r.items[(P.col + 1 + i) % r.n];
}
const Item *livepage_focused(void) {
  return P.zone == Z_MORE ? more_item(P.mo) : NULL;
}
int livepage_origin(float *x, float *y) {
  if (!P.zone)
    return 0;
  *x = P.ox;
  *y = P.oy;
  return 1;
}
int livepage_in(void) {
  return P.zone != 0;
}
int livepage_enter(void) {
  P.zone = P.n ? Z_GUIDE : P.rn > 0 ? Z_MORE : 0;
  return P.zone != 0;
}
int livepage_key(int k) {
  int *at = P.zone == Z_GUIDE ? &P.pg : &P.mo, n = P.zone == Z_GUIDE ? P.n : P.rn;
  if (k == K_LEFT || k == K_RIGHT) {
    int to = *at + (k == K_RIGHT ? 1 : -1);
    if (to < 0 || to >= n)
      return 1;
    *at = to;
  } else if (k == K_UP || k == K_BACK) {
    P.zone = k == K_UP && P.zone == Z_MORE && P.n ? Z_GUIDE : 0;
    return P.zone ? 1 : -1;
  } else if (k == K_DOWN) {
    if (P.zone == Z_GUIDE && P.rn > 0)
      P.zone = Z_MORE;
  } else if (k == K_OK && P.zone == Z_GUIDE && P.pg < P.n) { /* what is on now plays; a later one says what it is */
    const LiveShow *s = &P.s[P.pg];
    if (s->start <= time(NULL))
      player_choose_best(P.type, P.id, P.id);
    else if (P.desc[P.pg][0])
      info_show(s->title, P.desc[P.pg], T("Close"));
  } else if (k == K_OK) {
    const Item *it = more_item(P.mo);
    if (it)
      livelist_open(it);
  } else
    return 0;
  return 1;
}
/* the first card in view for the focus, a line of vis: it stays one away from either edge (a pointer's hover moves
   nothing) */
static void slide(int *first, Tween *off, int at, int n, int vis, float step, int on) {
  if (on && !app_ptr_hold()) {
    if (at - 1 < *first)
      *first = at - 1;
    if (at + 1 > *first + vis - 1)
      *first = at + 2 - vis;
  }
  if (*first > n - vis)
    *first = n - vis;
  if (*first < 0)
    *first = 0;
  if (app_motion_reduced())
    tween_set(off, *first * step);
  else if (off->to != *first * step)
    tween_to(off, *first * step, 0.24f, EASE_ROW);
}
static int guide_cols(void) {
  int n = (int)((FULL_W + GAP) / (PG_W + GAP) + 0.5f);
  return n < 1 ? 1 : n;
}
static float guide_w(void) {
  int n = guide_cols();
  return (FULL_W - (n - 1) * GAP) / n;
}
static float guide_h(void) {
  return 24 + text_line_height(22) + 14 + 14 + 2 * text_line_height(28) + 8 + 2 * text_line_height(22) + 12 +
         text_line_height(20) + 22;
}
void livepage_tick(const Item *it, int inside, float dt) {
  time_t now = time(NULL);
  if (strcmp(P.id, it->id))
    livepage_open(it->id);
  snprintf(P.type, sizeof P.type, "%s", it->type);
  shows_make(it, now);
  more_make(it);
  if (!inside)
    P.zone = 0;
  else if (P.zone == Z_GUIDE && !P.n)
    P.zone = P.rn > 0 ? Z_MORE : 0;
  int cols;
  float cw, ch;
  live_card_size(&cw, &ch, &cols);
  slide(&P.firstG, &P.offG, P.pg, P.n, guide_cols(), guide_w() + GAP, P.zone == Z_GUIDE);
  slide(&P.firstM, &P.offM, P.mo, P.rn, cols, cw + 24, P.zone == Z_MORE);
  if (P.rn > 0 && P.row >= 0) /* (the row's next page as its end comes near) */
    board_live_seen(P.row, P.col + 1, (P.col + 1 + P.firstM + cols) % (P.rn + 1));
  if (!app_scroll_hold()) {
    float low = P.zone == Z_MORE ? P.endY : P.zone == Z_GUIDE ? P.moreY - 30 : 0, to = low + 44 - SB_H;
    to = to < 0 ? 0 : to;
    if (app_motion_reduced())
      tween_set(&P.up, to);
    else if (P.up.to != to)
      tween_to(&P.up, to, 0.3f, EASE_OUT);
  }
  tween_tick(&P.up, dt);
  tween_tick(&P.offG, dt);
  tween_tick(&P.offM, dt);
  tween_tick(&P.in, dt);
}
int livepage_desc_cut(const char *desc) {
  return *desc && text_wrap_count(desc, FULL_W * 0.56f, 4, 26, 400, 0) > 3;
}
static void guide_focus(int i, int b) {
  (void)b;
  topnav_leave();
  P.zone = Z_GUIDE;
  P.pg = i;
  detail_below();
}
static void more_focus(int i, int b) {
  (void)b;
  topnav_leave();
  P.zone = Z_MORE;
  P.mo = i;
  detail_below();
}
/* a show: when, what, and what the guide says of it */
static void show_card(int i, float x, float y, float w, float h, int on, time_t now) {
  const LiveShow *s = &P.s[i];
  int live = s->start <= now, next = !live && (i == 0 || P.s[i - 1].start <= now);
  float tx = x + 26, tw = w - 52, ty = y + 24, lh = text_line_height(22), th = lh + 14;
  gfx_rrect_v(x, y, w, h, PG_R, live ? RGB(0x32, 0x32, 0x37) : RGB(0x26, 0x26, 0x2a), RGB(0x1b, 0x1b, 0x1e));
  gfx_ring(x, y, w, h, PG_R, 1, WHITE_A(live ? 34 : 18));
  char t0[8], t1[8], line[64];
  struct tm a, b;
  localtime_r(&now, &a);
  localtime_r(&s->start, &b);
  const char *tag = live ? T("On now") : next ? T("Up next") : a.tm_yday != b.tm_yday ? T("Tomorrow") : NULL;
  if (tag) {
    float gw = text_width(tag, 22, 650, 0) + 30;
    gfx_rrect(tx, ty, gw, th, th / 2, live ? RED : WHITE_A(30));
    text_draw(tag, tx + gw / 2, ty + 7, 22, 650, WHITE_A(live ? 255 : 220), 0, 0, ALIGN_CENTER);
    tx += gw + 16;
  }
  live_hhmm(s->start, t0, sizeof t0);
  live_hhmm(s->stop, t1, sizeof t1);
  snprintf(line, sizeof line, "%s \xe2\x80\x93 %s", t0, t1);
  text_draw(line, tx, ty + 7, 22, 600, WHITE_A(205), 0, 0, ALIGN_LEFT);
  tx = x + 26;
  ty += th + 14;
  lh = text_line_height(28);
  int n = text_draw_wrapped(s->title, tx, ty, tw, 2, 28, 650, WHITE_A(250), 0, ALIGN_LEFT, lh);
  ty += (n < 1 ? 1 : n) * lh + 8;
  if (P.desc[i][0])
    text_draw_wrapped(P.desc[i], tx, ty, tw, n > 1 ? 2 : 3, 22, 400, WHITE_A(on ? 190 : 160), 0, ALIGN_LEFT,
                      text_line_height(22));
  char rt[32];
  int left = (int)(((live ? s->stop - now : s->stop - s->start) + 59) / 60);
  sb_fmt_runtime(left < 1 ? 1 : left, rt, sizeof rt);
  float by = y + h - 22 - text_line_height(20);
  if (on)
    live_show_say(s, tag ? tag : "", live ? T1("{t} left", "t", rt) : "", P.desc[i]);
  if (live) {
    const char *l = T1("{t} left", "t", rt);
    float lw = text_width(l, 20, 500, 0);
    live_bar(tx, by + text_line_height(20) / 2 - 3, tw - lw - 18, 6, live_progress(s->start, s->stop, now), WHITE_A(46),
             WHITE_A(240));
    text_draw(l, tx + tw - lw, by, 20, 500, WHITE_A(170), 0, 0, ALIGN_LEFT);
  } else
    text_draw(rt, tx, by, 20, 500, WHITE_A(130), 0, 0, ALIGN_LEFT);
}
/* a line of cards sliding sideways, the focused one last, over its neighbours as it grows */
static void line_draw(int guide, float y, time_t now) {
  int cols = guide_cols(), n = guide ? P.n : P.rn, z = guide ? Z_GUIDE : Z_MORE;
  float w = guide_w(), h = guide_h(), gap = GAP, off = guide ? P.offG.v : P.offM.v, r = guide ? PG_R : CARD_R;
  if (!guide) {
    live_card_size(&w, &h, &cols);
    gap = 24;
  }
  int fi = P.zone == z && !topNav.active ? (guide ? P.pg : P.mo) : -1, i0 = (int)(off / (w + gap));
  for (int pass = 0; pass < 2; pass++)
    for (int i = i0; i <= i0 + cols + 1 && i < n; i++) {
      float x = X0 + i * (w + gap) - off;
      if ((i == fi) != pass || x > SB_W)
        continue;
      const Item *it = guide ? NULL : more_item(i);
      if (!guide && !it)
        continue;
      float ea = x + w > SB_W + 1 ? clampf((SB_W - x) / (w * 0.6f), 0, 1) : 1;
      unsigned long long lk = lift_key(&P, z * 1000 + i);
      float hp = pass && !guide ? app_hold_progress() : 0;
      gfx_opacity_push(ea);
      lift_begin_z(lk, pass, hp, x, y, w, h, r, guide ? 0.03f : 0.06f);
      if (guide)
        show_card(i, x, y, w, h, pass, now);
      else {
        live_card(it, x, y, w, h, pass, now);
        if (pass)
          live_say(it, now);
      }
      if (hp > 0)
        hold_trace_draw(x, y, w, h, r, ease_apply(EASE_IN_OUT, hp));
      else
        lift_ring(lk, x, y, w, h, r);
      lift_end(lk, x, y, w, h, r);
      gfx_opacity_pop();
      hit_add(x, y, w, h, guide ? guide_focus : more_focus, NULL, i, 0);
      if (x < 0 || x + w > SB_W || y - P.up.v + h > SB_H || y - P.up.v < 0)
        hit_peek_last();
      if (pass) {
        P.ox = gfx_mirrored() ? SB_W - x - w / 2 : x + w / 2;
        P.oy = y - P.up.v + h / 2;
      }
    }
}
static void more_title(char *name, size_t ncap, char *from, size_t fcap) {
  LiveRow r;
  const char *f = "";
  *name = *from = 0;
  if (P.row < 0 || !board_live_row(P.row, &r))
    return;
  live_title(T(r.title), name, ncap, &f);
  snprintf(from, fcap, "%s", f);
}
float livepage_draw(const Item *it, const char *desc, int cover, void (*btns)(float lx, int rtl)) {
  time_t now = time(NULL);
  int rtl = app_rtl();
  if (rtl) {
    app_rtl_hold(1);
    gfx_mirror_push(SB_W / 2); /* right to left: the whole page turned, the words and logos as they are */
  }
  float in = P.in.v, up = P.up.v, y = HEAD_Y;
  float top = clampf(1 - up / 90, 0, 1); /* the logo and the picture are gone before they reach the bar */
  char name[96], from[96], group[96], list[96];
  more_title(name, sizeof name, from, sizeof from);
  if (!iptv_channel_facts(it->id, group, sizeof group, list, sizeof list)) {
    snprintf(group, sizeof group, "%s", name);
    snprintf(list, sizeof list, "%s", from);
  }
  LiveLogo l;
  live_logo_get(it, LOGO_W, LOGO_H, &l);
  uint32_t tint = live_logo_tint(&l);
  gfx_offset_push(0, -up);
  live_logo_far(it, &l, tint, SB_W * 0.52f, 110, SB_W * 0.36f, 380, in * clampf(1 - up / 260, 0, 1),
                app_now() - P.at > 0.3);
  gfx_opacity_push(top * in);
  if (cover) {
    LiveLogo c;
    float cx = SB_W - X0 - COVER + 30 * (1 - in), cy = 124;
    live_logo_get(it, COVER - 70, COVER - 90, &c);
    gfx_shadow(cx, cy + 16, COVER, COVER, 18, 46, BLACK_A(150));
    gfx_rrect_v(cx, cy, COVER, COVER, 18, col_mix(RGB(0x24, 0x24, 0x28), tint, 0.8f), RGB(0x17, 0x17, 0x1a));
    gfx_glow_round(cx - 60, cy - 110, COVER + 120, COVER + 60, tint, cx, cy, COVER, COVER, 18);
    gfx_ring(cx, cy, COVER, COVER, 18, 1, WHITE_A(20));
    live_logo_put(&c, it, cx + 35, cy + 45, COVER - 70, COVER - 90, 1);
  }
  gfx_offset_push(0, 14 * (1 - in));
  if (!l.none) {
    live_logo_put(&l, it, X0, y, LOGO_W, LOGO_H, 0);
    y += LOGO_H + 14;
  }
  gfx_opacity_pop();
  gfx_opacity_push(in * clampf(1 - (up - (y - 118)) / 50, 0, 1));
  float w = FULL_W * 0.7f, lh = text_line_height(26);
  text_draw(it->name, X0, y, 60, 800, WHITE_A(255), -1, w, ALIGN_LEFT);
  y += text_line_height(60) + 4;
  gfx_circle(X0 + 7, y + lh / 2, 7, RED);
  float x = X0 + 26 + text_draw(T("Live TV"), X0 + 26, y, 26, 650, WHITE_A(250), 0, 0, ALIGN_LEFT);
  const char *more[2] = { group, list };
  for (int i = 0; i < 2; i++)
    if (*more[i]) {
      gfx_circle(x + 17, y + lh / 2, 3, WHITE_A(110));
      x += 34;
      x += text_draw(more[i], x, y, 26, 500, WHITE_A(190), 0, w * 0.5f, ALIGN_LEFT);
    }
  y += lh;
  if (*desc) {
    y += 16;
    float dl = text_line_height(26) + 3;
    y += dl * text_draw_wrapped(desc, X0, y, FULL_W * 0.56f, 3, 26, 400, WHITE_A(205), 0, ALIGN_LEFT, dl);
  }
  gfx_offset_pop();
  gfx_opacity_pop();
  y += 34;
  float by = y;
  gfx_opacity_push(in);
  gfx_offset_push(0, y);
  btns(X0, 0);
  gfx_offset_pop();
  y += BTN_H + 44;
  P.guideY = y;
  text_draw(T("Programme guide"), X0, y, 32, 650, WHITE_A(240), -0.2f, 0, ALIGN_LEFT);
  y += text_line_height(32) + 16;
  if (P.n) {
    if (P.zone == Z_GUIDE)
      a11y_in(T("Programme guide"));
    line_draw(1, y, now);
    y += guide_h();
  } else {
    text_draw(T("No guide for this channel"), X0, y, 26, 500, WHITE_A(150), 0, FULL_W, ALIGN_LEFT);
    y += text_line_height(26);
  }
  y += 40;
  P.moreY = y;
  if (P.rn > 0) {
    float nw = text_draw(name, X0, y, 32, 650, WHITE_A(240), -0.2f, FULL_W * 0.6f, ALIGN_LEFT);
    if (*from)
      text_draw(from, X0 + nw + 16, y + (text_line_height(32) - text_line_height(22)) * 0.72f, 22, 500, WHITE_A(125), 0,
                FULL_W * 0.35f, ALIGN_LEFT);
    y += text_line_height(32) + 16;
    if (P.zone == Z_MORE)
      a11y_in(name);
    line_draw(0, y, now);
    int cols;
    float cw, ch;
    live_card_size(&cw, &ch, &cols);
    y += ch;
  }
  P.endY = y;
  gfx_opacity_pop();
  gfx_offset_pop();
  if (rtl) {
    gfx_mirror_pop();
    app_rtl_hold(0);
  }
  return by - up;
}
