#include "screens/artpick.h"
#include "screens/phone.h"
#include "screens/sheet.h"
#include "core/a11y.h"
#include "core/app.h"
#include "core/form.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/keys.h"
#include "core/ownart.h"
#include "core/tmdb.h"
#include "ui/gfx.h"
#include "ui/icon.h"
#include "ui/img.h"
#include "ui/sound.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PICS 60 /* of each kind: TMDB has hundreds for some titles, the best first */
enum { ASKING, HERE, FAILED };
static struct {
  int open, state;
  Item it;
  char orig[ART_KINDS][512]; /* the title's own pictures: the first cell of each tab */
  OwnPic pic[ART_KINDS][PICS];
  int n[ART_KINDS];
  int tab, zone, idx; /* zone 0: the tabs, 1: the grid; idx 0: the title's own */
  int follow; /* the grid goes to the focus (not when the pointer only passed over it) */
  Tween k, y;
  Scroller list;
  Nudge nudge;
  unsigned gen, req;
} A;
static const char *const TAB[ART_KINDS] = { "Poster", "Background", "Logo" };

int artpick_can(const char *type, const char *id) {
  if (!ownart_can(type, id))
    return 0;
  int has = tmdb_has_key();
  for (int k = 0; k < ART_KINDS && !has; k++) /* (the key was taken out: the way back to the title's own stays) */
    has = ownart_path(id, k) != NULL;
  return has;
}
static int cells(void) {
  return 1 + A.n[A.tab];
}
static int chosen(void) {
  const char *p = ownart_path(A.it.id, A.tab);
  for (int i = 0; p && i < A.n[A.tab]; i++)
    if (!strcmp(A.pic[A.tab][i].path, p))
      return i + 1;
  return 0;
}

/* ---- the pictures ---- */
static void failed(void) {
  A.state = FAILED;
}
static void on_images(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((unsigned)(uintptr_t)ud != A.gen)
    return;
  A.req = 0;
  cJSON *j = status == 200 && body ? cJSON_Parse((const char *)body) : NULL;
  if (!j) {
    failed();
    return;
  }
  for (int k = 0; k < ART_KINDS; k++) {
    OwnPic *l = A.pic[k];
    const char *p = ownart_path(A.it.id, k);
    int n = ownart_parse(j, k, i18n_lang(), l, PICS), at = 0;
    while (p && at < n && strcmp(l[at].path, p))
      at++;
    if (p && at == n) { /* the one in use is not among them any more: it leads them */
      n = n < PICS ? n + 1 : PICS;
      memmove(l + 1, l, (size_t)(n - 1) * sizeof *l);
      memset(l, 0, sizeof *l);
      snprintf(l->path, sizeof l->path, "%s", p);
    }
    A.n[k] = n;
  }
  cJSON_Delete(j);
  A.state = HERE;
  A.idx = chosen();
  A.follow = 1;
}
static void ask_images(TmdbTitleRef t) {
  char p[64];
  snprintf(p, sizeof p, "/%s/%d/images", t.kind, t.id);
  A.req = t.id ? tmdb_request(p, on_images, (void *)(uintptr_t)A.gen) : 0;
  if (!A.req)
    failed();
}
static void on_find(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((unsigned)(uintptr_t)ud != A.gen)
    return;
  A.req = 0;
  cJSON *j = status == 200 && body ? cJSON_Parse((const char *)body) : NULL;
  if (!j) {
    failed();
    return;
  }
  TmdbTitleRef t = tmdb_find_result(j, A.it.type);
  cJSON_Delete(j);
  if (t.id)
    ask_images(t);
  else
    A.state = HERE; /* (TMDB does not know the title: it has none) */
}
static void ask(void) {
  A.state = ASKING;
  for (int k = 0; k < ART_KINDS; k++) { /* the one in use is there at once, and also when TMDB does not answer */
    const char *p = ownart_path(A.it.id, k);
    memset(&A.pic[k][0], 0, sizeof A.pic[k][0]);
    snprintf(A.pic[k][0].path, sizeof A.pic[k][0].path, "%s", p ? p : "");
    A.n[k] = p != NULL;
  }
  if (!strncmp(A.it.id, "tmdb:", 5)) {
    ask_images((TmdbTitleRef){ !strcmp(A.it.type, "series") ? "tv" : "movie", atoi(A.it.id + 5) });
    return;
  }
  char p[96];
  snprintf(p, sizeof p, "/find/%s?external_source=imdb_id", A.it.id);
  A.req = tmdb_request(p, on_find, (void *)(uintptr_t)A.gen);
  if (!A.req)
    failed();
}
/* what the title has without a choice: the translated poster and logo where there are, as its page draws them */
static void originals(void) {
  ownart_hold(1);
  const TmdbLoc *L = tmdb_loc(A.it.type, A.it.id, 1);
  if (L && L->poster[0])
    snprintf(A.orig[ART_POSTER], sizeof A.orig[ART_POSTER], "%s", L->poster);
  else
    sb_poster_of(&A.it, A.orig[ART_POSTER], sizeof A.orig[ART_POSTER]);
  sb_bg_card(&A.it, A.orig[ART_BG], sizeof A.orig[ART_BG]);
  A.orig[ART_LOGO][0] = 0;
  if (L && L->logo[0])
    snprintf(A.orig[ART_LOGO], sizeof A.orig[ART_LOGO], "%s", L->logo);
  else if (!L || !L->noLogo)
    sb_logo_of(&A.it, A.orig[ART_LOGO], sizeof A.orig[ART_LOGO]);
  ownart_hold(0);
}

