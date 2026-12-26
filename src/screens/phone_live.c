/* Live TV on a phone or a tablet: the TV's page (screens/livelist.c) laid out for a finger, a tab of its own. At the
   top a channel (the one played last, else the first favourite or the first there is) with what is on it; under it a
   row of square cards for each category, slid sideways. The chips over the page show one category as a grid, and the
   first button lists them all. A tap plays a channel, a long press opens its card. The guide shows a category's
   channels against the hours and is dragged both ways. The rows are the Live TV board's (screens/board.c), the cards
   and what is on come from livelist.c. phone_home.c hands the page over here while its type is 5. */
#include "screens/phone.h"
#include "screens/board.h"
#include "screens/livelist.h"
#include "screens/livepage.h"
#include "screens/player.h"
#include "screens/search.h"
#include "core/clockfmt.h"
#include "core/hit.h"
#include "core/iptv.h"
#include "core/iptv_lists.h"
#include "core/livetv.h"
#include "core/stremio.h"
#include "platform/plat.h"
#include "ui/img.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define NCAT 64 /* (the board's rows) */
#define KIND 1 /* board_ph_*: the tab pages */
#define GAP 12.0f /* between cards */
#define SEC_GAP 22.0f /* between categories */
#define CAT_H 50.0f /* a line of the list of categories */
#define LOGO_W 150.0f /* the channel at the top */
#define LOGO_H 56.0f
#define FAV_W 48.0f /* its star */
#define G_LOGO_W 72.0f /* the guide's channels, at its left */
#define G_LOGO_H 40.0f
#define G_TIMES 32.0f
#define G_STEP (30 * 60)
#define G_HOURS 12
#define RED RGB(0xe5, 0x48, 0x4d)
enum { V_CARDS, V_GUIDE };
static struct {
  int view, cats; /* cats: the list of the categories is open, over the view */
  int chip, chipKind; /* the chip whose channels are shown, kept by name: the chips change with the categories */
  char chipName[96];
  int fromAll; /* the guide was opened from All: the way out goes back there */
  float allOff; /* where All was left */
  unsigned gen;
  int shown; /* the chip last brought into view */
  Scroller chips, catS, list, gx, gy;
  float rowKeep[NCAT]; /* how far along a row made again was, until its channels are in again (0: none) */
  unsigned chipGen; /* the rows the chosen chip was last there with */
  Scroller row[NCAT]; /* a category's cards, by the board's row; and that row's name: rows made again may have moved */
  unsigned rowKey[NCAT];
  time_t base; /* the guide's left edge at rest: the half hour that runs */
  int pullArmed; /* as Home's */
  double refreshAt;
  char last[64]; /* the channel played last */
  int heroRow, heroCol; /* where the channel at the top is among the rows (-1: none) */
  double heroNext, heroAt;
  char hero[64];
  int seen0[NCAT], seen1[NCAT]; /* the channels in view of each of the board's rows (seen1 -1: none) */
  float keep; /* the rows were made again: how far down the page was, until its channels are in again (0: none) */
  double keepTill;
} V = { .shown = -1, .heroRow = -1 };

/* the categories with something to show, the chips over them, and the rows of the chosen one */
static int ncat, cats[NCAT], chipOf[NCAT], nchip, nsec;
static LiveCat cat[NCAT];
static LiveChip chips[NCAT + 2];
typedef struct {
  int row, n, loading, lines; /* the board's row; its channels, and the lines of cards they take */
  float y; /* from the top of the page */
} Sec;
static Sec secs[NCAT];
static int cols;
static float cardK, cardW, cardH, titleH, heroH, allH;

static float head_h(void) { /* the page's own bar and the chips; a tablet has its dock above instead of the bar */
  return phone_is_tablet() ? phone_content_top() + PH_CHIPS : phone_top_inset() + PH_TOPBAR + PH_CHIPS;
}
static float guide_h(void) {
  return G_LOGO_H + text_line_height(11) + 14;
}
static float per_min(void) {
  return phone_is_tablet() ? 5.0f : 3.4f;
}
static const char *chip_label(int i) {
  return chips[i].kind == LIVE_CHIP_ALL ? T("All") : chips[i].kind == LIVE_CHIP_FAV ? T("Favorites") : chips[i].name;
}
static unsigned key_of(const char *t) {
  unsigned h = 2166136261u;
  for (; *t; t++)
    h = (h ^ (unsigned char)*t) * 16777619u;
  return h;
}
static int low(void) { /* a phone on its side: little height, so the channel at the top is without its small logo */
  return !phone_is_tablet() && SB_W > SB_H;
}
static int beside(void) { /* ...and has its buttons at its right (narrower, they would lie over its words) */
  return low() && SB_W >= 600;
}
static float hero_h(void) {
  return 14 + (low() ? 0 : LOGO_H + 10) + text_line_height(phone_is_tablet() ? 32 : 26) + text_line_height(PH_TX_BODY) +
         10 + text_line_height(PH_TX_ROW) + 3 + 2 * text_line_height(PH_TX_SMALL + 1) + 2 + (beside() ? 0 : 14 + 48) +
         24;
}
static float card_k(void) {
  return phone_is_tablet() ? 0.72f : 0.64f;
}
static void row_cards(void) { /* the cards of a row: two in view and a part of the next */
  cardK = card_k();
  cardW = fmaxf(132, fminf(240 * cardK, (SB_W - PH_M) / 2.45f - GAP));
  cardH = fmaxf(cardW, live_card_least(cardK));
}
static void chip_forget(void) {
  V.chipKind = LIVE_CHIP_ALL;
  V.chipName[0] = 0;
}
static void make(void) {
  LiveRow r;
  int at[NCAT];
  ncat = 0;
  for (int i = 0, n = board_live_rows(); i < n && ncat < NCAT; i++)
    if (board_live_row(i, &r)) {
      cats[ncat] = i;
      cat[ncat++] = (LiveCat){ T(r.title), r.fav };
    }
  nchip = live_chips(cat, ncat, chips, NCAT + 2, chipOf);
  V.chip = 0;
  for (int i = 0; i < nchip; i++)
    if (chips[i].kind == V.chipKind && (V.chipKind != LIVE_CHIP_CAT || !strcmp(chips[i].name, V.chipName)))
      V.chip = i;
  if (V.chip)
    V.chipGen = V.gen;
  else if (V.chipKind != LIVE_CHIP_ALL && ncat && (V.chipGen == V.gen || app_now() > V.keepTill))
    chip_forget(); /* (its last channel was taken out, or the rows made again have it no more: All, for good) */
  if (V.view == V_GUIDE && !V.chip && nchip > 1)
    V.chip = 1; /* (its category is gone: the guide shows one) */
  /* the cards: one category fills the page's width */
  cols = 1;
  if (V.chip) {
    cardK = card_k();
    float w = SB_W - 2 * PH_M, side = 240 * cardK, least = live_card_least(cardK);
    cols = (int)((w + GAP) / (side + 16 + GAP) + 0.3f);
    cols = cols < 2 ? 2 : cols;
    cardW = (w - (cols - 1) * GAP) / cols;
    cardH = fmaxf(fminf(cardW, side), least);
  } else
    row_cards();
  nsec = live_rows(cat, chipOf, ncat, V.chip, at);
  titleH = V.chip && nsec < 2 ? 0 : text_line_height(20) + 10;
  heroH = V.chip || !nsec ? 0 : hero_h();
  float y = heroH + (titleH > 0 ? 0 : 6);
  for (int i = 0; i < nsec; i++) {
    Sec *c = &secs[i];
    c->row = cats[at[i]];
    board_live_row(c->row, &r);
    c->n = r.n;
    c->loading = r.loading;
    c->lines = V.chip && r.n > cols ? (r.n + cols - 1) / cols : 1;
    c->y = y;
    y += titleH + c->lines * (cardH + GAP) - GAP + SEC_GAP;
  }
  allH = y;
}
static float list_max(void) {
  return fmaxf(0, allH - (phone_bottom() - head_h()));
}
static const Item *item_at(int row, int col) {
  LiveRow r;
  return row >= 0 && board_live_row(row, &r) && col >= 0 && col < r.n ? &r.items[col] : NULL;
}

