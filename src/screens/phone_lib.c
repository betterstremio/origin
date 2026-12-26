/* The Library on a phone: chips for its categories (All, Movies, Series, In progress, Watched, Not watched, each with
   its count) and the order (a tap moves to the next one), then the titles as a grid of posters with their progress.
   A tap resumes or opens a title, a long press opens its card. The data is the TV Library's (lib.c). */
#include "screens/phone.h"
#include "screens/lib.h"
#include "core/form.h"
#include "platform/plat.h"
#include "core/downloads.h"
#include "core/i18n.h"
#include "core/hit.h"
#include "core/keys.h"
#include "core/stremio.h"
#include "core/videos.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static struct {
  Scroller page, chips;
  int pullArmed; /* pulled past PH_PULL: letting go pulls the library from the account */
  double refreshAt;
  int downloads;
  int chip; /* the category last brought into view */
} B;
static void downloads_act(int a, int b) {
  (void)a;
  (void)b;
  B.downloads = !B.downloads;
  if (B.downloads)
    phone_downloads_enter();
}
static void chip_act(int f, int b) {
  (void)b;
  if (f != lib_ph_filter())
    plat_haptic(HAPTIC_TICK);
  lib_ph_set_filter(f);
  scroller_set(&B.page, 0);
}
static void sort_act(int a, int b) {
  (void)a;
  (void)b;
  lib_ph_next_sort();
  scroller_set(&B.page, 0);
}
static void tap(int i, int b) {
  (void)b;
  const Item *it = lib_ph_item(i);
  if (it)
    app_open_item(it);
}
static void hold(int i, int b) {
  (void)b;
  const Item *it = lib_ph_item(i);
  if (!it)
    return;
  float x, y, w, h;
  touch_hold_rect(&x, &y, &w, &h);
  phone_peek_open(it, x, y, w, h);
}
static void enter(const void *p) {
  (void)p;
  lib_ph_enter();
}
static void tick(float dt) {
  if (B.downloads) {
    phone_downloads_tick(dt);
    return;
  }
  lib_ph_refresh();
  if (B.page.drag)
    B.pullArmed = B.page.off <= -PH_PULL;
  else if (B.pullArmed) {
    B.pullArmed = 0;
    B.refreshAt = app_now();
    sb_sync_soon(1); /* (what changed elsewhere comes in as it lands; the badge turns a moment for the asking) */
  }
  if (B.refreshAt > 0 && app_now() - B.refreshAt > 1)
    B.refreshAt = 0;
  scroller_tick(&B.page, dt);
  scroller_tick(&B.chips, dt);
}
static void draw_page(void) {
  float bottom = phone_bottom();
  float top = phone_content_top();
  gfx_rect(0, 0, SB_W, SB_H, PAGE);
  float heading = top + PH_TOPBAR / 2 - text_line_height(22) / 2.0f;
  if (B.downloads) {
    float width = SB_W - 2 * PH_M;
    if (width > 720)
      width = 720;
    float x = (SB_W - width) / 2;
    text_draw(T("Downloads"), x, heading, 22, 800, PH_TXT, -0.4f, width / 2, ALIGN_LEFT);
    const char *label = T("My List");
    float w = text_width(label, PH_TX_BODY, 700, 0) + 32;
    phone_button(label, NULL, x + width - w, top + 6, w, 44, 0, downloads_act, 0, 0);
    phone_downloads_draw(x, width, top + PH_TOPBAR, bottom);
    return;
  }
  text_draw(T("My List"), PH_M, heading, 22, 800, PH_TXT, -0.4f, SB_W / 2, ALIGN_LEFT);
  int downloadToolbar = downloads_enabled() && phone_is_tablet();
  {
    const char *sl = lib_ph_sort_label();
    float w = text_width(sl, PH_TX_SMALL + 1, 600, 0) + 40, x = SB_W - PH_M - w;
    int pr = touch_pressed(NULL, sort_act, 0, 0);
    gfx_rrect(x, top + PH_TOPBAR / 2 - 16, w, 32, 16, pr ? WHITE_A(60) : WHITE_A(20));
    icon_draw("lib_sort", x + 8, top + PH_TOPBAR / 2 - 9, 18, PH_TXT2);
    text_draw(sl, x + 30, top + PH_TOPBAR / 2 - text_line_height(PH_TX_SMALL + 1) / 2.0f, PH_TX_SMALL + 1, 600, PH_TXT, 0,
              w - 34, ALIGN_LEFT);
    hit_act(x, top + PH_TOPBAR / 2 - 22, w, 44, sort_act, 0, 0);
    if (downloadToolbar) {
      const char *label = T("Downloads");
      float dw = text_width(label, PH_TX_BODY, 700, 0) + 32;
      phone_button(label, NULL, x - dw - 8, top + 6, dw, 44, 0, downloads_act, 0, 0);
    }
  }
  float y = top + PH_TOPBAR + 2;
  if (downloads_enabled() && !downloadToolbar) {
    phone_button(T("Downloads"), NULL, PH_M, y, SB_W - 2 * PH_M, 44, 0, downloads_act, 0, 0);
    y += 53;
  }
  /* the categories */
  {
    const char *lb[9];
    int cnt[9], n = lib_ph_filters(lb, cnt, 9), cur = lib_ph_filter();
    float cx = PH_M - B.chips.off, c0 = cx, onX = 0, onW = 0;
    touch_region(0, y - 4, SB_W, PH_TOUCH, &B.chips, NULL); /* (a 32 chip, a 44 target: the clip trims it) */
    gfx_clip_push(0, y - 4, SB_W, PH_TOUCH);
    for (int i = 0; i < n; i++) {
      char t[64];
      snprintf(t, sizeof t, "%s  %d", lb[i], cnt[i]);
      float w = text_width(t, PH_TX_SMALL + 1, 700, 0) + 26;
      int on = i == cur, pr = touch_pressed(NULL, chip_act, i, 0);
      gfx_rrect(cx, y, w, 32, 16, on ? WHITE_A(255) : pr ? WHITE_A(60) : WHITE_A(20));
      text_draw(t, cx + w / 2, y + 16 - text_line_height(PH_TX_SMALL + 1) / 2.0f, PH_TX_SMALL + 1, 700,
                on ? RGB(18, 18, 20) : PH_TXT, 0, 0, ALIGN_CENTER);
      hit_act(cx - 4, y - 4, w + 8, PH_TOUCH, chip_act, i, 0);
      if (on)
        onX = cx - c0, onW = w;
      cx += w + 8;
    }
    gfx_clip_pop();
    scroller_limits(&B.chips, 0, cx - c0 - 8 + 2 * PH_M - SB_W);
    if (cur != B.chip) { /* the page can open on one past the edge */
      B.chip = cur;
      float to = B.chips.off;
      if (onX + onW + 2 * PH_M - SB_W > to)
        to = onX + onW + 2 * PH_M - SB_W;
      if (onX < to)
        to = onX;
      scroller_to(&B.chips, to);
    }
    y += 46;
  }
  /* the titles */
  float grid_top = y;
  touch_region(0, grid_top, SB_W, bottom - grid_top, NULL, &B.page);
  gfx_clip_push(0, grid_top, SB_W, bottom - grid_top);
  int cols = (int)((SB_W - 2 * PH_M + 8) / 126);
  if (cols < 3)
    cols = 3;
  int channels = lib_ph_channels(), videos = lib_ph_videos();
  if (videos) { /* wide pictures: two across on a phone */
    cols = (int)((SB_W - 2 * PH_M + 8) / 220);
    if (cols < 2)
      cols = 2;
  }
  float gap = 8, cw = (SB_W - 2 * PH_M - (cols - 1) * gap) / cols;
  float ch = videos ? cw * 9 / 16 : channels ? cw : cw * 1.5f, rowH = ch + (videos ? 54 : 34);
  int n = lib_ph_count();
  float gy = grid_top + 2 - B.page.off;
  for (int i = 0; i < n; i++) {
    int r = i / cols, c = i % cols;
    float x = PH_M + c * (cw + gap), yy = gy + r * rowH;
    if (yy + rowH < grid_top || yy > bottom)
      continue;
    const Item *it = lib_ph_item(i);
    if (!it)
      continue;
    int pr = touch_pressed(NULL, tap, i, 0);
    /* a video keeps its picture's own shape, its channel is round: among posters both would lose their sides */
    int face = it->video == VID_CHANNEL;
    float ph = it->video == VID_VIDEO ? cw * 9 / 16 : face ? fminf(cw, ch) : ch;
    phone_press_scale(pr, x, yy, cw, ph);
    if (face) {
      char u[512];
      sb_poster_of(it, u, sizeof u);
      phone_art(u, x + (cw - ph) / 2, yy, ph, ph, ph / 2);
    } else
      phone_poster(it, x, yy, cw, ph);
    CwInfo ci;
    if (!face && lib_cw_info(it, &ci) && ci.pct > 0.01f) {
      gfx_rrect(x + 6, yy + ph - 8, cw - 12, 3, 1.5f, WHITE_A(80));
      gfx_rrect(x + 6, yy + ph - 8, (cw - 12) * (ci.pct > 1 ? 1 : ci.pct), 3, 1.5f, ACC | 0xff000000u);
    }
    gfx_scale_pop();
    if (it->video) /* (its name says what it is: two lines) */
      text_draw_wrapped(phone_name(it), face ? x + cw / 2 : x, yy + ph + 6, cw, 2, PH_TX_SMALL, 600, PH_TXT2, 0,
                        face ? ALIGN_CENTER : ALIGN_LEFT, 18);
    else
      text_draw(phone_name(it), x, yy + ch + 6, PH_TX_SMALL, 600, PH_TXT2, 0, cw, ALIGN_LEFT);
    hit_add_hold(x, yy, cw, ch + 24, NULL, tap, hold, i, 0);
  }
  float end = gy + ((n + cols - 1) / cols) * rowH;
  if (!n)
    text_draw(T("Nothing here yet"), SB_W / 2, grid_top + 40, PH_TX_BODY, 600, PH_TXT2, 0, SB_W - 32, ALIGN_CENTER);
  gfx_clip_pop();
  scroller_limits(&B.page, 0, end + B.page.off - grid_top + 24 - (bottom - grid_top));
  float pulled = B.page.drag ? -B.page.off / PH_PULL : 0;
  if (B.refreshAt > 0 || pulled > 0.05f)
    phone_pull_draw(grid_top + 10 + 30 * (B.refreshAt > 0 || pulled > 1 ? 1 : pulled), B.refreshAt > 0 ? 1 : pulled,
                    B.refreshAt > 0);
}
static int key(int k) {
  if (k == K_BACK && B.downloads) {
    B.downloads = 0;
    return 1;
  }
  return 0;
}
static void draw(void) {
  int m = ph_mirror_begin();
  draw_page();
  ph_mirror_end(m);
}
Screen phoneLib = { enter, NULL, key, tick, draw, NULL, NULL, NULL, NULL };