/* ---- where things are: a panel over the page's lower part; on a phone a sheet, in dp ---- */
typedef struct {
  float x, y, w, h; /* the panel */
  float pad, gap, r, cap; /* cap: the words under a picture */
  float ty, th; /* the tabs */
  float vy, vh, m; /* the grid's window; m: room in it above the first row, for a focused picture to grow */
  int cols, tx, cw, ch;
} Lay;
static Lay lay(void) {
  Lay l;
  int touch = form_touch();
  if (touch) {
    l.w = SB_W > 640 ? 640 : SB_W;
    l.h = fminf(SB_H * 0.66f, SB_H - phone_top_inset() - 24);
    l.x = (SB_W - l.w) / 2;
    l.pad = PH_M;
    l.gap = 10;
    l.r = PH_R;
    l.cap = 22;
    l.th = 36;
    l.tx = PH_TX_SMALL + 1;
    l.m = 6;
  } else {
    l.x = 32;
    l.w = SB_W - 64;
    l.h = fminf(620, SB_H * 0.6f);
    l.pad = 40;
    l.gap = 24;
    l.r = CARD_R;
    l.cap = 44;
    l.th = 56;
    l.tx = 24;
    l.m = 18;
  }
  l.y = SB_H - l.h - (touch ? 0 : 32);
  l.ty = l.y + (touch ? 60 : 28);
  l.vy = l.ty + l.th + (touch ? 8 : 6);
  l.vh = l.y + l.h - l.vy;
  float in = l.w - 2 * l.pad, want = A.tab == ART_POSTER ? (touch ? 104 : 200) : (touch ? 160 : 330);
  l.cols = (int)((in + l.gap) / (want + l.gap));
  if (l.cols < 2)
    l.cols = 2;
  l.cw = (int)((in - (l.cols - 1) * l.gap) / l.cols);
  l.ch = A.tab == ART_POSTER ? l.cw * 3 / 2 : A.tab == ART_BG ? l.cw * 9 / 16 : l.cw / 2;
  return l;
}
static float row_h(const Lay *l) {
  return l->ch + l->cap + l->gap / 2;
}
static float tab_w(const Lay *l, int k) {
  return text_width(T(TAB[k]), l->tx, 700, 0) + (form_touch() ? 28 : 52);
}

