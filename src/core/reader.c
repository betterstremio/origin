#include "core/reader.h"
#include "platform/plat.h"
#if SB_READER_ITEMS
#include "core/a11y.h"
#include "core/app.h"
#include "core/form.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/touch.h"
#include "screens/player.h"
#include "ui/gfx.h"
#include "ui/icon.h"
#include "ui/text.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- what a frame drew ---- */
#define MAXWORDS 400
#define MAXICONS 200
#define MAXOWN 40
#define MAXITEMS 200
#define MAXHITS 512
#define NEAR_SIDE 60 /* how far off the side words can be and still name what shows an end of itself */
typedef struct {
  float x, y, w, h;
  int at; /* how many targets were registered when it was drawn */
  int s; /* its words in the pool */
  int off; /* drawn beyond the side of the screen: only for the target it is in, which shows an end of itself */
} Word;
typedef struct {
  float x, y, w, h;
  int at;
  const char *name;
} Icon;
typedef struct {
  float x, y, w, h;
  int at, s, flags;
} Own;
static Word words[MAXWORDS];
static Icon icons[MAXICONS];
static Own own[MAXOWN];
static char pool[32768];
static int nwords, nicons, nown, npool;
static int nameOf[MAXHITS]; /* a target's own name in the pool, 0: none */
static unsigned char chosen[MAXHITS];
static int noting; /* between reader_begin and reader_end, with a reader */
static int wordsTap, hushed;
static void (*adjust)(int dir);

int reader_on(void) {
  return form_touch() && a11y_on();
}
int reader_film(void) {
  return player_open();
}
void reader_say(const char *words) {
  if (words && *words && reader_on())
    plat_announce(words);
}
static int keep(const char *s) {
  size_t n = strlen(s) + 1;
  if (npool + n > sizeof pool)
    return 0;
  memcpy(pool + npool, s, n);
  npool += (int)n;
  return npool - (int)n;
}
/* the rectangle as it is seen: the transform, the mirror and the clip. 0: nothing of it is */
static int seen(float *x, float *y, float *w, float *h) {
  float x0 = *x, y0 = *y, x1 = *x + *w, y1 = *y + *h, cx, cy, cw, ch;
  gfx_xform_point(&x0, &y0);
  gfx_xform_point(&x1, &y1);
  gfx_mirror_span(&x0, &x1);
  if (gfx_clip_get(&cx, &cy, &cw, &ch)) {
    x0 = fmaxf(x0, cx);
    y0 = fmaxf(y0, cy);
    x1 = fminf(x1, cx + cw);
    y1 = fminf(y1, cy + ch);
  }
  x0 = fmaxf(x0, 0);
  y0 = fmaxf(y0, 0);
  x1 = fminf(x1, SB_W);
  y1 = fminf(y1, SB_H);
  if (x1 - x0 < 1 || y1 - y0 < 1)
    return 0;
  *x = x0;
  *y = y0;
  *w = x1 - x0;
  *h = y1 - y0;
  return 1;
}
static void note_word(const char *s, float x, float y, float w, float h, uint32_t color) {
  if (!noting || hushed || nwords >= MAXWORDS || (color >> 24) * gfx_opacity_now() < 40)
    return;
  int off = !seen(&x, &y, &w, &h);
  if (off) {
    float x1 = x + w;
    y += h / 2;
    gfx_xform_point(&x, &y);
    float y1 = y;
    gfx_xform_point(&x1, &y1);
    gfx_mirror_span(&x, &x1);
    if (y < 0 || y >= SB_H || x > SB_W + NEAR_SIDE || x1 < -NEAR_SIDE || (x1 > 0 && x < SB_W))
      return;
    x = x1 <= 0 ? 0 : SB_W - 1;
    w = h = 0;
  }
  int at = keep(s);
  if (at)
    words[nwords++] = (Word){ x, y, w, h, hit_count(), at, off };
}
void reader_word(const char *s, float x, float y, float w, float h) {
  note_word(s, x, y, w, h, 0xffffffffu);
}
static void note_icon(const char *name, float x, float y, float size, uint32_t color) {
  float w = size, h = size;
  if (!noting || nicons >= MAXICONS || (color >> 24) * gfx_opacity_now() < 30)
    return;
  if (seen(&x, &y, &w, &h))
    icons[nicons++] = (Icon){ x, y, w, h, hit_count(), name };
}
static void forget(void) {
  nwords = nicons = nown = 0;
  npool = 1; /* (0 is "none") */
  pool[0] = 0;
  wordsTap = 0;
  adjust = NULL;
  memset(nameOf, 0, sizeof nameOf);
  memset(chosen, 0, sizeof chosen);
}
/* targets dropped (a page drawn only to be seen leaving): what was drawn with them goes too */
static void trimmed(int to) {
  while (nwords && words[nwords - 1].at > to)
    nwords--;
  while (nicons && icons[nicons - 1].at > to)
    nicons--;
  for (int i = to; i < MAXHITS; i++)
    nameOf[i] = chosen[i] = 0;
}
void reader_begin(void) {
  noting = reader_on();
  text_seen = noting ? note_word : NULL;
  icon_seen = noting ? note_icon : NULL;
  hit_began = noting ? forget : NULL;
  hit_trimmed = noting ? trimmed : NULL;
  if (noting)
    forget();
}
void reader_name(const char *name) {
  int i = hit_count() - 1;
  if (noting && i >= 0 && i < MAXHITS && name && *name)
    nameOf[i] = keep(name);
}
void reader_chosen(int on) {
  int i = hit_count() - 1;
  if (noting && i >= 0 && i < MAXHITS)
    chosen[i] = on != 0;
}
void reader_item(float x, float y, float w, float h, const char *label, int flags) {
  if (noting && nown < MAXOWN && label && *label && seen(&x, &y, &w, &h))
    own[nown++] = (Own){ x, y, w, h, hit_count(), keep(label), flags };
}
void reader_adjust(void (*fn)(int dir)) {
  adjust = fn;
}
void reader_words_tap(void) {
  wordsTap = 1;
}
void reader_hush(int on) {
  hushed = on;
}
void reader_alone(void) {
  nwords = nown = 0;
}