/* ---- what a finger does ---- */
static void chip_set(int i) {
  if (i < 0 || i >= nchip)
    return;
  if (!V.chip && V.view == V_CARDS)
    V.allOff = V.list.off;
  V.chipKind = chips[i].kind;
  snprintf(V.chipName, sizeof V.chipName, "%s", chips[i].name);
  if (!i)
    V.view = V_CARDS; /* (the guide is one category's) */
  V.keep = 0;
  make();
  scroller_limits(&V.list, 0, list_max());
  scroller_set(&V.list, i ? 0 : fminf(V.allOff, V.list.max));
  scroller_set(&V.gy, 0);
}
static void chip_act(int i, int b) {
  (void)b;
  V.cats = 0;
  if (!i)
    chip_forget(); /* (also one that is gone for now: it does not take the page back) */
  if (i == V.chip)
    return;
  plat_haptic(HAPTIC_TICK);
  V.fromAll = 0;
  chip_set(i);
}
/* a category's name over its row: all of it */
static void title_act(int row, int b) {
  (void)b;
  for (int i = 0; i < ncat; i++)
    if (cats[i] == row)
      chip_act(chipOf[i], 0);
}
static void cats_act(int a, int b) {
  (void)a;
  (void)b;
  V.cats = !V.cats;
  scroller_set(&V.catS, 0);
}
/* the same channels at the top after the change of view; from All, the category in view */
static void view_act(int a, int b) {
  (void)a;
  (void)b;
  plat_haptic(HAPTIC_TICK);
  V.cats = 0;
  if (!nsec)
    return;
  if (V.view == V_CARDS) {
    int first = V.chip && nsec == 1 ? (int)(fmaxf(V.list.off, 0) / (cardH + GAP)) * cols : 0, all = !V.chip;
    if (all) {
      int si = 0;
      while (si < nsec - 1 && secs[si + 1].y <= V.list.off + cardH / 2)
        si++;
      for (int i = 0; i < ncat; i++)
        if (cats[i] == secs[si].row) {
          chip_set(chipOf[i]);
          break;
        }
    }
    V.view = V_GUIDE;
    V.fromAll = all;
    make();
    int n = 0;
    for (int i = 0; i < nsec; i++)
      n += secs[i].n;
    scroller_limits(&V.gy, 0, n * guide_h() + 12 - (phone_bottom() - head_h() - G_TIMES));
    scroller_set(&V.gy, fminf(first * guide_h(), V.gy.max));
    scroller_set(&V.gx, 0);
  } else if (V.fromAll) {
    chip_set(0);
  } else {
    float y = nsec == 1 ? floorf(floorf(fmaxf(V.gy.off, 0) / guide_h()) / cols) * (cardH + GAP) : 0;
    V.view = V_CARDS;
    scroller_limits(&V.list, 0, list_max());
    scroller_set(&V.list, fminf(y, V.list.max));
  }
  V.fromAll = V.view == V_GUIDE && V.fromAll;
  V.keep = 0;
}
static void search_act(int a, int b) {
  (void)a;
  (void)b;
  phone_go_tab(SCR_SEARCH); /* (from here it looks among the channels) */
}
static void settings_act(int a, int b) {
  (void)a;
  (void)b;
  app_open_settings();
}
static void now_act(int a, int b) {
  (void)a;
  (void)b;
  scroller_to(&V.gx, 0);
}
void phone_live_played(const char *id) {
  if (strcmp(V.last, id)) {
    snprintf(V.last, sizeof V.last, "%s", id);
    V.heroNext = 0;
  }
}
static int played(int row, int col, Item *it) {
  const Item *p = item_at(row, col);
  if (!p)
    return 0;
  *it = *p;
  phone_live_played(it->id);
  board_live_go(row, col); /* (Channel + / - go on from this row) */
  return 1;
}
static void play_act(int row, int col) {
  Item it;
  if (played(row, col, &it))
    livelist_open(&it);
}
static void hold_act(int row, int col) {
  const Item *it = item_at(row, col);
  float x, y, w, h;
  touch_hold_rect(&x, &y, &w, &h);
  if (it)
    phone_peek_open(it, x, y, w, h);
}
/* the channel at the top: its button plays it, its star keeps it, the rest of it opens its page */
static void hero_play_act(int row, int col) {
  Item it;
  if (played(row, col, &it))
    live_watch(&it);
}
static void hero_open_act(int row, int col) {
  const Item *it = item_at(row, col);
  if (it)
    app_open_item(it);
}
static void hero_fav_act(int row, int col) {
  const Item *p = item_at(row, col);
  if (!p)
    return;
  Item it = *p;
  plat_haptic(HAPTIC_TICK);
  live_favourite_set(&it, !live_favourite(it.id));
  app_refresh_boards();
}
/* a show in the guide (at: its channel): the one on now plays it, a later one says when it is */
#define AT(row, col) ((row) << 20 | (col))
static void show_act(int at, int k) {
  const Item *it = item_at(at >> 20, at & 0xfffff);
  if (!it)
    return;
  time_t now = time(NULL);
  const LiveShow *s;
  int n = livelist_shows(it, now, &s);
  if (k >= n || s[k].start <= now) {
    play_act(at >> 20, at & 0xfffff);
    return;
  }
  char a[8], b[8], line[240];
  live_hhmm(s[k].start, a, sizeof a);
  live_hhmm(s[k].stop, b, sizeof b);
  snprintf(line, sizeof line, "%s \xe2\x80\x93 %s  \xc2\xb7  %s", a, b, s[k].title);
  toast(line, 2800, NULL);
}