/* ---- what the viewer does ---- */
static void shut(void) {
  if (!A.open)
    return;
  A.open = 0;
  A.gen++;
  if (A.req)
    net_cancel(A.req);
  A.req = 0;
  tween_to(&A.k, 0, 0.2f, EASE_CSS_EASEIN);
  app_overlay = NULL;
}
static void tab_to(int k) {
  if (A.tab == k)
    return;
  A.tab = k;
  A.idx = chosen();
  A.follow = 1;
  tween_set(&A.y, 0);
  scroller_set(&A.list, 0);
}
static void choose(int i) {
  if (i < 0 || i >= cells() || i == chosen())
    return;
  if (!ownart_set(A.it.id, A.tab, i ? A.pic[A.tab][i - 1].path : NULL)) {
    toast(T("Could not save the artwork"), 2600, NULL);
    return;
  }
  sound_play(SND_TOGGLE);
}
static int key(int k) {
  int zone = A.zone, idx = A.idx, tab = A.tab, n = cells(), cols = lay().cols;
  if (k == K_BACK) {
    shut();
    return 1;
  }
  A.follow = 1;
  if (k == K_OK) {
    if (A.zone)
      choose(A.idx);
    else
      A.zone = 1;
    return 1;
  }
  if (!A.zone) {
    if (k == K_RIGHT && A.tab + 1 < ART_KINDS)
      tab_to(A.tab + 1);
    else if (k == K_LEFT && A.tab > 0)
      tab_to(A.tab - 1);
    else if (k == K_DOWN)
      A.zone = 1;
  } else if (k == K_RIGHT)
    A.idx = A.idx + 1 < n ? A.idx + 1 : A.idx;
  else if (k == K_LEFT)
    A.idx = A.idx > 0 ? A.idx - 1 : 0;
  else if (k == K_DOWN)
    A.idx = A.idx + cols < n ? A.idx + cols : A.idx / cols < (n - 1) / cols ? n - 1 : A.idx;
  else if (k == K_UP) {
    if (A.idx >= cols)
      A.idx -= cols;
    else
      A.zone = 0;
  }
  if (zone == A.zone && idx == A.idx && tab == A.tab)
    nudge_start(&A.nudge, k);
  return 1;
}
static void close_act(int a, int b) {
  (void)a;
  (void)b;
  shut();
}
static void tab_focus(int k, int b) {
  (void)k;
  (void)b; /* (pointing at a tab changes nothing: a click does) */
}
static void tab_act(int k, int b) {
  (void)b;
  A.zone = 0;
  tab_to(k);
}
static void pic_focus(int i, int b) {
  (void)b;
  A.zone = 1;
  if (A.idx != i) {
    A.idx = i;
    A.follow = !app_ptr_hold();
  }
}
static void pic_act(int i, int b) {
  (void)b;
  A.zone = 1;
  A.idx = i;
  choose(i);
}

static void tick(float dt) {
  tween_tick(&A.k, dt > 0.034f ? 0.034f : dt);
  if (!A.open)
    return;
  nudge_tick(&A.nudge, dt);
  tween_tick(&A.y, dt);
  scroller_tick(&A.list, dt);
  if (form_touch() || !A.follow)
    return;
  Lay l = lay();
  float top = (A.idx / l.cols) * row_h(&l), low = top + 2 * l.m + l.ch + l.cap - l.vh, y = A.y.to;
  if (y > top)
    y = top;
  if (y < low)
    y = low;
  if (y != A.y.to)
    tween_to(&A.y, y, 0.26f, EASE_OUT);
}