/* ---- the list ---- */
static ReadItem items[MAXITEMS]; /* what the platform reads (under the lock) */
static int nitems;
static ReadItem now[MAXITEMS];
static int nnow;
static unsigned lastId;
static SDL_mutex *lock;
static Uint32 builtAt;

/* a button that shows only an icon is called by what the icon stands for */
static const char *icon_word(const char *n) {
  static const struct {
    const char *icon, *word;
  } W[] = {
    { "ph_back", "Back" },
    { "ph_close", "Close" },
    { "ph_search", "Search" },
    { "nav_search", "Search" },
    { "search_box", "Search" },
    { "chip_search", "Search" },
    { "nav_set", "Settings" },
    { "chip_set", "Settings" },
    { "ph_more", "More options" },
    { "lib_sort", "Sort by" },
    { "refresh", "Try again" },
    { "ph_download", "Download" },
    { "ph_info", "Details" },
    { "info", "Details" },
    { "reviews", "Reviews" },
    { "trailer", "Trailer" },
    { "play", "Play" },
    { "p_play", "Play" },
    { "p_pause", "Pause" },
    { "ph_pip", "Picture in Picture" },
    { "p_lock", "Lock" },
    { "backspace", "Delete" },
    { "lt_guide", "TV guide" },
    { "ph_guide", "TV guide" },
    { "ph_list", "Categories" },
    { "lt_star", "Favorites" },
    { "nav_live", "Live TV" },
    { "g_heart", "Support the project" },
  };
  for (size_t i = 0; i < sizeof W / sizeof *W; i++)
    if (!strcmp(W[i].icon, n))
      return T(W[i].word);
  return NULL;
}
static int has(float x, float y, float w, float h, float px, float py) {
  return px >= x && px < x + w && py >= y && py < y + h;
}
static int hit_has(const Hit *t, float x, float y) {
  return has(t->x, t->y, t->w, t->h, x, y);
}
/* the glass behind a sheet or a question: a target as large as the screen, that closes it */
static int is_back(const Hit *t) {
  return !t->shield && t->w > SB_W * 0.95f && t->h > SB_H * 0.9f;
}
static int hit_top(float x, float y) {
  for (int i = hit_count() - 1; i >= 0; i--)
    if (hit_has(hit_get(i), x, y))
      return i;
  return -1;
}
/* what lies under a sheet, a bar or a question, drawn before it, is not seen */
static int covered(float x, float y, int at) {
  for (int i = hit_count() - 1; i >= at; i--) {
    const Hit *t = hit_get(i);
    if ((t->shield || is_back(t)) && hit_has(t, x, y))
      return 1;
  }
  return 0;
}
/* whose words these are: drawn just before their target was registered (the first one after them that lies there), or
   on top of it. -1: nobody's */