/* ---- the frame's work ---- */
void phone_live_top(void) {
  V.cats = 0;
  scroller_to(&V.list, 0);
  scroller_to(&V.gy, 0);
  scroller_to(&V.gx, 0);
}
/* Back: the list of categories shuts, the guide goes back to the cards, a category to all of them */
int phone_live_back(void) {
  if (V.cats)
    V.cats = 0;
  else if (V.view == V_GUIDE)
    view_act(0, 0);
  else if (V.chip)
    chip_set(0);
  else {
    chip_forget();
    return 0;
  }
  return 1;
}
/* the rows were made again (a channel saved or taken out, an addon or a playlist that changed): each keeps its place,
   wherever it is now ("Favourite channels" comes and goes before the others), and so does the page */
static void made_again(void) {
  if (V.gen == board_ph_gen(KIND))
    return;
  V.gen = board_ph_gen(KIND);
  V.shown = -1;
  V.heroNext = 0;
  float at = V.view == V_CARDS ? V.list.off : V.gy.off;
  if (V.keep <= 0 && at > 0)
    V.keep = at;
  V.keepTill = app_now() + 10;
  static Scroller s[NCAT];
  static unsigned key[NCAT];
  static float kept[NCAT];
  memcpy(kept, V.rowKeep, sizeof kept);
  memset(V.rowKeep, 0, sizeof V.rowKeep);
  memcpy(s, V.row, sizeof s);
  memcpy(key, V.rowKey, sizeof key);
  memset(V.row, 0, sizeof V.row);
  memset(V.rowKey, 0, sizeof V.rowKey);
  LiveRow r;
  for (int i = 0, n = board_live_rows(); i < n && i < NCAT; i++) {
    if (!board_live_row(i, &r))
      continue;
    V.rowKey[i] = key_of(r.title);
    for (int j = 0; j < NCAT; j++)
      if (key[j] == V.rowKey[i]) {
        key[j] = 0; /* (two playlists with a category of one name: each its own) */
        V.rowKeep[i] = kept[j] > 0 ? kept[j] : fmaxf(s[j].off, 0);
        V.row[i] = s[j];
        if (i != j) { /* the finger on it, if any, lets go of the one it took hold of */
          V.row[i].drag = V.row[i].settling = 0;
          V.row[i].vel = 0;
        }
        break;
      }
  }
}
/* the channel at the top of All */
static const Item *hero_find(void) {
  const Item *it = item_at(V.heroRow, V.heroCol);
  if (it && app_now() < V.heroNext && !strcmp(it->id, V.hero))
    return it;
  V.heroNext = app_now() + 1;
  if (!V.last[0] || !board_live_find(V.last, &V.heroRow, &V.heroCol)) {
    V.heroRow = nsec ? secs[0].row : -1;
    V.heroCol = 0;
  }
  it = item_at(V.heroRow, V.heroCol);
  if (it && strcmp(V.hero, it->id)) {
    snprintf(V.hero, sizeof V.hero, "%s", it->id);
    V.heroAt = app_now();
  }
  return it;
}
/* the rows in view ask for their channels, the one after them ahead of its turn; at rest an addon's channels in view
   ask for their details, which have what is on (a playlist's come from its guide) */
static void ask(float dt) {
  static unsigned was;
  static double since;
  unsigned sig = 1;
  int last = nsec ? secs[0].row : 0;
  for (int i = 0; i < nsec; i++) {
    int row = secs[i].row, a = V.seen0[row], b = V.seen1[row];
    if (b < 0)
      continue;
    last = row;
    board_live_seen(row, 0, -1);
    sig = (((sig * 31 + (unsigned)row) * 31 + (unsigned)a) * 31 + (unsigned)b) * 31 + (unsigned)secs[i].n;
  }
  board_ph_tick(KIND, last, last, dt);
  if (sig != was) {
    was = sig;
    since = app_now() + 0.25;
  } else if (since > 0 && app_now() >= since) {
    since = 0;
    if (V.heroRow >= 0 && !V.chip)
      board_live_seen(V.heroRow, V.heroCol, V.heroCol);
    for (int i = 0; i < nsec; i++)
      for (int a = V.seen0[secs[i].row]; a <= V.seen1[secs[i].row]; a += 16) /* (it asks for so many at a time) */
        board_live_seen(secs[i].row, a, V.seen1[secs[i].row]);
  }
  if (since > 0)
    touch_note_moving(); /* (a frame to ask in) */
}
void phone_live_tick(float dt) {
  made_again();
  make();
  ask(dt);
  made_again(); /* (the tick can make the rows again) */
  if (V.view == V_CARDS && !V.cats && V.list.drag)
    V.pullArmed = V.list.off <= -PH_PULL;
  else if (V.pullArmed) {
    V.pullArmed = 0;
    V.refreshAt = app_now();
    board_ph_refresh(KIND);
  }
  if (V.refreshAt > 0 && app_now() - V.refreshAt > 0.8 && (!board_ph_loading(KIND) || app_now() - V.refreshAt > 8))
    V.refreshAt = 0;
  scroller_tick(&V.chips, dt);
  scroller_tick(&V.catS, dt);
  scroller_tick(&V.list, dt);
  scroller_tick(&V.gx, dt);
  scroller_tick(&V.gy, dt);
  for (int i = 0; i < NCAT; i++)
    scroller_tick(&V.row[i], dt);
  /* the guide's hours move on with the clock, under what the finger left in view */
  time_t now = time(NULL), base = now - now % G_STEP;
  if (V.base && base != V.base && V.gx.off > 0)
    scroller_set(&V.gx, fmaxf(0, V.gx.off - (float)(base - V.base) / 60 * per_min()));
  V.base = base;
}