/* ---- drawing ---- */
static void draw_logo(const char *url, float x, float y, const Lay *l) {
  gfx_rrect(x, y, l->cw, l->ch, l->r, WHITE_A(20));
  float asp = 0, bw = l->cw * 0.8f, bh = l->ch * 0.66f;
  GLuint t = *url ? img_get_sized(url, (int)bw, (int)bh, &asp) : 0;
  if (t && asp > 0) {
    float w = fminf(bw, bh * asp), h = w / asp;
    gfx_image(t, x + (l->cw - w) / 2, y + (l->ch - h) / 2, w, h, 0, WHITE_A(255), 0, 0, 1, 1);
  } else if (!*url ||
             img_shaped_failed(url, (int)bw, (int)bh, 0, -1)) /* no logo of its own: its name, as the page draws it */
    text_draw(A.it.name, x + l->cw / 2.0f, y + l->ch / 2.0f - text_line_height(l->tx) / 2.0f, l->tx, 700, WHITE_A(200),
              0, bw, ALIGN_CENTER);
}
static void draw_cell(int i, int now, float x, float y, const Lay *l) {
  int touch = form_touch(), f = !touch && A.zone && i == A.idx;
  const OwnPic *p = i ? &A.pic[A.tab][i - 1] : NULL;
  /* the sizes: near to the cell's on every screen */
  static const char *const SIZE[ART_KINDS] = { "w342", "w780", "w300" };
  char u[512];
  if (p)
    ownart_address(p->path, SIZE[A.tab], u, sizeof u);
  else
    snprintf(u, sizeof u, "%s", A.orig[A.tab]);
  unsigned long long lk = lift_key(&A, A.tab * 100 + i);
  if (!touch)
    lift_begin(lk, f, 0, x, y, l->cw, l->ch, l->r);
  if (A.tab == ART_LOGO)
    draw_logo(u, x, y, l);
  else {
    GLuint t = *u ? img_get_shaped(u, l->cw, l->ch, l->r, 1) : 0;
    if (!t && (!*u || img_shaped_failed(u, l->cw, l->ch, l->r, 1)))
      ph_surface(x, y, l->cw, l->ch, l->r);
    else
      ph_picture(t, x, y, l->cw, l->ch, l->r, WHITE_A(255));
  }
  if (now) {
    float d = touch ? 24 : 40, m = touch ? 6 : 12;
    if (touch)
      gfx_ring(x, y, l->cw, l->ch, l->r, 2, ACC | 0xff000000u);
    gfx_circle(x + l->cw - m - d / 2, y + m + d / 2, d / 2 + 2, BLACK_A(120)); /* (seen on a picture of its colour) */
    gfx_circle(x + l->cw - m - d / 2, y + m + d / 2, d / 2, ACC | 0xff000000u);
    icon_draw("check", x + l->cw - m - d * 0.8f, y + m + d * 0.2f, d * 0.6f, ACC_FG);
  }
  if (!touch) {
    lift_ring(lk, x, y, l->cw, l->ch, l->r);
    lift_end(lk, x, y, l->cw, l->ch, l->r);
  }
  char cap[8] = "";
  for (int c = 0; p && p->lang[c]; c++)
    cap[c] = (char)toupper((unsigned char)p->lang[c]), cap[c + 1] = 0;
  text_draw(p ? cap : T("Original"), x + l->cw / 2.0f, y + l->ch + (touch ? 4 : 18), touch ? PH_TX_SMALL - 1 : 20, 600,
            f || now ? WHITE_A(235) : WHITE_A(150), 0, l->cw, ALIGN_CENTER);
  if (f && a11y_on()) {
    char w[160];
    snprintf(w, sizeof w, "%s %d", T(TAB[A.tab]), i);
    a11y_focus(p ? w : T("Original"));
  }
}
static void draw_grid(const Lay *l) {
  int touch = form_touch(), n = cells(), now = chosen(), fi = !touch && A.zone ? A.idx : -1;
  int wait = A.state == ASKING ? 2 * l->cols - 1 : 0;
  float rh = row_h(l), off = touch ? A.list.off : A.y.v, x0 = l->x + l->pad, y0 = l->vy + l->m - off;
  if (touch)
    touch_region(l->x, l->vy, l->w, l->vh, NULL, &A.list);
  gfx_clip_push(l->x, l->vy, l->w, l->vh);
  for (int pass = 0; pass < 2; pass++) /* the focused one last, over its neighbours as it grows */
    for (int i = 0; i < n + wait; i++) {
      float x = x0 + (i % l->cols) * (l->cw + l->gap), y = y0 + (i / l->cols) * rh;
      if ((i == fi) != pass || y > l->y + l->h || y + rh < l->vy)
        continue;
      if (i >= n) {
        ph_box(x, y, l->cw, l->ch, l->r);
        continue;
      }
      if (i == fi) {
        x += nudge_x(&A.nudge);
        y += nudge_y(&A.nudge);
      }
      draw_cell(i, i == now, x, y, l);
      float a = fmaxf(y, l->vy), b = fminf(y + l->ch, l->vy + l->vh);
      if (b <= a || !A.open)
        continue;
      if (touch)
        hit_act(x, a, l->cw, b - a, pic_act, i, 0);
      else {
        hit_add(x, a, l->cw, b - a, pic_focus, pic_act, i, 0);
        if (b - a < l->ch - 1)
          hit_peek_last();
      }
    }
  int rows = (n + wait + l->cols - 1) / l->cols;
  if (!wait && (n == 1 || A.state == FAILED) && tmdb_has_key()) { /* (without a key nothing was asked) */
    text_draw_wrapped(T(A.state == FAILED ? "TMDB did not answer. Try again in a moment" : "Nothing found."),
                      l->x + l->w / 2, y0 + rh + (touch ? 12 : 0), l->w - 2 * l->pad, 2, touch ? PH_TX_BODY : 26, 500,
                      WHITE_A(190), 0, ALIGN_CENTER, 0);
    rows++;
  }
  gfx_clip_pop();
  scroller_limits(&A.list, 0, 2 * l->m + rows * rh + 24 - l->vh);
}
static void draw_page(void) {
  float k = A.k.v;
  if (k <= 0.001f)
    return;
  int touch = form_touch();
  Lay l = lay();
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A((int)((touch ? 90 : 30) * k)));
  if (A.open) {
    hit_act(0, 0, SB_W, SB_H, close_act, 0, 0);
    hit_shield(l.x, l.y, l.w, l.h);
  }
  gfx_opacity_push(touch ? 1 : k);
  gfx_offset_push(0, (1 - k) * (touch ? l.h : 60));
  if (touch)
    gfx_rrect(l.x, l.y, l.w, l.h + 20, 18, PH_SURF);
  else {
    gfx_shadow(l.x, l.y + 20, l.w, l.h, 28, 60, BLACK_A(140));
    glass_rrect(l.x, l.y, l.w, l.h, 28, RGBA(20, 18, 26, 238), 0.06f, 0.01f, 0.08f);
  }
  float x = l.x + l.pad;
  const char *head = T("Choose artwork");
  if (touch) {
    text_draw(head, x, l.y + 20, PH_TX_ROW + 1, 800, PH_TXT, -0.2f, l.w - 2 * l.pad - 52, ALIGN_LEFT);
    float cx = l.x + l.w - l.pad - 16, cy = l.y + 30;
    gfx_circle(cx, cy, 16, touch_pressed(NULL, close_act, 1, 0) ? WHITE_A(60) : WHITE_A(22));
    icon_draw("ph_close", cx - 10, cy - 10, 20, PH_TXT);
    if (A.open)
      hit_act(cx - 22, cy - 22, 44, 44, close_act, 1, 0);
  } else {
    text_draw(head, x, l.ty + (l.th - text_line_height(34)) / 2, 34, 800, WHITE_A(255), -0.4f, l.w * 0.4f, ALIGN_LEFT);
    x += fminf(text_width(head, 34, 800, -0.4f), l.w * 0.4f) + 36;
  }
  for (int i = 0; i < ART_KINDS; i++) {
    float w = tab_w(&l, i);
    int on = i == A.tab, f = on && !A.zone && !touch, pr = touch && touch_pressed(NULL, tab_act, i, 0);
    uint32_t fill = f ? ACC | 0xff000000u : on ? WHITE_A(touch ? 255 : 60) : WHITE_A(pr ? 50 : 22);
    gfx_rrect(x, l.ty, w, l.th, l.th / 2, fill);
    text_draw(T(TAB[i]), x + w / 2, l.ty + (l.th - text_line_height(l.tx)) / 2, l.tx, 700,
              f             ? ACC_FG
              : on && touch ? RGB(18, 18, 20)
                            : WHITE_A(on ? 255 : 200),
              0, w - 12, ALIGN_CENTER);
    if (f)
      a11y_focus(T(TAB[i]));
    if (A.open && touch)
      hit_act(x, l.ty - 4, w, l.th + 8, tab_act, i, 0);
    else if (A.open)
      hit_add(x, l.ty, w, l.th, tab_focus, tab_act, i, 0);
    x += w + (touch ? 8 : 14);
  }
  draw_grid(&l);
  gfx_offset_pop();
  gfx_opacity_pop();
}
/* right to left, the panel is drawn mirrored on a TV too (screens/phone.h): Left and Right come turned already */
static void draw(void) {
  int m = ph_mirror_begin();
  draw_page();
  ph_mirror_end(m);
}
static Screen panel = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL };
void artpick_show(const Item *it) {
  A.gen++;
  A.it = *it;
  A.open = 1;
  originals();
  ask();
  A.tab = ART_POSTER;
  A.zone = 1;
  A.idx = chosen();
  A.follow = 1;
  tween_set(&A.k, 0);
  tween_to(&A.k, 1, 0.26f, EASE_CSS_EASEOUT);
  tween_set(&A.y, 0);
  scroller_set(&A.list, 0);
  app_overlay = &panel;
}