static int owner(float x, float y, int at) {
  int n = hit_count();
  for (int i = at; i < n; i++)
    if (hit_has(hit_get(i), x, y))
      return i;
  for (int i = at < n ? at - 1 : n - 1; i >= 0; i--)
    if (hit_has(hit_get(i), x, y))
      return i;
  return -1;
}
static int own_at(float x, float y) {
  for (int i = nown - 1; i >= 0; i--)
    if (has(own[i].x, own[i].y, own[i].w, own[i].h, x, y))
      return i;
  return -1;
}
static void add_words(char *to, size_t cap, const char *s) {
  size_t n = strlen(to), k = strlen(s);
  while (k && s[k - 1] == ' ')
    k--;
  if (!k)
    return;
  if (n && n + 2 < cap) {
    strcpy(to + n, ", ");
    n += 2;
  }
  if (n + k >= cap) { /* cut at a character's start: half a character is no valid UTF-8 */
    k = cap - 1 - n;
    while (k && ((unsigned char)s[k] & 0xC0) == 0x80)
      k--;
  }
  memcpy(to + n, s, k);
  to[n + k] = 0;
}
/* signs with nothing to say ("·", "•", "|") */
static int mute(const char *s) {
  for (; *s; s++)
    if ((unsigned char)*s >= 0xC3 || (*s >= '0' && *s <= '9') || ((*s | 32) >= 'a' && (*s | 32) <= 'z'))
      return 0;
  return 1;
}
static ReadItem *put(float x, float y, float w, float h, int flags) {
  if (nnow >= MAXITEMS)
    return NULL;
  ReadItem *r = &now[nnow++];
  memset(r, 0, sizeof *r);
  r->x = x;
  r->y = y;
  r->w = w;
  r->h = h;
  r->tx = x + w / 2;
  r->ty = y + h / 2;
  r->flags = flags;
  return r;
}
/* a point where the target is the topmost one, its middle first. 0: another covers it */
static int reach(int i, float *px, float *py) {
  const Hit *t = hit_get(i);
  static const float at[] = { .5f, .25f, .75f, .1f, .9f };
  for (int b = 0; b < 5; b++)
    for (int a = 0; a < 5; a++) {
      float x = t->x + t->w * at[a], y = t->y + t->h * at[b];
      if (x < 0 || y < 0 || x >= SB_W || y >= SB_H || hit_top(x, y) != i)
        continue;
      *px = x;
      *py = y;
      return 1;
    }
  return 0;
}
/* reading order: a line is what stands beside the highest thing left, and goes from its start to its end */
static void in_order(void) {
  int rtl = app_rtl();
  for (int i = 0; i < nnow;) {
    int top = i;
    for (int j = i + 1; j < nnow; j++)
      if (now[j].y < now[top].y)
        top = j;
    float y0 = now[top].y, y1 = y0 + now[top].h;
    int end = i;
    for (int j = i; j < nnow; j++) {
      float m = now[j].y + now[j].h / 2;
      if (j == top || (m >= y0 && m < y1)) {
        ReadItem t = now[end];
        now[end] = now[j];
        now[j] = t;
        if (top == end)
          top = j;
        end++;
      }
    }
    for (int a = i + 1; a < end; a++)
      for (int b = a; b > i; b--) {
        ReadItem *p = &now[b - 1], *q = &now[b];
        float d = rtl ? (q->x + q->w) - (p->x + p->w) : p->x - q->x;
        if (d < -2 || (d <= 2 && p->y <= q->y))
          break;
        ReadItem t = *p;
        *p = *q;
        *q = t;
      }
    i = end;
  }
}
/* the numbers: what was there in the last list keeps its own, so the reader stays on it while a page scrolls or a clock
   goes on. First the same target or the same words, the nearest of them; then what stands in the same place */