/* ---- drawing ---- */
static void logo_draw(const Item *it, float x, float y, float w, float h, float rad) {
  LiveLogo l;
  live_logo_get(it, w - 10, h - 8, &l);
  gfx_rrect(x, y, w, h, rad, col_mix(RGB(0x1d, 0x1d, 0x20), live_logo_tint(&l), 0.55f));
  live_logo_put(&l, it, x + 5, y + 4, w - 10, h - 8, 1, 0.42f);
}
/* a round button of the page's bar; the x of the next one to its left */
static float bar_button(float x, float cy, const char *icon, int on, HitFn act) {
  int pr = touch_pressed(NULL, act, 0, 0);
  gfx_circle(x + 18, cy, 17, on ? RGB(0xd9, 0xd9, 0xd9) : pr ? WHITE_A(60) : WHITE_A(26));
  icon_draw(icon, x + 7, cy - 11, 22, on ? RGB(0x14, 0x14, 0x14) : PH_TXT);
  hit_act(x - 4, cy - PH_TOUCH / 2, PH_TOUCH, PH_TOUCH, act, 0, 0);
  return x - 44;
}
static void bar_draw(int has) {
  hit_shield(0, 0, SB_W, head_h());
  if (phone_is_tablet()) { /* under the dock: the guide's button beside the chips */
    if (has)
      bar_button(SB_W - PH_M - 36, phone_content_top() + PH_CHIPS / 2, "ph_guide", V.view == V_GUIDE, view_act);
    return;
  }
  float cy = phone_top_inset() + PH_TOPBAR / 2, bx = bar_button(SB_W - PH_M - 36, cy, "nav_set", 0, settings_act);
  phone_update_dot(SB_W - PH_M - 5, cy - 12);
  bx = bar_button(bx, cy, "ph_search", 0, search_act);
  bx = bar_button(bx, cy, "ph_guide", V.view == V_GUIDE, view_act);
  text_draw(T("Live TV"), PH_M, cy - text_line_height(22) / 2.0f, 22, 800, PH_TXT, -0.4f, bx + 30 - PH_M, ALIGN_LEFT);
}
static void chips_draw(void) {
  float top = head_h() - PH_CHIPS, y = top + (PH_CHIPS - 36) / 2, onX = -1, onW = 0,
        right = phone_is_tablet() ? SB_W - PH_M - 52 : SB_W;
  float cx = PH_M - V.chips.off, c0 = cx;
  touch_region(0, top, right, PH_CHIPS, &V.chips, NULL);
  gfx_clip_push(0, top, right, PH_CHIPS);
  if (ncat > 3) { /* every category at once */
    int pr = touch_pressed(NULL, cats_act, 0, 0);
    gfx_circle(cx + 18, y + 18, 18, V.cats ? RGB(0xd9, 0xd9, 0xd9) : pr ? WHITE_A(70) : WHITE_A(46));
    icon_draw(V.cats ? "ph_close" : "ph_list", cx + 9, y + 9, 18, V.cats ? RGB(0x14, 0x14, 0x14) : PH_TXT);
    hit_act(cx - 4, y - 4, 44, PH_TOUCH, cats_act, 0, 0);
    cx += 44;
  }
  for (int i = 0; i < nchip; i++) {
    float nw = fminf(text_width(chip_label(i), PH_TX_BODY, 600, 0), 220), cw = nw + 28;
    int on = i == V.chip, pr = touch_pressed(NULL, chip_act, i, 0);
    if (on) {
      onX = cx + V.chips.off;
      onW = cw;
    }
    if (cx < right && cx + cw > 0) {
      gfx_rrect(cx, y, cw, 36, 18, on ? RGB(0xd9, 0xd9, 0xd9) : pr ? WHITE_A(70) : WHITE_A(46));
      text_draw(chip_label(i), cx + 14, y + 18 - text_line_height(PH_TX_BODY) / 2.0f, PH_TX_BODY, 600,
                on ? RGB(0x14, 0x14, 0x14) : PH_TXT, 0, nw + 1, ALIGN_LEFT);
      hit_act(cx - 4, y - 4, cw + 8, PH_TOUCH, chip_act, i, 0);
    }
    cx += cw + 8;
  }
  gfx_clip_pop();
  scroller_limits(&V.chips, 0, cx - c0 - 8 + 2 * PH_M - right);
  if (V.chip != V.shown && onX >= 0) { /* picked in the list, or by an earlier visit: the strip brings it in */
    V.shown = V.chip;
    if (onX < V.chips.off + PH_M || onX + onW + PH_M > V.chips.off + right)
      scroller_to(&V.chips, fmaxf(0, fminf(onX - PH_M - 44, V.chips.max)));
  }
}
static void cats_draw(float x, float w, float top, float bottom) {
  touch_region(x, top, w, bottom - top, NULL, &V.catS);
  gfx_clip_push(x, top, w, bottom - top);
  float y = top - V.catS.off;
  for (int i = 0; i < nchip; i++, y += CAT_H) {
    if (y + CAT_H < top || y > bottom)
      continue;
    int on = i == V.chip, pr = touch_pressed(NULL, chip_act, i, 0);
    if (on || pr)
      gfx_rrect(x, y + 2, w, CAT_H - 4, 12, on ? WHITE_A(34) : WHITE_A(20));
    text_draw(chip_label(i), x + 14, y + (CAT_H - text_line_height(PH_TX_BODY + 1)) / 2, PH_TX_BODY + 1, on ? 700 : 600,
              on ? PH_TXT : RGBA(0xf2, 0xf1, 0xf6, 215), 0, w - 28, ALIGN_LEFT);
    hit_act(x, y, w, CAT_H, chip_act, i, 0);
  }
  gfx_clip_pop();
  scroller_limits(&V.catS, 0, nchip * CAT_H + 12 - (bottom - top));
}
static void near_end(const Sec *c) {
  if (c->n && V.seen1[c->row] >= c->n - 8)
    board_live_more(c->row, V.seen1[c->row]);
}
/* rows made again start with their first page: back to where the page was as the channels come in */
static void keep_place(Scroller *s) {
  if (V.keep <= 0)
    return;
  if (s->drag || app_now() > V.keepTill) {
    V.keep = 0;
    return;
  }
  float want = V.keep;
  int more = 0;
  for (int i = 0; i < nsec; i++)
    more |= secs[i].loading;
  if (s->max >= want || !more)
    V.keep = 0;
  scroller_set(s, fminf(want, s->max));
}
/* the same along a row, whose next pages are asked for until it is as long as it was */
static void keep_along(const LiveRow *r, int row) {
  Scroller *s = &V.row[row];
  float want = V.rowKeep[row];
  if (want <= 0)
    return;
  if (s->drag || app_now() > V.keepTill || s->max >= want || (r->n && !board_live_more(row, r->n - 1)))
    V.rowKeep[row] = 0;
  if (!s->drag)
    scroller_set(s, fminf(want, s->max));
}
/* a channel's words, as at the top of the TV's page: its logo, its name, where it is from (title: its row's), what is
   on now, how far it is and what comes next; with no guide, what is said of it. Where they end */