static void number(void) {
  static unsigned char used[MAXITEMS];
  memset(used, 0, sizeof used);
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < nnow; i++) {
      ReadItem *n = &now[i];
      if (n->id)
        continue;
      int best = -1;
      float bd = 1e9f;
      for (int j = 0; j < nitems; j++) {
        const ReadItem *o = &items[j];
        if (used[j] || (n->act != o->act || n->focus != o->focus) ||
            ((n->act || n->focus) && (n->a != o->a || n->b != o->b)))
          continue;
        float d = fabsf(n->x - o->x) + fabsf(n->y - o->y);
        if (pass == 0 ? strcmp(n->label, o->label) != 0 : d > 12 && !n->act && !n->focus)
          continue;
        if (d < bd) {
          bd = d;
          best = j;
        }
      }
      if (best >= 0) {
        used[best] = 1;
        n->id = items[best].id;
      }
    }
  for (int i = 0; i < nnow; i++)
    if (!now[i].id)
      now[i].id = ++lastId;
}
static void build(void) {
  ReadItem close; /* the glass beside a sheet: after all that is on the sheet */
  int hasClose = 0;
  static int of[MAXWORDS]; /* the target a line of words belongs to, -1: none, -2: not seen */
  int nh = hit_count();
  nnow = 0;
  for (int i = 0; i < nwords; i++) {
    const Word *w = &words[i];
    float x = w->x + w->w / 2, y = w->y + w->h / 2;
    int t = owner(x, y, w->at);
    of[i] = covered(x, y, w->at) || mute(pool + w->s)            ? -2
            : t < 0 || hit_get(t)->shield || is_back(hit_get(t)) ? -1
                                                                 : t;
    if (w->off && (w->at >= nh || of[i] != w->at))
      of[i] = -2;
    int o = own_at(x, y);
    if (o >= 0 && own[o].at >= t)
      of[i] = -2; /* (the control says its own) */
  }
  for (int i = 0; i < nh && i < MAXHITS; i++) {
    const Hit *t = hit_get(i);
    float px, py;
    if (t->shield || (!t->act && !t->focus) || t->w < 8 || t->h < 8 || !reach(i, &px, &py))
      continue;
    float x0 = fmaxf(t->x, 0), y0 = fmaxf(t->y, 0), x1 = fminf(t->x + t->w, SB_W), y1 = fminf(t->y + t->h, SB_H);
    char label[sizeof now[0].label] = "";
    int on = chosen[i];
    if (nameOf[i])
      add_words(label, sizeof label, pool + nameOf[i]);
    for (int k = 0; k < nwords; k++)
      /* (a poster's name, and the same under it; a profile's letter) */
      if (of[k] == i && !strstr(label, pool + words[k].s) && !(nameOf[i] && !pool[words[k].s + 1]))
        add_words(label, sizeof label, pool + words[k].s);
    for (int k = 0; k < nicons; k++) {
      float x = icons[k].x + icons[k].w / 2, y = icons[k].y + icons[k].h / 2;
      if (!hit_has(t, x, y) || hit_top(x, y) != i || covered(x, y, icons[k].at))
        continue;
      const char *w = label[0] ? NULL : icon_word(icons[k].name);
      if (!strcmp(icons[k].name, "check") && t->h > 72) /* a card's corner; on a button or a row: this one is on */
        add_words(label, sizeof label, T("Marked as watched"));
      else if (!strcmp(icons[k].name, "check"))
        on = 1;
      else if (w)
        add_words(label, sizeof label, w);
    }
    if (is_back(t)) { /* only the glass beside the sheet, and after all that is on it */
      if (!label[0])
        add_words(label, sizeof label, T("Close"));
      for (int k = i + 1; k < nh; k++) {
        const Hit *s = hit_get(k);
        if (!s->shield || s->w < SB_W * 0.3f)
          continue;
        if (s->y >= SB_H - (s->y + s->h))
          y1 = fminf(y1, s->y);
        else
          y0 = fmaxf(y0, s->y + s->h);
        break;
      }
      if (y1 - y0 < 8 || !has(x0, y0, x1 - x0, y1 - y0, px, py))
        continue;
    }
    /* two targets for one thing (a title's art and the words under it): once */
    int twice = 0;
    for (int k = 0; k < nnow && !twice; k++)
      twice = now[k].act == t->act && now[k].focus == t->focus && now[k].a == t->a && now[k].b == t->b &&
              (!label[0] || !strcmp(now[k].label, label));
    if (twice)
      continue;
    ReadItem *r = put(x0, y0, x1 - x0, y1 - y0,
                      READ_BUTTON | (on ? READ_ON : 0) | (t->hold ? READ_HOLD : 0) | (t->text ? READ_FIELD : 0));
    if (!r)
      break;
    r->tx = px;
    r->ty = py;
    r->act = t->act;
    r->focus = t->focus;
    r->a = t->a;
    r->b = t->b;
    snprintf(r->label, sizeof r->label, "%s", label);
    if (is_back(t)) {
      close = *r;
      hasClose = 1;
      nnow--;
    }
  }
  for (int i = 0; i < nnow; i++) /* (what closes a sheet beside it, and its cross: the one with a name) */
    for (int k = 0; k < nnow && !now[i].label[0]; k++)
      if (now[k].label[0] && now[k].act == now[i].act && now[k].focus == now[i].focus && now[k].a == now[i].a &&
          now[k].b == now[i].b) {
        memmove(&now[i], &now[i + 1], (--nnow - i) * sizeof *now);
        i--;
        break;
      }
  for (int i = 0; i < nown; i++) {
    if (covered(own[i].x + own[i].w / 2, own[i].y + own[i].h / 2, own[i].at))
      continue;
    ReadItem *r = put(own[i].x, own[i].y, own[i].w, own[i].h, own[i].flags);
    if (r)
      snprintf(r->label, sizeof r->label, "%s", pool + own[i].s);
  }
  for (int i = 0; i < nwords; i++) {
    if (of[i] != -1)
      continue;
    ReadItem *r = put(words[i].x, words[i].y, words[i].w, words[i].h, wordsTap ? READ_BUTTON : 0);
    if (r)
      add_words(r->label, sizeof r->label, pool + words[i].s);
  }
  in_order();
  if (hasClose && nnow < MAXITEMS)
    now[nnow++] = close;
  number();
}

/* ---- what the person does ---- */
typedef struct {
  int what, dir;
  unsigned id;
} Do;
static Do todo[16];
static int ntodo;
static int item_by(unsigned id, ReadItem *out) {
  for (int i = 0; id && i < nitems; i++)
    if (items[i].id == id) {
      *out = items[i];
      return 1;
    }
  return 0;
}
/* a bar or a button that stands over the page does not scroll with it: a shield smaller than the list is under it */
static int stands(float x, float y, float regH) {
  for (int i = hit_count() - 1; i >= 0; i--) {
    const Hit *t = hit_get(i);
    if (t->shield && hit_has(t, x, y))
      return t->h < regH * 0.9f;
  }
  return 0;
}
/* the reader came to an item near a list's edge: the list goes on until it stands well inside, and what comes after it
   is drawn and can be gone to next */
static void bring_in(const ReadItem *r) {
  float cx = r->x + r->w / 2, cy = r->y + r->h / 2;
  for (int ax = 0; ax < 2; ax++) {
    ScrollAt s;
    if (!touch_scroller_at(cx, cy, ax, &s) || (ax && stands(cx, cy, s.h)))
      continue;
    float lo = ax ? s.y : s.x, len = ax ? s.h : s.w, at = ((ax ? cy : cx) - lo) / len;
    if (len < 1 || (at >= 0.25f && at <= 0.7f))
      continue;
    float by = (at - (at < 0.25f ? 0.55f : 0.4f)) * len;
    if (s.flip)
      by = -by;
    float to = fminf(s.s->max, fmaxf(s.s->min, s.s->off + by));
    if (fabsf(to - s.s->off) > 2)
      scroller_to(s.s, to);
  }
}
/* three fingers: the largest list on the screen goes a page on */
static void page_on(int dir) {
  int ax = dir < 2;
  ScrollAt s, best = { 0 };
  for (int i = 1; i < 10; i++)
    if (touch_scroller_at(SB_W / 2, SB_H * i / 10.0f, ax, &s) && s.w * s.h > best.w * best.h)
      best = s;
  if (!best.s)
    return;
  float by = (ax ? best.h : best.w) * 0.8f * (dir == 0 || dir == 2 ? 1 : -1);
  if (best.flip)
    by = -by;
  scroller_to(best.s, fminf(best.s->max, fmaxf(best.s->min, best.s->off + by)));
}
static void done(const Do *d) {
  ReadItem r = { 0 };
  switch (d->what) {
  case READ_DO_BACK:
    if (player_open())
      player_reader_back();
    else
      app_back();
    return;
  case READ_DO_PLAY:
    if (player_open()) {
      app_key(K_PLAYPAUSE, 1, 0);
      app_key(K_PLAYPAUSE, 0, 0);
    }
    return;
  case READ_DO_SCROLL:
    page_on(d->dir);
    return;
  }
  if (!item_by(d->id, &r))
    return;
  if (d->what == READ_DO_SEEN) {
    if (player_open())
      player_reader_seen(r.tx, r.ty);
    else
      bring_in(&r);
  } else if (d->what == READ_DO_HOLD)
    touch_hold_at(r.tx, r.ty);
  else if (d->what == READ_DO_UP || d->what == READ_DO_DOWN) {
    if (adjust)
      adjust(d->what == READ_DO_UP ? 1 : -1);
  } else if (r.flags & READ_BUTTON) {
    touch_evt_ms = SDL_GetTicks();
    touch_down(r.tx, r.ty);
    touch_up(r.tx, r.ty);
  }
}
void reader_do(int what, unsigned id, int dir) {
  if (!lock)
    return;
  SDL_LockMutex(lock);
  if (ntodo < (int)(sizeof todo / sizeof *todo))
    todo[ntodo++] = (Do){ what, dir, id };
  SDL_UnlockMutex(lock);
  SDL_Event e = { .type = SDL_USEREVENT }; /* (a page at rest waits for an event) */
  SDL_PushEvent(&e);
}
void reader_do_named(int what, const char *label) {
  unsigned id = 0;
  for (int i = 0; i < nitems && !id; i++)
    if (*label && !strncmp(items[i].label, label, strlen(label)))
      id = items[i].id;
  fprintf(stderr, "[reader] do %d on %u \"%s\"\n", what, id, label);
  reader_do(what, id, what == READ_DO_SCROLL ? atoi(label) : 0);
}
void reader_tick(void) {
  if (!lock)
    return;
  Do d[sizeof todo / sizeof *todo];
  SDL_LockMutex(lock);
  int n = ntodo;
  memcpy(d, todo, sizeof d);
  ntodo = 0;
  SDL_UnlockMutex(lock);
  for (int i = 0; i < n; i++)
    done(&d[i]);
}
int reader_items(ReadItem *out, int cap) {
  if (!lock)
    return 0;
  SDL_LockMutex(lock);
  int n = nitems < cap ? nitems : cap;
  memcpy(out, items, n * sizeof *out);
  SDL_UnlockMutex(lock);
  return n;
}