static float words_draw(const Item *it, const char *title, int fav, float x0, float y, float tw, const char *desc) {
  int big = phone_is_tablet() ? 32 : 26, small = PH_TX_SMALL + 1;
  time_t now = time(NULL);
  LiveLogo l;
  live_logo_get(it, LOGO_W, LOGO_H, &l);
  if (!low()) {
    live_logo_put(&l, it, x0, y, LOGO_W, LOGO_H, 0, 0.8f);
    y += LOGO_H + 10;
  }
  text_draw(it->name, x0, y, big, 750, PH_TXT, -0.4f, tw, ALIGN_LEFT);
  y += text_line_height(big);
  char name[96], group[96], list[96], line[200], t0[8], t1[8];
  const char *from;
  live_title(title, name, sizeof name, &from);
  snprintf(group, sizeof group, "%s", name);
  snprintf(list, sizeof list, "%s", from);
  if (fav) /* (where a favourite comes from: its own category and playlist) */
    iptv_channel_facts(it->id, group, sizeof group, list, sizeof list);
  float lh = text_line_height(PH_TX_BODY), x = x0 + 14, right = x0 + tw;
  gfx_circle(x0 + 4, y + lh / 2, 4, RED);
  x += text_draw(T("Live TV"), x, y, PH_TX_BODY, 650, PH_TXT, 0, 0, ALIGN_LEFT);
  const char *more[2] = { group, list };
  for (int i = 0; i < 2; i++)
    if (*more[i] && right - x > 60) {
      gfx_circle(x + 9, y + lh / 2, 1.5f, WHITE_A(110));
      x += 18;
      x += text_draw(more[i], x, y, PH_TX_BODY, 500, PH_TXT2, 0, right - x, ALIGN_LEFT);
    }
  y += lh + 10;
  const LiveShow *e;
  int n = livelist_shows(it, now, &e);
  const LiveShow *s = live_on_now(e, n, now), *nx = live_up_next(e, n, now);
  float l2 = text_line_height(small);
  if (s) {
    text_draw(s->title, x0, y, PH_TX_ROW, 650, PH_TXT, 0, tw, ALIGN_LEFT);
    y += text_line_height(PH_TX_ROW) + 3;
    live_hhmm(s->start, t0, sizeof t0);
    live_hhmm(s->stop, t1, sizeof t1);
    snprintf(line, sizeof line, "%s \xe2\x80\x93 %s", t0, t1);
    x = x0 + text_draw(line, x0, y, small, 500, PH_TXT2, 0, 0, ALIGN_LEFT) + 12;
    live_bar(x, y + l2 / 2 - 2, 110, 4, live_progress(s->start, s->stop, now), WHITE_A(46), WHITE_A(235));
    y += l2 + 2;
  } else if (!nx && desc) {
    int k = text_draw_wrapped(desc, x0, y, tw, 3, PH_TX_BODY, 500, PH_TXT2, 0, ALIGN_LEFT, lh);
    y += k * lh;
  }
  if (nx) {
    live_hhmm(nx->start, t0, sizeof t0);
    snprintf(line, sizeof line, "%s  \xc2\xb7  %s", T1("Up next: {name}", "name", nx->title), t0);
    text_draw(line, x0, y, small, 500, PH_TXT2, 0, tw, ALIGN_LEFT);
    y += l2;
  }
  return y;
}
/* its logo again, large and faint at the page's far side, its glow going on under the bar */
static void far_draw(const Item *it, float y, float h, float a, double since) {
  float w = SB_W * (phone_is_tablet() ? 0.36f : 0.5f);
  LiveLogo l;
  live_logo_get(it, LOGO_W, LOGO_H, &l);
  live_logo_far(it, &l, live_logo_tint(&l), SB_W - w - 10, y, w, h, a, app_now() - since > 0.35);
}
static void square_button(const char *icon, float x, float y, HitFn act, int a, int b) {
  gfx_rrect(x, y, FAV_W, 48, 8, touch_pressed(NULL, act, a, b) ? WHITE_A(60) : WHITE_A(38));
  icon_draw(icon, x + (FAV_W - 24) / 2, y + 12, 24, PH_TXT);
  hit_act(x, y, FAV_W, 48, act, a, b);
}
static float watch_w(float w, int squares) { /* "Watch live", beside its square buttons */
  return phone_is_tablet() || beside() ? fmaxf(200, phone_button_w(T("Watch live"))) : w - squares * (FAV_W + 10);
}
static void hero_waiting(float y) {
  float w = SB_W - 2 * PH_M;
  if (!low()) {
    ph_box(PH_M, y, LOGO_W, LOGO_H, 8);
    y += LOGO_H + 16;
  }
  ph_text(PH_M, y, w * 0.5f, 1, 26, 0, ALIGN_LEFT);
  ph_text(PH_M, y + 40, w * 0.6f, 2, PH_TX_BODY, 0, ALIGN_LEFT);
}
/* the channel at the top: as on the TV, no box around it */
static void hero_draw(float y0, float top) {
  const Item *it = hero_find();
  LiveRow r;
  float w = SB_W - 2 * PH_M, y = y0 + 14, tw = phone_is_tablet() || beside() ? w * 0.55f : w;
  if (!it) {
    phone_pending();
    gfx_clip_push(0, top, SB_W, phone_bottom() - top);
    hero_waiting(y);
    gfx_clip_pop();
    return;
  }
  if (!board_live_row(V.heroRow, &r))
    return;
  int row = V.heroRow, col = V.heroCol;
  far_draw(it, y0 + 8, heroH * 0.52f, fmaxf(0, 1 - fmaxf(0, V.list.off) / (heroH * 0.7f)), V.heroAt);
  gfx_clip_push(0, top, SB_W, phone_bottom() - top);
  gfx_opacity_push(touch_pressed(NULL, hero_open_act, row, col) ? 0.7f : 1);
  words_draw(it, T(r.title), r.fav, PH_M, y, tw,
             iptv_is_id(it->id) || !it->description[0] ? T("No guide for this channel") : it->description);
  gfx_opacity_pop();
  y = y0 + heroH - 24 - 48;
  hit_add_hold(0, y0, SB_W, (beside() ? heroH - 24 : heroH - 78), NULL, hero_open_act, hold_act, row, col);
  float bw = watch_w(w, 1), x = beside() ? SB_W - PH_M - FAV_W - 10 - bw : PH_M;
  phone_button(T("Watch live"), "play", x, y, bw, 48, 1, hero_play_act, row, col);
  square_button(live_favourite(it->id) ? "lt_star" : "g_star", x + bw + 10, y, hero_fav_act, row, col);
  gfx_clip_pop();
}
/* channels i0..i1 of a category from x on, step apart */
static void line_draw(int row, const LiveRow *r, int i0, int i1, float x, float y, time_t now) {
  const Item *rest[LIVE_CARDS];
  float at[LIVE_CARDS];
  int n = 0;
  for (int i = i0; i <= i1; i++, x += cardW + GAP) {
    if (i >= r->n) { /* its channels on the way */
      if (r->loading) {
        phone_pending();
        ph_box(x, y, cardW, cardH, CARD_R * cardK);
      }
      continue;
    }
    if (touch_pressed(NULL, play_act, row, i)) {
      phone_press_scale(1, x, y, cardW, cardH);
      live_card(&r->items[i], x, y, cardW, cardH, cardK, 1, now);
      gfx_scale_pop();
    } else if (n < LIVE_CARDS) {
      rest[n] = &r->items[i];
      at[n++] = x;
    }
    hit_add_hold(x, y, cardW, cardH, NULL, play_act, hold_act, row, i);
  }
  live_cards(rest, at, n, y, cardW, cardH, cardK, now);
}
static void cards_draw(float top, float bottom, time_t now) {
  float step = cardW + GAP, line = cardH + GAP, y0 = top - V.list.off;
  touch_region(0, top, SB_W, bottom - top, NULL, &V.list);
  if (heroH > 0 && y0 + heroH > top)
    hero_draw(y0, top);
  gfx_clip_push(0, top, SB_W, bottom - top);
  for (int si = 0; si < nsec; si++) {
    const Sec *c = &secs[si];
    LiveRow r;
    float y = y0 + c->y;
    if (y > bottom || y + titleH + c->lines * line < top || !board_live_row(c->row, &r))
      continue;
    if (titleH > 0) {
      char name[96];
      const char *from;
      live_title(T(r.title), name, sizeof name, &from);
      int pr = !V.chip && touch_pressed(NULL, title_act, c->row, 0);
      float x = PH_M, l20 = text_line_height(20);
      x += text_draw(name, x, y, 20, 700, pr ? PH_TXT2 : PH_TXT, -0.2f, (SB_W - 2 * PH_M) * 0.62f, ALIGN_LEFT);
      if (*from)
        x += 8 + text_draw(from, x + 8, y + (l20 - text_line_height(PH_TX_SMALL + 1)) * 0.72f, PH_TX_SMALL + 1, 500,
                           WHITE_A(125), 0, (SB_W - 2 * PH_M) * 0.28f, ALIGN_LEFT);
      if (!V.chip) {
        icon_draw_rot("ph_back", x + 5, y + l20 / 2 - 8, 16, PH_TXT2, gfx_mirrored() ? 0 : 180);
        hit_act(0, y - 8, SB_W, titleH + 8, title_act, c->row, 0);
      }
      y += titleH;
    }
    int total = r.n + (r.loading ? r.n ? 1 : 4 : 0);
    if (V.chip) {
      int l0 = (int)fmaxf(0, (top - y) / line), l1 = (int)fminf((bottom - y) / line, (float)(total - 1) / cols);
      V.seen0[c->row] = l0 * cols;
      V.seen1[c->row] = r.n ? (int)fminf((l1 + 1) * cols - 1, r.n - 1) : 0;
      for (int l = l0; l <= l1; l++)
        line_draw(c->row, &r, l * cols, l * cols + cols - 1, PH_M, y + l * line, now);
    } else {
      Scroller *s = &V.row[c->row];
      touch_region(0, y, SB_W, cardH, s, &V.list);
      scroller_limits(s, 0, total * step - GAP + 2 * PH_M - SB_W);
      keep_along(&r, c->row);
      int i0 = (int)fmaxf(0, (s->off - PH_M) / step), i1 = (int)fminf((s->off + SB_W - PH_M) / step, total - 1);
      V.seen0[c->row] = i0;
      V.seen1[c->row] = r.n ? (int)fminf(i1, r.n - 1) : 0;
      line_draw(c->row, &r, i0, i1, PH_M + i0 * step - s->off, y, now);
    }
    near_end(c);
  }
  gfx_clip_pop();
  scroller_limits(&V.list, 0, list_max());
  keep_place(&V.list);
}
static void waiting(float top, float bottom) { /* no category is known yet */
  phone_pending();
  float w = SB_W - 2 * PH_M;
  hero_waiting(top + 14);
  gfx_clip_push(0, top, SB_W, bottom - top);
  for (float y = top + hero_h(); y < bottom; y += cardH + 54) {
    ph_text(PH_M, y, w * 0.35f, 1, 20, 0, ALIGN_LEFT);
    for (float x = PH_M; x < SB_W; x += cardW + GAP)
      ph_box(x, y + 34, cardW, cardH, CARD_R * cardK);
  }
  gfx_clip_pop();
}
/* the guide's hours to the page */
static float guide_x(float gx, time_t t) {
  return gx + (float)(t - V.base) / 60 * per_min() - V.gx.off;
}
/* a category's channels in the guide, from y down */
static void guide_rows(const Sec *c, const LiveRow *r, float x, float y0, float gx, float right, float top,
                       float bottom, time_t now) {
  float h = guide_h(), gw = right - gx;
  char t0[8];
  if (!r->n) {
    phone_pending();
    for (float y = y0; y < bottom && y < y0 + 8 * h; y += h) {
      ph_box(x, y + 5, G_LOGO_W, G_LOGO_H, 6);
      ph_box(gx, y + 3, gw, h - 6, 8);
    }
    V.seen0[c->row] = V.seen1[c->row] = 0;
    return;
  }
  int first = (int)fmaxf(0, (top - y0) / h);
  V.seen0[c->row] = first;
  for (int i = first; i < r->n; i++) {
    float y = y0 + i * h;
    if (y > bottom)
      break;
    V.seen1[c->row] = i;
    const Item *it = &r->items[i];
    int pr = touch_pressed(NULL, play_act, c->row, i);
    if (pr || !strcmp(it->id, V.last))
      gfx_rrect(x - 8, y + 1, G_LOGO_W + 14, h - 4, 10, pr ? WHITE_A(40) : WHITE_A(18));
    logo_draw(it, x, y + 5, G_LOGO_W, G_LOGO_H, 6);
    text_draw(it->name, x + G_LOGO_W / 2, y + 7 + G_LOGO_H, 11, 600, PH_TXT2, 0, G_LOGO_W + 4, ALIGN_CENTER);
    hit_add_hold(x - 8, y, G_LOGO_W + 16, h, NULL, play_act, hold_act, c->row, i);
    const LiveShow *s;
    int n = livelist_shows(it, now, &s);
    gfx_clip_push(gx, y, gw, h);
    if (!n)
      text_draw(T("No guide for this channel"), gx + 10, y + (h - text_line_height(PH_TX_SMALL + 1)) / 2,
                PH_TX_SMALL + 1, 500, WHITE_A(90), 0, gw - 20, ALIGN_LEFT);
    for (int k = 0; k < n; k++) {
      float a = guide_x(gx, s[k].start), b = guide_x(gx, s[k].stop);
      if (b <= gx + 2 || a >= right)
        continue;
      if (a < gx - 12)
        a = gx - 12; /* (one that began before the edge: its corners are out of sight, its words start at the edge) */
      int live = s[k].start <= now, p2 = touch_pressed(NULL, show_act, AT(c->row, i), k);
      gfx_rrect(a + 1.5f, y + 3, b - a - 3, h - 6, 8, p2 ? WHITE_A(70) : live ? WHITE_A(42) : WHITE_A(20));
      float tx = fmaxf(a, gx) + 9, tw = b - 7 - tx;
      if (tw > 20) {
        float l1 = text_line_height(PH_TX_SMALL + 1), ty = y + (h - l1 - text_line_height(11) - 2) / 2;
        text_draw(s[k].title, tx, ty, PH_TX_SMALL + 1, 600, live ? PH_TXT : RGBA(0xf2, 0xf1, 0xf6, 215), 0, tw,
                  ALIGN_LEFT);
        live_hhmm(s[k].start, t0, sizeof t0);
        text_draw(t0, tx, ty + l1 + 2, 11, 500, PH_TXT2, 0, tw, ALIGN_LEFT);
      }
      hit_act(a, y, b - a, h, show_act, AT(c->row, i), k);
    }
    gfx_clip_pop();
  }
  near_end(c);
}
static void guide_draw(float x, float w, float top, float bottom, time_t now) {
  float h = guide_h(), pm = per_min(), gx = x + G_LOGO_W + 10, right = x + w + PH_M, gw = right - gx,
        rows = top + G_TIMES, off = V.gx.off;
  touch_region(x - PH_M, top, right - x + PH_M, bottom - top, &V.gx, &V.gy);
  /* the hours, over a line down from each */
  gfx_clip_push(gx, top, gw, bottom - top);
  char t0[8];
  for (time_t t = V.base; t <= V.base + G_HOURS * 3600; t += G_STEP) {
    float tx = guide_x(gx, t);
    if (tx > right)
      break;
    if (tx < gx - 60)
      continue;
    live_hhmm(t, t0, sizeof t0);
    text_draw(t0, tx + 6, top + (G_TIMES - text_line_height(PH_TX_SMALL)) / 2, PH_TX_SMALL, 600, PH_TXT2, 0, 0,
              ALIGN_LEFT);
    gfx_rect(tx, top + 8, 1, bottom - top - 8, WHITE_A(20));
  }
  gfx_clip_pop();
  float nx = guide_x(gx, now); /* under the shows, as on the TV: their words stay clear */
  if (nx >= gx && nx < right) {
    gfx_rect(nx - 1, rows - 6, 2, bottom - rows + 6, ACC | 0xff000000u);
    gfx_circle(nx, rows - 6, 4, ACC | 0xff000000u);
  }
  if (off > 24) { /* dragged away from now: the way back */
    const char *w1 = T("Now");
    int pr = touch_pressed(NULL, now_act, 0, 0);
    gfx_rrect(x, top + 4, G_LOGO_W, 24, 12, pr ? WHITE_A(90) : WHITE_A(46));
    text_draw(w1, x + G_LOGO_W / 2, top + 16 - text_line_height(PH_TX_SMALL) / 2.0f, PH_TX_SMALL, 700, PH_TXT, 0,
              G_LOGO_W - 10, ALIGN_CENTER);
    hit_act(x - 8, top - 6, G_LOGO_W + 16, PH_TOUCH, now_act, 0, 0);
  }
  gfx_clip_push(x - PH_M, rows, right - x + PH_M, bottom - rows);
  float y = rows - V.gy.off, tall = 0;
  for (int si = 0; si < nsec; si++) { /* (more than one: two playlists with a category of one name) */
    LiveRow r;
    if (!board_live_row(secs[si].row, &r))
      continue;
    int n = r.n ? r.n : r.loading ? 8 : 0;
    if (y < bottom && y + n * h > rows)
      guide_rows(&secs[si], &r, x, y, gx, right, rows, bottom, now);
    y += n * h;
    tall += n * h;
  }
  gfx_clip_pop();
  scroller_limits(&V.gx, 0, G_HOURS * 60 * pm - gw);
  scroller_limits(&V.gy, 0, tall + 12 - (bottom - rows));
  keep_place(&V.gy);
}
void phone_live_draw(void) {
  int m = ph_mirror_begin();
  if (player_live()) /* (as Home: a video may show through behind) */
    gfx_rect(0, 0, SB_W, SB_H, PAGE);
  make();
  for (int i = 0; i < NCAT; i++)
    V.seen0[i] = 0, V.seen1[i] = -1;
  time_t now = time(NULL);
  float top = head_h(), bottom = phone_bottom(), w = SB_W - 2 * PH_M;
  if (nsec) {
    if (V.cats)
      cats_draw(PH_M, phone_is_tablet() ? 420 : w, top, bottom);
    else if (V.view == V_GUIDE)
      guide_draw(PH_M, w, top, bottom, now);
    else
      cards_draw(top, bottom, now);
  } else if (board_live_nothing())
    text_draw(T("No live channels"), SB_W / 2, top + 100, PH_TX_ROW + 5, 700, PH_TXT, 0, w, ALIGN_CENTER);
  else
    waiting(top, bottom);
  bar_draw(nsec > 0);
  if (nsec)
    chips_draw();
  float pulled = V.view == V_CARDS && V.list.drag ? -V.list.off / PH_PULL : 0;
  if (V.refreshAt > 0 || pulled > 0.05f)
    phone_pull_draw(top + 10 + 30 * (V.refreshAt > 0 || pulled > 1 ? 1 : pulled), V.refreshAt > 0 ? 1 : pulled,
                    V.refreshAt > 0);
  ph_mirror_end(m);
}