static void dump(void) {
  fprintf(stderr, "[reader] %d on the screen\n", nitems);
  for (int i = 0; i < nitems; i++) {
    const ReadItem *r = &items[i];
    fprintf(stderr, "[reader] %3u %4.0f,%4.0f %4.0fx%-4.0f %s%s%s%s%s \"%s\"\n", r->id, r->x, r->y, r->w, r->h,
            r->flags & READ_BUTTON ? "button" : "text", r->flags & READ_ON ? " on" : "",
            r->flags & READ_HOLD ? " hold" : "", r->flags & READ_ADJUST ? " adjust" : "",
            r->flags & READ_FIELD ? " field" : "", r->label);
  }
}
/* 0: the same; 1: things moved or read otherwise; 2: things came or went; 3: another page */
static int changed(void) {
  int kept = 0, same = nnow == nitems;
  for (int i = 0; i < nnow; i++)
    for (int j = 0; j < nitems; j++)
      if (now[i].id == items[j].id) {
        kept++;
        break;
      }
  if (kept < nnow || kept < nitems)
    return kept * 3 < nitems || (!nitems && nnow) ? 3 : 2;
  for (int i = 0; same && i < nnow; i++)
    same = !memcmp(&now[i], &items[i], sizeof *now);
  return same ? 0 : 1;
}
void reader_end(void) {
  static int told, pend;
  static Uint32 pendAt;
  if (!noting) {
    if (told) { /* the reader was switched off */
      told = 0;
      SDL_LockMutex(lock);
      nitems = 0;
      SDL_UnlockMutex(lock);
      plat_reader_changed(0);
    }
    return;
  }
  noting = 0;
  text_seen = NULL;
  icon_seen = NULL;
  hit_began = NULL;
  hit_trimmed = NULL;
  Uint32 t = SDL_GetTicks();
  if (told && t - builtAt < 90) /* (ten times a second is enough for a finger) */
    return;
  builtAt = t;
  if (!lock)
    lock = SDL_CreateMutex();
  told = 1;
  build();
  int c = changed();
  if (c) {
    SDL_LockMutex(lock);
    memcpy(items, now, nnow * sizeof *now);
    nitems = nnow;
    SDL_UnlockMutex(lock);
    plat_reader_changed(1);
  }
  /* the reader is told of a new page once it stands: a page on its way in, or rows still arriving, would have it start
     over again and again */
  if (c >= 2) {
    if (c > pend)
      pend = c;
    pendAt = t;
  } else if (pend && t - pendAt >= 300) {
    plat_reader_changed(pend);
    pend = 0;
    static int log = -1;
    if (log < 0)
      log = getenv("SB_READERLOG") != NULL;
    if (log)
      dump();
  }
}
#else
int reader_on(void) {
  return 0;
}
void reader_say(const char *words) {
  (void)words;
}
void reader_begin(void) {}
void reader_end(void) {}
void reader_tick(void) {}
void reader_name(const char *name) {
  (void)name;
}
void reader_chosen(int on) {
  (void)on;
}
void reader_item(float x, float y, float w, float h, const char *label, int flags) {
  (void)x, (void)y, (void)w, (void)h, (void)label, (void)flags;
}
void reader_adjust(void (*fn)(int dir)) {
  (void)fn;
}
void reader_words_tap(void) {}
void reader_alone(void) {}
void reader_hush(int on) {
  (void)on;
}
void reader_word(const char *s, float x, float y, float w, float h) {
  (void)s, (void)x, (void)y, (void)w, (void)h;
}
#endif