/* ---- a channel's page (phone_detail.c): its words, its shows to come and the others of its category ---- */
#define NPG 24
static struct {
  char id[64];
  unsigned stamp;
  int n, told; /* its shows; one of them has a story */
  LiveShow s[NPG];
  char desc[NPG][240];
  int row, col; /* where it is among the rows (-1: not there) */
  double next, at;
  Scroller guide, more;
  int fresh; /* the others are to start after it */
  int seen0, seen1, seenN; /* those in view, and when they ask for their details */
  double askAt;
} C = { .row = -1 };
void phone_channel_tick(float dt) {
  scroller_tick(&C.guide, dt);
  scroller_tick(&C.more, dt);
  if (C.askAt > 0)
    touch_note_moving(); /* (a frame to ask in) */
}
static void channel_make(const Item *it, time_t now) {
  if (strcmp(C.id, it->id)) {
    memset(&C, 0, sizeof C);
    snprintf(C.id, sizeof C.id, "%s", it->id);
    C.row = -1;
    C.at = app_now();
    C.fresh = 1;
  }
  unsigned st = ((unsigned)(now / 60) * 2654435761u ^ iptv_generation() * 31 ^ sb_meta_version()) | 1;
  if (st != C.stamp) {
    C.stamp = st;
    C.n = live_fill_shows(it, now, C.s, NPG);
    C.told = 0;
    for (int i = 0; i < C.n; i++) {
      livepage_desc(it, &C.s[i], C.desc[i], sizeof C.desc[i]);
      C.told |= C.desc[i][0] != 0;
    }
  }
  const Item *p = item_at(C.row, C.col);
  if ((p && !strcmp(p->id, it->id)) || app_now() < C.next)
    return;
  C.next = app_now() + 0.5;
  if (!board_live_find(it->id, &C.row, &C.col))
    C.row = -1;
}
float phone_channel_head(const Item *it, float x, float y, float w, float off) {
  LiveRow r = { 0 };
  channel_make(it, time(NULL));
  int has = C.row >= 0 && board_live_row(C.row, &r);
  far_draw(it, y - 6, 170, fmaxf(0, 1 - fmaxf(0, off) / 200), C.at);
  return words_draw(it, has ? T(r.title) : "", has ? r.fav : iptv_is_id(it->id), x, y, w,
                    T("No guide for this channel"));
}
float phone_channel_buttons(float x, float y, float w, HitFn watch, HitFn fav, int on, HitFn streams) {
  float bw = watch_w(w, 2);
  phone_button(T("Watch live"), "play", x, y, bw, 48, 1, watch, 0, 0);
  square_button(on ? "lt_star" : "g_star", x + bw + 10, y, fav, 0, 0);
  square_button("p_src", x + bw + 10 + FAV_W + 10, y, streams, 0, 0);
  return y + 48;
}
/* a show: when, what, and what the guide says of it */
static void show_card(int i, float x, float y, float w, float h, time_t now) {
  const LiveShow *s = &C.s[i];
  int live = s->start <= now, next = !live && (i == 0 || C.s[i - 1].start <= now), small = PH_TX_SMALL + 1;
  float tx = x + 14, tw = w - 28, ty = y + 12, lh = text_line_height(small), th = lh + 8;
  gfx_rrect_v(x, y, w, h, 12, live ? RGB(0x32, 0x32, 0x37) : RGB(0x26, 0x26, 0x2a), RGB(0x1b, 0x1b, 0x1e));
  gfx_ring(x, y, w, h, 12, 1, WHITE_A(live ? 34 : 18));
  char t0[8], t1[8], line[64], rt[32];
  const char *tag = live ? T("On now") : next ? T("Up next") : live_day_tag(s->start, now);
  if (tag) {
    float gw = text_width(tag, small, 650, 0) + 18;
    gfx_rrect(tx, ty, gw, th, th / 2, live ? RED : WHITE_A(30));
    text_draw(tag, tx + gw / 2, ty + 4, small, 650, WHITE_A(live ? 255 : 220), 0, 0, ALIGN_CENTER);
    tx += gw + 10;
  }
  live_hhmm(s->start, t0, sizeof t0);
  live_hhmm(s->stop, t1, sizeof t1);
  snprintf(line, sizeof line, "%s \xe2\x80\x93 %s", t0, t1);
  text_draw(line, tx, ty + 4, small, 600, WHITE_A(205), 0, x + w - 14 - tx, ALIGN_LEFT);
  tx = x + 14;
  ty += th + 8;
  lh = text_line_height(PH_TX_BODY + 2);
  int n = text_draw_wrapped(s->title, tx, ty, tw, 2, PH_TX_BODY + 2, 650, PH_TXT, 0, ALIGN_LEFT, lh);
  ty += (n < 1 ? 1 : n) * lh + 3;
  if (C.desc[i][0])
    text_draw_wrapped(C.desc[i], tx, ty, tw, n > 1 ? 2 : 3, small, 400, PH_TXT2, 0, ALIGN_LEFT,
                      text_line_height(small));
  int left = (int)(((live ? s->stop - now : s->stop - s->start) + 59) / 60);
  sb_fmt_runtime(left < 1 ? 1 : left, rt, sizeof rt);
  lh = text_line_height(PH_TX_SMALL);
  float by = y + h - 11 - lh;
  if (live) {
    const char *l = T1("{t} left", "t", rt);
    float lw = text_width(l, PH_TX_SMALL, 500, 0);
    live_bar(tx, by + lh / 2 - 2, tw - lw - 12, 4, live_progress(s->start, s->stop, now), WHITE_A(46), WHITE_A(235));
    text_draw(l, tx + tw - lw, by, PH_TX_SMALL, 500, PH_TXT2, 0, 0, ALIGN_LEFT);
  } else
    text_draw(rt, tx, by, PH_TX_SMALL, 500, WHITE_A(130), 0, 0, ALIGN_LEFT);
}
static float below_title(const char *name, const char *from, float x, float y) {
  float w = SB_W - 2 * x, l20 = text_line_height(20);
  x += text_draw(name, x, y, 20, 700, PH_TXT, -0.2f, w * 0.62f, ALIGN_LEFT) + 8;
  if (*from)
    text_draw(from, x, y + (l20 - text_line_height(PH_TX_SMALL + 1)) * 0.72f, PH_TX_SMALL + 1, 500, WHITE_A(125), 0,
              w * 0.35f, ALIGN_LEFT);
  return y + l20 + 10;
}
float phone_channel_below(float x, float y, float bottom, Scroller *page) {
  time_t now = time(NULL);
  if (C.n) {
    y = below_title(T("Programme guide"), "", x, y);
    int small = PH_TX_SMALL + 1;
    float w = fminf(300, SB_W * 0.7f), step = w + GAP,
          h = 12 + text_line_height(small) + 16 + 2 * text_line_height(PH_TX_BODY + 2) + 3 +
              (C.told ? 2 * text_line_height(small) : 0) + 10 + text_line_height(PH_TX_SMALL) + 11;
    if (y < bottom && y + h > 0) {
      touch_region(0, y, SB_W, h, &C.guide, page);
      for (int i = (int)fmaxf(0, (C.guide.off - x) / step); i < C.n; i++) {
        float cx = x + i * step - C.guide.off;
        if (cx > SB_W)
          break;
        show_card(i, cx, y, w, h, now);
      }
    }
    scroller_limits(&C.guide, 0, C.n * step - GAP + 2 * x - SB_W);
    y += h + SEC_GAP;
  }
  LiveRow r;
  if (C.row < 0 || !board_live_row(C.row, &r) || r.n < 2)
    return y;
  /* its category, from the channel after it on */
  char name[96];
  const char *from;
  live_title(T(r.title), name, sizeof name, &from);
  y = below_title(name, from, x, y);
  row_cards();
  float step = cardW + GAP;
  int total = r.n + (r.loading ? 1 : 0);
  scroller_limits(&C.more, 0, total * step - GAP + 2 * x - SB_W);
  if (C.fresh) {
    C.fresh = 0;
    scroller_set(&C.more, fminf((C.col + 1) * step, C.more.max));
  }
  if (y < bottom && y + cardH > 0) {
    touch_region(0, y, SB_W, cardH, &C.more, page);
    int i0 = (int)fmaxf(0, (C.more.off - x) / step), i1 = (int)fminf((C.more.off + SB_W - x) / step, total - 1);
    line_draw(C.row, &r, i0, i1, x + i0 * step - C.more.off, y, now);
    if (i1 >= r.n - 8)
      board_live_more(C.row, i1);
    if (i0 != C.seen0 || i1 != C.seen1 || r.n != C.seenN) {
      C.seen0 = i0;
      C.seen1 = i1;
      C.seenN = r.n;
      C.askAt = app_now() + 0.25;
    } else if (C.askAt > 0 && app_now() >= C.askAt) { /* at rest: an addon's channels ask for what is on */
      C.askAt = 0;
      board_live_seen(C.row, i0, i1);
    }
  }
  return y + cardH + 10;
}
