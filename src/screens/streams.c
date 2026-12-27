/* The streams sheet: an opaque side sheet from the right edge with soft leading corners and a shadow over the page's
   glass, a sentence-case heading, calm rows and the gliding accent highlight under the focus. */
#ifndef SB_WINDOWED
#define SB_WINDOWED 0 /* target.h: 1 on a desktop window */
#endif
#include "core/form.h"
#include "core/store.h"
#include "screens/streams.h"
#include <SDL2/SDL.h>
#include "screens/sheet.h"
#include "core/app.h"
#include "core/audiolang.h"
#include "core/best.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/text.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include "ui/sound.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/hit.h"
#include "core/stremio.h"
#include "core/srclist.h"
#include "core/streamid.h"
#include "core/json.h"

#define MAXG (ADDONS_MAX + 1) /* "Last used", then one group per addon */
#define MAXITEMS 151
#define SW 960.0f /* the sheet */
#define PADX 52.0f
#define LW (SW - 2 * PADX) /* its content */
#define CHIPS_Y 200.0f
#define CLIP_Y 280.0f
#define LIST_PAD                                                                                                    \
  14.0f /* the list starts this far under its clip: a held row's line runs outside the row, and the first one's top \
           was cut */
#define DS_MAX 6 /* a row's words: at most this many lines, then an ellipsis */
enum { R_PLAIN, R_RESUME, R_BEST };
typedef struct {
  char name[96];
  SrcList l;
  int resume, shown; /* shown: rows on the list now (All may have room for some of them only) */
  /* its best stream for this TV, scored once when its streams come (and again only if the speed or length
     changes), so the pick over every addon compares one stream per addon, not all of them, on each answer */
  const Stream *best;
  int bestOk, bestDur, bestCapsOn;
  double bestMbps;
  TvCaps bestCaps;
} Group;
static struct {
  int open, zone; /* 0 list, 1 chips, 2 an episode's Watched pill, 3 Refresh sources */
  Tween x,
      op; /* the panel's slide and fade: an even ease-out (the quick-tween curve put it all in the first two frames) */
  Tween out;
  int closing;
  SGlass glass;
  Group groups[MAXG];
  int ng, per, extra; /* streams kept per addon, plus one for the first extra addons */
  unsigned tok, resumeVer; /* resumeVer: sb_resume_version() when the Resume row was read */
  int loading;
  double t;
  char key[160];
  char type[16], id[64], vid[80], title[256], ep[400];
  int filter, chipIdx;
  int chips[MAXG + 1 + SRC_RES_N]; /* what each tab shows: see SRC_BY_RES */
  int nchips;
  QT chipsX;
  const Stream *items[MAXITEMS];
  int itemGroup[MAXITEMS], kind[MAXITEMS];
  int n, idx, rev; /* rev: moves on whenever the rows are taken again, so a hit from an older draw can be told */
  QT listY;
  Nudge nudge;
  FPill pill;
  float itemH[MAXITEMS], itemY[MAXITEMS], headY[MAXITEMS];
  unsigned char hintLow[MAXITEMS]; /* the details hint has no room beside the name: it has a line of its own (#497) */
  int laid;
  double nwAt[MAXITEMS];
  double enterAt; /* the rows rise in one after another from here (opening, a new filter) */
  const Stream *seen[MAXITEMS];
  int nseen;
  char bestSum[192], resumeSum[192], bestBadge[192]; /* bestBadge: "Hindi · 1080p · Blu-ray · Debrid" */
  int bestShown;
  /* the tabs: the focus highlight and the current tab's underline glide from tab to tab (in the row's own x) */
  FPill chipPill;
  QT ulX, ulW;
  int ulOn;
  Tween phA, msgA, spA; /* the waiting rows, the "none" words and the spinner fade in and out (never pop) */
  /* the best pick: where the focus came to rest (its hint after 3 s), OK held on it, its details panel */
  double restAt;
  int restKey;
  int holding, swelled;
  double holdAt;
  int info;
  Tween infoK;
  QT infoY;
  float infoH, infoW, infoFrom[4], infoTo[4];
  const Stream *infoS; /* -> infoCopy: its own copy (the rows may be taken again while it shows) */
  Stream infoCopy;
  SGlass pglass;
  /* measured once, not per frame: each row's header line (in layout), the chips' words and widths (chipsLaid), the
   * total */
  char nm[MAXITEMS][600];
  int total, chipsLaid;
  char chLbl[MAXG + 1 + SRC_RES_N][120], chCnt[MAXG + 1 + SRC_RES_N][40];
  float chW[MAXG + 1 + SRC_RES_N];
  unsigned chLg;
  BestLangs langs; /* this title's audio languages, for the order and the best pick */
  unsigned langVer;
  int preserveOrder;
  int showAll, hidden; /* showAll: "Show all sources" was chosen for this list; hidden: the sources the language setting hides */
  char onlySig[96];
  StreamsMissed missed; /* the addons that gave no answer */
} S;
void streams_invalidate_cache(void) {
  S.key[0] = '\0';
}
int streams_open(void) {
  return S.open;
}
static void count_redo(void) {
  int n = 0;
  S.hidden = 0;
  for (int g = 0; g < S.ng; g++)
    if (!S.groups[g].resume) {
      n += srclist_total(&S.groups[g].l, S.showAll);
      S.hidden += srclist_hidden(&S.groups[g].l);
    }
  S.total = n;
  S.chipsLaid = 0;
}
static int count(void) {
  return S.total;
}
static void groups_clear(void) {
  for (int g = 0; g < S.ng; g++)
    srclist_free(&S.groups[g].l);
  memset(S.groups, 0, sizeof S.groups);
  memset(&S.missed, 0, sizeof S.missed);
  S.ng = 0;
  count_redo();
}
/* the listed streams of each resolution, of all the addons */
static void res_found(int found[SRC_RES_N]) {
  for (int r = 0; r < SRC_RES_N; r++) {
    found[r] = 0;
    for (int g = 0; g < S.ng; g++)
      if (!S.groups[g].resume)
        for (int i = 0; i < S.groups[g].l.n; i++)
          found[r] += S.groups[g].l.res[S.groups[g].l.row[i]] == r;
  }
}
static void render_chips(void) {
  S.chipsLaid = 0;
  int curG = S.chipIdx < S.nchips ? S.chips[S.chipIdx] : -1;
  S.nchips = 0;
  S.chips[S.nchips++] = -1;
  for (int g = 0; g < S.ng; g++)
    if (S.groups[g].l.n && !S.groups[g].resume)
      S.chips[S.nchips++] = g;
  int found[SRC_RES_N];
  res_found(found);
  S.nchips += src_res_filters(found, S.filter, S.chips + S.nchips);
  int k = 0;
  for (int i = 0; i < S.nchips; i++)
    if (S.chips[i] == curG)
      k = i;
  S.chipIdx = k;
}
/* the list shows one addon's streams only */
static int one_addon(void) {
  return S.filter >= 0 && !src_filter_res(S.filter);
}
static int was_seen(const Stream *s) {
  for (int i = 0; i < S.nseen; i++)
    if (S.seen[i] == s)
      return 1;
  return 0;
}
static void rebuild(void) {
  if (!S.loading && src_filter_res(S.filter)) { /* asked again, nobody has that resolution now: all of them */
    int found[SRC_RES_N];
    res_found(found);
    if (!found[src_filter_res(S.filter)]) {
      S.filter = -1;
      render_chips();
    }
  }
  const Stream *sel = S.idx < S.n ? S.items[S.idx] : NULL;
  int selKind = S.idx < S.n ? S.kind[S.idx] : 0;
  double now = app_now();
  int n = 0;
  double nw[MAXITEMS];
  /* All, with more rows than fit: each addon an equal share (some of each resolution), the rows left over to the
     addons with more, and the focused row always kept (the first addons used to fill it, and the later ones' rows were
     only under their tabs, #18) */
  int take[MAXG];
  const Stream *keep = selKind == R_PLAIN ? sel : NULL;
  int sum = 0, room = MAXITEMS - 1, has[MAXG];
  for (int g = 0; g < S.ng; g++) {
    has[g] = S.groups[g].resume && S.filter >= 0 ? 0 : srclist_passing(&S.groups[g].l, g, S.filter);
    sum += take[g] = has[g];
  }
  if (sum > room) {
    int q = 0, t = 0;
    for (;; q++) {
      int u = 0;
      for (int g = 0; g < S.ng; g++)
        u += has[g] < q + 1 ? has[g] : q + 1;
      if (u > room)
        break;
      t = u;
    }
    for (int g = 0; g < S.ng; g++) {
      take[g] = has[g] < q ? has[g] : q;
      if (t < room && has[g] > take[g])
        take[g]++, t++;
    }
  }
  for (int g = 0; g < S.ng && n < MAXITEMS - 1; g++) {
    const SrcList *l = &S.groups[g].l;
    S.groups[g].shown = 0;
    if (!has[g])
      continue;
    unsigned char some[SRCLIST_MAX];
    int must = -1;
    for (int i = 0; keep && i < l->n; i++)
      if (srclist_at(l, i) == keep)
        must = i;
    if (src_filter_res(S.filter)) { /* (one resolution: the first ones, as there is nothing to share out) */
      for (int i = 0, left = take[g]; i < l->n; i++)
        some[i] = srclist_pass(l, g, i, S.filter) && left-- > 0;
    } else
      srclist_share(l, take[g], must, some);
    for (int i = 0; i < l->n && n < MAXITEMS - 1; i++) {
      const Stream *s = srclist_at(l, i);
      if (!some[i])
        continue;
      S.items[n] = s;
      S.itemGroup[n] = g;
      S.kind[n] = S.groups[g].resume ? R_RESUME : R_PLAIN;
      nw[n] = was_seen(s) ? 0 : now;
      S.groups[g].shown++;
      n++;
    }
  } /* rows new to the list fade in (never pop) */
  /* best stream on: the pick for this TV right after the resume row (with the addons' order kept it is one more row
     above the list: no row is moved or replaced to show it) */
  if (best_on() && S.filter < 0 && n) {
    /* every stream that came, not only the rows shown: each addon's own best, then the best of those (the same
       pick: the overall best is also the best of its addon, and the order stays the addons' order) */
    const Stream *list[MAXG];
    int m = 0, dur = best_dur(sb_meta_cached(S.type, S.id), S.type);
    double mbps = best_net_mbps();
    const TvCaps *cp = best_caps();
    TvCaps caps;
    memset(&caps, 0, sizeof caps);
    if (cp)
      caps = *cp;
    for (int g = 0; g < S.ng; g++) {
      Group *G = &S.groups[g];
      if (G->resume || !G->l.n)
        continue;
      if (!G->bestOk || G->bestDur != dur || G->bestMbps != mbps || G->bestCapsOn != (cp != NULL) ||
          memcmp(&G->bestCaps, &caps, sizeof caps)) {
        const Stream *one[SRCLIST_MAX];
        int k = 0;
        for (; k < G->l.n; k++) /* all it lists, not only the rows shown */
          one[k] = srclist_at(&G->l, k);
        G->best = best_pick_l(one, k, dur, NULL, mbps, NULL, &S.langs);
        G->bestOk = 1, G->bestDur = dur, G->bestMbps = mbps, G->bestCapsOn = cp != NULL, G->bestCaps = caps;
      }
      if (G->best)
        list[m++] = G->best;
    }
    BestRate r;
    const Stream *b = m ? best_pick_l(list, m, dur, NULL, mbps, &r, &S.langs) : NULL;
    if (b) {
      int at = S.kind[0] == R_RESUME ? 1 : 0;
      memmove(S.items + at + 1, S.items + at, (n - at) * sizeof *S.items);
      memmove(S.itemGroup + at + 1, S.itemGroup + at, (n - at) * sizeof *S.itemGroup);
      memmove(S.kind + at + 1, S.kind + at, (n - at) * sizeof *S.kind);
      memmove(nw + at + 1, nw + at, (n - at) * sizeof *nw);
      S.items[at] = b;
      S.itemGroup[at] = -1;
      S.kind[at] = R_BEST;
      nw[at] = S.bestShown || was_seen(b) ? 0 : now;
      S.bestShown = 1;
      n++;
      snprintf(S.bestSum, sizeof S.bestSum, "%s", r.sum);
      best_badge(&r, &S.langs, S.bestBadge, sizeof S.bestBadge);
    }
  }
  for (int i = 0; i < n; i++) {
    if (nw[i] == 0) { /* kept rows keep their fade */
      int k = -1;
      for (int j = 0; j < S.n; j++)
        if (S.items[j] == S.items[i] && S.kind[j] == S.kind[i]) {
          k = j;
          break;
        }
      S.nwAt[i] = k >= 0 ? S.nwAt[k] : 0;
    } else
      S.nwAt[i] = nw[i];
  }
  S.n = n;
  S.nseen = 0;
  for (int i = 0; i < n && S.nseen < MAXITEMS; i++)
    S.seen[S.nseen++] = S.items[i];
  int k = -1;
  if (sel)
    for (int i = 0; i < S.n; i++)
      if ((S.items[i] == sel || selKind == R_BEST) && S.kind[i] == selKind) /* (one best row: kept on it) */
        k = i;
  S.idx = k >= 0 ? k : (S.idx < S.n ? S.idx : (S.n ? S.n - 1 : 0));
  S.laid = 0;
  S.rev++;
}
/* each addon's rows again: the languages changed, or Show all sources was chosen (the streams stay in their places) */
static void rows_redo(void) {
  for (int g = 0; g < S.ng; g++)
    if (!S.groups[g].resume) {
      srclist_rows(&S.groups[g].l, &S.langs, S.showAll, S.preserveOrder);
      S.groups[g].bestOk = 0;
    }
}
/* the languages for this title, again (the settings, or its original language came in): 1 when the rows changed */
static int langs_refresh(void) {
  BestLangs L;
  audiolang_langs(S.type, S.id, &L);
  S.langVer = audiolang_version();
  char sig[96];
  best_only_langs_sig(sig);
  if (best_langs_eq(&L, &S.langs) && !strcmp(sig, S.onlySig))
    return 0;
  snprintf(S.onlySig, sizeof S.onlySig, "%s", sig);
  S.langs = L;
  fprintf(stderr, "[streams] audio languages now %s%s%s: rows taken again\n", L.pri[0] ? L.pri : "(none)",
          L.fb[0] ? ", then " : "", L.fb);
  rows_redo();
  return 1;
}
/* "Show all sources": the streams the language setting hid are listed for this list (the setting itself is kept) */
static void show_all(void) {
  S.showAll = 1;
  rows_redo();
  count_redo();
  render_chips();
  S.enterAt = app_now();
  rebuild();
}
/* nothing is listed because the language setting hid every stream that came (not while still asking the addons) */
static int all_hidden(void) {
  return !S.loading && !S.n && S.filter < 0 && S.hidden > 0 && !S.showAll;
}
/* an addon's answer, or the Resume row (arr is the list's from here on) */
static void add(Stream *arr, int n, int gIdx, const char *gName, int resume) {
  if (gIdx < 0 || gIdx >= MAXG) {
    static unsigned told; /* once per lookup */
    if (told != S.tok)
      fprintf(stderr, "[streams] more than %d addons answered: the rest are left out of the list\n", ADDONS_MAX);
    told = S.tok;
    free(arr);
    return;
  }
  Group *g = &S.groups[gIdx];
  if (gIdx >= S.ng)
    S.ng = gIdx + 1;
  if (!g->name[0])
    snprintf(g->name, sizeof g->name, "%s", gName ? gName : T("Addon"));
  g->resume = resume;
  g->bestOk = 0;
  if (resume)
    srclist_take(&g->l, arr, n, 1, 0, NULL, 1, 1);
  else
    srclist_take(&g->l, arr, n, S.per + (gIdx <= S.extra), best_dur(sb_meta_cached(S.type, S.id), S.type), &S.langs,
                 S.showAll, S.preserveOrder);
  count_redo();
  if (S.open) {
    render_chips();
    rebuild();
  }
}
/* the Resume row: the saved stream, its specs laid out as the best fit's are; 0 when there is none */
static int resume_load(Stream *r) {
  S.resumeVer = sb_resume_version();
  if (!sb_resume_stream(S.id, S.vid, r))
    return 0;
  BestRate br;
  memset(&br, 0, sizeof br);
  best_rate(r, NULL, -1, 100, &br);
  snprintf(S.resumeSum, sizeof S.resumeSum, "%s", br.sum);
  snprintf(r->name, sizeof r->name, "%s", T("Resume last stream"));
  return 1;
}
static void on_part(StreamGroup *g, int gi, void *ud) {
  if ((unsigned)(uintptr_t)ud == S.tok) {
    /* core refreshed the saved stream (a file that was still downloading when chosen) before this part: read it again */
    if (sb_resume_version() != S.resumeVer)
      for (int k = 0; k < S.ng; k++)
        if (S.groups[k].resume && S.groups[k].l.n) {
          Stream r;
          if (resume_load(&r))
            S.groups[k].l.src[0] = r;
        }
    add(g->items, g->n, gi + 1, g->name, 0);
  } else
    free(g->items);
}
static void on_done(int total, void *ud) {
  (void)total;
  if ((unsigned)(uintptr_t)ud != S.tok)
    return;
  S.loading = 0;
  S.missed = *sb_streams_missed();
  if (S.open)
    rebuild();
}
static int key(int k);
static void tick(float dt);
/* a rounded pill with an icon and a word: focused (accent) or resting (rest); w is the width it needs */
static void draw_pill(float px, float py, float w, float h, int focused, uint32_t rest, const char *icon, const char *lb,
                      int rtl, int al) {
  uint32_t fg = focused ? ACC_FG : WHITE_A(240);
  if (focused) {
    gfx_rrect(px, py, w, h, h / 2, ACC | 0xff000000u);
    gfx_ring_out(px, py, w, h, h / 2, 4, acc_a(0.34f));
  } else {
    gfx_rrect(px, py, w, h, h / 2, rest);
    gfx_ring(px, py, w, h, h / 2, 1, WHITE_A(46));
  }
  icon_draw(icon, rtl ? px + w - 14 - 24 : px + 14, py + 8, 24, fg);
  text_draw(lb, rtl ? px + w - 46 : px + 46, py + (h - text_line_height(21)) / 2, 21, 600, fg, 0, 0, al);
}
static void draw(void);
static int sheet_menu(void);
static Screen sheet = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL, NULL, sheet_menu };
static float sheet_x(void) {
  return app_rtl() ? 0 : SB_W - SW;
}
static char emptyNote[200]; /* said instead of "No streams found." (an episode that has not aired) */
void streams_empty_note(const char *t) {
  snprintf(emptyNote, sizeof emptyNote, "%s", t ? t : "");
}
/* asks the addons for the title's sources, from an empty list: as it opens, and again on Refresh sources */
static void ask(void) {
  S.t = app_now();
  S.n = 0;
  S.rev++;
  S.idx = 0;
  S.nseen = 0;
  S.bestShown = 0;
  groups_clear();
  S.filter = -1;
  S.chipIdx = 0;
  S.nchips = 0;
  /* Cap the total even when every addon returns a full list. The resume row has its own slot. */
  int na = sb_stream_addons(S.type, S.vid, NULL, ADDONS_MAX);
  S.per = na > STREAMS_MAX_KEPT / SRCLIST_MAX ? STREAMS_MAX_KEPT / na : SRCLIST_MAX;
  S.extra = S.per < SRCLIST_MAX ? STREAMS_MAX_KEPT % na : 0;
  S.tok++;
  S.loading = 1;
  qt_set(&S.chipsX, 0);
  qt_set(&S.listY, 0);
  Stream *r = malloc(sizeof *r);
  S.resumeSum[0] = 0;
  if (r && resume_load(r))
    add(r, 1, 0, T("Last used"), 1);
  else {
    free(r);
    rebuild();
  }
  sb_streams(S.type, S.vid, on_part, on_done, (void *)(uintptr_t)S.tok);
}
void streams_show(const char *type, const char *id, const char *vid, const char *title, const char *epLabel) {
  emptyNote[0] = 0;
  char k[160];
  snprintf(k, sizeof k, "%s|%s", type, vid);
  float cur = S.closing ? S.out.v : S.open ? S.op.v : 0;
  S.open = 1;
  S.closing = 0;
  S.zone = 0;
  app_overlay = &sheet;
  /* from closed: it slides in once with its glass baked; reopened mid-close: the slide just turns back */
  if (cur < 0.01f) {
    tween_set(&S.op, 0);
    tween_set(&S.x, 48);
    tween_set(&S.phA, 1);
    tween_set(&S.msgA, 0);
    tween_set(&S.spA, 1);
    Uint32 b0 = SDL_GetTicks();
    sglass_bake(&S.glass, sheet_x(), 0, SW, SB_H);
    fpill_snap(&S.pill);
    S.enterAt = app_now() + (SDL_GetTicks() - b0) / 1000.0 + 0.06;
  } else
    tween_set(&S.op, cur);
  tween_to(&S.op, 1, 0.2f, EASE_CSS_EASEOUT);
  tween_to(&S.x, 0, 0.26f, EASE_CSS_EASEOUT);
  snprintf(S.title, sizeof S.title, "%s", title ? title : "");
  snprintf(S.ep, sizeof S.ep, "%s", epLabel ? epLabel : "");
  /* minimised and reopened: keep the results (and the focus) instead of asking every addon again */
  if (!strcmp(k, S.key) && (S.loading || S.ng) && app_now() - S.t < 600) {
    for (int g = 0; g < S.ng; g++)
      S.groups[g].bestOk = 0; /* (what the TV plays or the settings may have changed since: scored again) */
    if (langs_refresh())
      count_redo();
    render_chips();
    rebuild();
    return;
  }
  snprintf(S.key, sizeof S.key, "%s", k);
  S.showAll = 0;
  S.preserveOrder = !strcmp(store_get("preserveAddonOrder", "false"), "true");
  best_only_langs_sig(S.onlySig);
  snprintf(S.type, sizeof S.type, "%s", type);
  snprintf(S.id, sizeof S.id, "%s", id);
  snprintf(S.vid, sizeof S.vid, "%s", vid);
  audiolang_prefetch(S.type, S.id);
  audiolang_langs(S.type, S.id, &S.langs);
  S.langVer = audiolang_version();
  fprintf(stderr, "[streams] audio languages %s%s%s\n", S.langs.pri[0] ? S.langs.pri : "(none)",
          S.langs.fb[0] ? ", then " : "", S.langs.fb);
  ask();
}
void streams_close(int instant) {
  if (!S.open && !instant)
    return;
  S.open = 0;
  if (app_overlay == &sheet)
    app_overlay = NULL;
  S.info = 0;
  S.holding = 0;
  tween_set(&S.infoK, 0);
  if (instant) {
    S.closing = 0;
    tween_set(&S.op, 0);
    return;
  }
  S.closing = 1;
  app_occluder_drop();
  tween_set(&S.out, S.op.v);
  tween_to(&S.out, 0, 0.18f, EASE_IN_OUT);
  tween_to(&S.x, 32, 0.2f, EASE_CSS_EASEOUT);
}
void streams_played(const char *vid) {
  if (S.open && vid[0] && strcmp(vid, S.vid))
    streams_close(1);
}
static void play(int i) {
  const Stream *s = S.items[i];
  fpill_press(&S.pill);
  if (!s->url[0] && app_opens_here(s->ext)) { /* a page of this app: not under the list */
    char u[sizeof s->ext];
    snprintf(u, sizeof u, "%s", s->ext);
    streams_close(0);
    app_open_external(u, "");
    return;
  }
  if (S.kind[i] != R_PLAIN) /* the last played and the best rows: chosen by the app, a failure moves on by itself */
    app_play_auto(s, S.type, S.id, S.vid, 0);
  else {
    Stream c = *s;
    c.picked = 1;
    app_play(&c, S.type, S.id, S.vid, 0);
  }
}
/* the best pick's details: the row grows into a panel that hugs the stream's own words (every line as the addon wrote
   it, wrapped, nothing cut), on the sheets' glass; a long one scrolls with Up/Down */
#define INFO_PAD 36.0f
#define INFO_M 64.0f /* the screen's safe margin */
static const char *INFO_LBL[3] = { "Name", "Description", "File" };
static const char *info_text(const Stream *s, int i) {
  return i == 0 ? s->name : i == 1 ? s->title : s->filename;
}
static const char *info_title(void) {
  return S.idx < S.n && S.kind[S.idx] == R_RESUME
             ? T("Resume last stream")
             : FORM_SAYS(T("Best fit for this TV"), T("Best fit for this computer"), T("Best for this device"));
} /* the details panel's heading: the row it came from */
static void info_sub(const Stream *s, char *out, size_t cap) {
  const char *sum = S.idx < S.n && S.kind[S.idx] == R_RESUME ? S.resumeSum : S.bestSum;
  snprintf(out, cap, "%s%s%s", s->addon, s->addon[0] && sum[0] ? "  \xc2\xb7  " : "", sum);
}
/* the widest line of some words (each of their lines measured alone) */
static float lines_w(const char *t, int px, int wt) {
  float m = 0;
  char b[600];
  const char *p = t;
  while (*p) {
    const char *e = strchr(p, '\n');
    size_t l = e ? (size_t)(e - p) : strlen(p);
    if (l >= sizeof b)
      l = sizeof b - 1;
    memcpy(b, p, l);
    b[l] = 0;
    float w = text_width(b, px, wt, 0);
    if (w > m)
      m = w;
    if (!e)
      break;
    p = e + 1;
  }
  return m;
}
static float info_measure(const Stream *s, float w) {
  char sub[320];
  info_sub(s, sub, sizeof sub);
  float h = text_line_height(30) + 8 + text_wrap_count(sub, w, 3, 24, 600, 0) * 32.0f;
  for (int i = 0; i < 3; i++) {
    const char *t = info_text(s, i);
    if (!t[0])
      continue;
    h += 26 + text_line_height(21) + 6 + text_wrap_count(t, w, 80, 26, 400, 0) * 36.0f;
  }
  return h;
}
static void info_open(void);
/* a desktop's right button on the best or resume row: its details, as holding OK does */
static int sheet_menu(void) {
  if (!S.open || S.info || S.zone != 0 || S.idx >= S.n || S.kind[S.idx] == R_PLAIN)
    return 0;
  S.holding = 0;
  info_open();
  return 1;
}
static void info_open(void) {
  if (S.idx >= S.n)
    return;
  const Stream *s = S.items[S.idx];
  S.infoCopy = *s;
  S.infoS = &S.infoCopy;
  S.info = 1;
  qt_set(&S.infoY, 0);
  /* its width: the widest line, between a minimum and the sheet's content; its height: the words, within the screen's
   * margins */
  char sub[320];
  info_sub(s, sub, sizeof sub);
  float nat = fmaxf(text_width(info_title(), 30, 700, -0.2f), lines_w(sub, 24, 600));
  for (int i = 0; i < 3; i++) {
    const char *t = info_text(s, i);
    if (t[0])
      nat = fmaxf(nat, lines_w(t, 26, 400));
  }
  float cw = clampf(ceilf(nat) + 2, 520, LW - 2 * INFO_PAD);
  S.infoW = cw;
  S.infoH = info_measure(s, cw);
  float pw = cw + 2 * INFO_PAD, ph = clampf(S.infoH + 2 * INFO_PAD, 180, SB_H - 2 * INFO_M);
  float rowY = CLIP_Y + LIST_PAD + S.listY.v + S.itemY[S.idx],
        py = clampf(rowY + S.itemH[S.idx] / 2 - ph / 2, INFO_M, SB_H - INFO_M - ph), rx = app_rtl() ? LW - pw : 0;
  S.infoFrom[0] = 0;
  S.infoFrom[1] = rowY;
  S.infoFrom[2] = LW;
  S.infoFrom[3] = S.itemH[S.idx];
  S.infoTo[0] = rx;
  S.infoTo[1] = py;
  S.infoTo[2] = pw;
  S.infoTo[3] = ph;
  sglass_bake(&S.pglass, sheet_x() + PADX + rx, py, pw,
              ph); /* the same frosted backdrop and accent as the sheet, for its own place */
  tween_to(&S.infoK, 1, 0.34f, EASE_ROW);
}
static void info_close(void) {
  S.info = 0;
  tween_to(&S.infoK, 0, 0.26f, EASE_ROW);
}
/* an episode's list: its Watched pill by its name at the top (Up from the list or the providers) */
static int is_ep_list(void) {
  return S.ep[0] && strchr(S.vid, ':') != NULL;
}
static Item ep_item(void) {
  Item it;
  memset(&it, 0, sizeof it);
  snprintf(it.id, sizeof it.id, "%s", S.id);
  snprintf(it.type, sizeof it.type, "%s", S.type);
  snprintf(it.videoId, sizeof it.videoId, "%s", S.vid);
  it.ep = 1;
  return it;
}
static void ep_toggle(void) {
  Item it = ep_item();
  sound_play(SND_TOGGLE);
  lib_toggle_watched(&it, js_arr(sb_meta_cached(S.type, S.id), "videos"));
  app_refresh_boards();
}
static void ep_act(int a, int b) {
  (void)a;
  (void)b;
  S.zone = 2;
  ep_toggle();
}
static int chip_cur(void) {
  for (int i = 0; i < S.nchips; i++)
    if (S.chips[i] == S.filter)
      return i;
  return 0;
}
/* the list shows another source's streams (a tab of the filter row), from its first one */
static void chip_go(int i) {
  S.chipIdx = i;
  S.filter = S.chips[i];
  S.idx = 0;
  S.n = 0; /* (no focused row to find again: the new list starts at its first one) */
  qt_set(&S.listY, 0);
  S.enterAt = app_now();
  rebuild();
}
static int can_retry(void) {
  return S.open && !S.closing && !S.loading && !S.n && !emptyNote[0] && !all_hidden() && S.filter < 0;
}
/* Refresh sources: every addon asked again, whatever the list holds (a link that died, an addon that was down) */
static void refresh(void) {
  if (!S.open || S.closing || S.loading) /* (loading: they are being asked) */
    return;
  if (S.info)
    info_close();
  S.zone = 0;
  tween_set(&S.phA, 1);
  tween_set(&S.msgA, 0);
  tween_set(&S.spA, 1);
  fpill_snap(&S.pill);
  S.enterAt = app_now();
  ask();
}
static void retry_act(int a, int b) {
  (void)a;
  (void)b;
  if (can_retry())
    refresh();
}
static void refresh_act(int a, int b) {
  (void)a;
  (void)b;
  refresh();
}
static void show_all_act(int a, int b) {
  (void)a;
  (void)b;
  show_all();
}
/* Up from the first line of the list or from the providers: the Watched pill, or Refresh sources above it */
static void zone_up(void) {
  S.zone = is_ep_list() && S.zone != 2 ? 2 : 3;
  sound_focus();
}
static int key(int k) {
  if (S.zone >= 2) { /* the Watched pill, and Refresh sources above it */
    if (k == K_OK)
      S.zone == 2 ? ep_toggle() : refresh();
    else if (k == K_DOWN) {
      S.zone = S.zone == 3 && is_ep_list() ? 2 : S.nchips > 1 ? 1 : 0;
      sound_focus();
    } else if (k == K_UP && S.zone == 2)
      zone_up();
    else if (k == K_BACK || k == K_LEFT)
      streams_close(0);
    else
      nudge_start(&S.nudge, k);
    return 1;
  }
  if (S.info) {
    float mx = S.infoH - (S.infoTo[3] - 2 * INFO_PAD);
    if (mx < 0)
      mx = 0;
    /* any way out closes it (it shrinks back into its row): Back, OK, Left/Right, or Up/Down past its ends */
    if (k == K_BACK || k == K_OK || k == K_LEFT || k == K_RIGHT)
      info_close();
    else if (k == K_DOWN || k == K_UP) {
      float to = S.infoY.to + (k == K_DOWN ? 160 : -160);
      to = to < 0 ? 0 : to > mx ? mx : to;
      if (to == S.infoY.to)
        info_close();
      else
        qt_to(&S.infoY, to, 0.24f);
    }
    return 1;
  }
  if (S.zone == 1) {
    if (k == K_RIGHT) {
      if (S.chipIdx >= S.nchips - 1) {
        nudge_start(&S.nudge, k);
        return 1;
      }
      chip_go(S.chipIdx + 1);
    } else if (k == K_LEFT) {
      if (S.chipIdx > 0)
        chip_go(S.chipIdx - 1);
      else
        streams_close(0);
    } else if (k == K_DOWN || k == K_OK) {
      if (S.n)
        S.zone = 0;
      else if (k == K_OK && all_hidden())
        show_all();
      else if (k == K_DOWN)
        nudge_start(&S.nudge, k);
    } else if (k == K_UP)
      zone_up();
    else if (k == K_BACK)
      streams_close(0);
    return 1;
  }
  if (k == K_DOWN) {
    if (S.idx < S.n - 1)
      S.idx++;
    else
      nudge_start(&S.nudge, k);
  } else if (k == K_UP) {
    if (S.idx > 0)
      S.idx--;
    else if (S.nchips > 1)
      S.zone = 1;
    else
      zone_up();
  } else if (k == K_RIGHT) {
    if (chip_cur() < S.nchips - 1)
      chip_go(chip_cur() + 1); /* the next source, without going up to the tabs (#36) */
    else
      nudge_start(&S.nudge, k);
  } else if (k == K_OK) {
    if (S.idx < S.n && S.kind[S.idx] != R_PLAIN) {
      S.holding = 1;
      S.swelled = 0;
      S.holdAt = app_now();
    } /* a tap plays it, held: its details */
    else if (S.idx < S.n)
      play(S.idx);
    else if (all_hidden())
      show_all();
    else if (can_retry())
      retry_act(0, 0);
  } else if (k == K_LEFT && chip_cur() > 0)
    chip_go(chip_cur() - 1); /* the previous source; on "All", Left still closes the list */
  else if (k == K_LEFT || k == K_BACK)
    streams_close(0);
  return 1;
}
/* the row's header line: the addon's name lines joined into one compact line */
static void row_name(int i, char *out, size_t cap) {
  const Stream *s = S.items[i];
  if (S.kind[i] == R_BEST) {
    snprintf(out, cap, "%s",
             FORM_SAYS(T("Best fit for this TV"), T("Best fit for this computer"), T("Best for this device")));
    return;
  }
  if (S.kind[i] == R_RESUME) {
    snprintf(out, cap, "%s", s->name);
    return;
  }
  size_t o = 0;
  out[0] = 0;
  const char *p = s->name;
  while (*p) {
    const char *e = strchr(p, '\n');
    size_t l = e ? (size_t)(e - p) : strlen(p);
    while (l && (*p == ' ' || *p == '\t' || *p == '\r')) {
      p++;
      l--;
    }
    while (l && (p[l - 1] == ' ' || p[l - 1] == '\t' || p[l - 1] == '\r'))
      l--;
    if (l && o + 6 < cap)
      o += snprintf(out + o, cap - o, "%s%.*s", o ? "  \xc2\xb7  " : "", (int)l, p);
    if (!e)
      break;
    p = e + 1;
  }
  if (!out[0])
    snprintf(out, cap, "%s", s->addon);
}
/* the picked row's line: "Picked: <what this TV took>" when the best pick is on (not "First in the addon's list"),
   else the summary as it was */
static const char *row_desc(int i) {
  const Stream *s = S.items[i];
  if (S.kind[i] == R_BEST) {
    if (!S.bestSum[0])
      return "";
    if (best_on() && !best_first_on())
      return T1("Picked: {what}", "what", S.bestBadge[0] ? S.bestBadge : S.bestSum);
    return S.bestSum;
  }
  if (S.kind[i] == R_RESUME && S.resumeSum[0])
    return S.resumeSum;
  if (!s->url[0] && s->ext[0] && !app_opens_here(s->ext)) {
    static char b[600];
    snprintf(b, sizeof b, "%s%s%s", s->title, s->title[0] ? "\n" : "", T("Open on another device"));
    return b;
  } /* a web page: it opens on the phone */
  return s->title;
}
#define NM_PX 27
#define NM_LH 35.0f /* 27px at 1.3 */
#define DS_PX 26
#define DS_LH 37.0f /* 26px at 1.42 */
#define ICO 26.0f /* the play mark before the best and resume names, and its room */
#define CACHE_ICO 24.0f
static float head_h(void) {
  return 26 + text_line_height(24) + 10;
}
/* the best and resume rows' details hint: its words, and its width as key_hint draws it (the remote's OK first) */
static const char *hint_label(void) {
  return T(SB_WINDOWED ? "Right-click for details" : "Hold for details");
}
static float hint_w(void) {
  return text_width(hint_label(), 22, 600, 0) + (SB_WINDOWED ? 0 : 38 + 10);
}
#define HINT_LH 44.0f /* the hint's own line under the row's words, when it can't sit beside the name */
static void layout(void) {
  if (S.laid)
    return;
  S.laid = 1;
  float y = 0;
  int lastG = -2;
  for (int i = 0; i < S.n; i++) {
    int g = S.itemGroup[i];
    S.headY[i] = -1;
    if (!one_addon() && S.kind[i] == R_PLAIN && g != lastG) {
      S.headY[i] = y;
      y += head_h();
    }
    if (S.kind[i] == R_PLAIN)
      lastG = g;
    char *nm = S.nm[i];
    row_name(i, nm, sizeof S.nm[i]);
    const char *ds = row_desc(i);
    int ico = S.kind[i] != R_PLAIN;
    float cacheW = stream_cache_icon(S.items[i]) ? CACHE_ICO + 12 : 0;
    int nl = text_wrap_count(nm, LW - 48 - (ico ? ICO + 10 : 0) - cacheW, 2, NM_PX, 600, 0.2f),
        dl = ds[0] ? text_wrap_count(ds, LW - 48, DS_MAX, DS_PX, 400, 0) : 0;
    /* a long name (a language whose words for "Best fit for this TV" are long: #497) left no room on its line for the
       hint at the row's other end: the hint goes on a line of its own under the words */
    S.hintLow[i] = ico && (nl > 1 || (ICO + 10) + text_width(nm, NM_PX, 600, 0.2f) + 24 + hint_w() > LW - 48 - cacheW);
    S.itemY[i] = y;
    S.itemH[i] = 18 + nl * NM_LH + 8 + dl * DS_LH + 20 + (S.hintLow[i] ? HINT_LH : 0);
    y += S.itemH[i] + 8;
  }
}
static void tick(float dt) {
  tween_tick(&S.x, dt > 0.034f ? 0.034f : dt);
  tween_tick(&S.op, dt > 0.034f ? 0.034f : dt);
  tween_tick(&S.out, dt);
  if (S.closing && !S.out.on && S.out.v <= 0)
    S.closing = 0;
  nudge_tick(&S.nudge, dt);
  qt_tick(&S.chipsX, dt);
  qt_tick(&S.listY, dt);
  fpill_tick(&S.pill, dt);
  sglass_tick(&S.glass, dt);
  if (S.open && audiolang_version() != S.langVer && langs_refresh()) { /* the title's original language came in */
    count_redo();
    render_chips();
    rebuild();
  }
  layout();
  float y = S.idx > 0 && S.idx - 1 < S.n ? S.itemY[S.idx - 1] : 0; /* the card above the focus stays fully visible */
  if (!app_scroll_hold())
    qt_to(&S.listY, -y, 0.24f); /* (a desktop's hover: the list stays put) */
  if (S.zone == 0 && S.idx < S.n)
    fpill_to(&S.pill, 0, S.itemY[S.idx], LW, S.itemH[S.idx], GLIDE_DUR);
  else
    fpill_hide(&S.pill);
  fpill_tick(&S.chipPill, dt);
  qt_tick(&S.ulX, dt);
  qt_tick(&S.ulW, dt);
  tween_to(&S.phA, S.loading && !S.n ? 1 : 0, 0.22f, EASE_IN_OUT);
  tween_to(&S.msgA, !S.loading && !S.n ? 1 : 0, 0.26f, EASE_IN_OUT);
  tween_to(&S.spA, S.loading ? 1 : 0, 0.25f, EASE_IN_OUT);
  tween_tick(&S.phA, dt);
  tween_tick(&S.msgA, dt);
  tween_tick(&S.spA, dt);
  tween_tick(&S.infoK, dt);
  qt_tick(&S.infoY, dt);
  sglass_tick(&S.pglass, dt);
  {
    int rk = S.zone * 1000 + S.idx + (S.idx < S.n ? S.kind[S.idx] * 100000 : 0);
    if (rk != S.restKey) {
      S.restKey = rk;
      S.restAt = app_now();
    }
  }
  if (S.holding) {
    if (S.zone != 0 || S.idx >= S.n || S.kind[S.idx] == R_PLAIN || !S.open)
      S.holding = 0;
    else if (app_hold_k(S.holdAt) >= 1) {
      S.holding = 0;
      info_open();
    } else if (!app_ok_down()) {
      S.holding = 0;
      play(S.idx);
    } else if (app_hold_k(S.holdAt) > 0 && !S.swelled) {
      S.swelled = 1;
      sound_play(SND_HOLD);
    }
  }
}
static void chip_focus(int i, int b) {
  (void)b;
  if (S.zone != 1 || S.chipIdx != i) {
    S.zone = 1;
    S.chipIdx = i;
  }
}
static void chip_act(int i, int b) {
  (void)b;
  if (S.filter != S.chips[i]) {
    S.zone = 1;
    S.chipIdx = i;
    S.filter = S.chips[i];
    S.idx = 0;
    rebuild();
  }
}
static void item_focus(int i, int b) {
  if (b != S.rev || i >= S.n)
    return;
  if (S.zone != 0 || S.idx != i) {
    S.zone = 0;
    S.idx = i;
  }
}
static void item_act(int i, int b) {
  if (b != S.rev || i >= S.n)
    return;
  S.zone = 0;
  S.idx = i;
  play(i);
}
static void outside_act(int a, int b) {
  (void)a;
  (void)b;
  streams_close(0);
} /* beside the sheet: put it away */
/* the small spinner: a quarter turn of the accent on a faint ring */
static void spinner(float cx, float cy) {
  gfx_ring(cx - 10, cy - 10, 20, 20, 10, 3, acc_a(0.25f));
  float ph = (float)fmod(app_now() / 0.8, 1) * 6.2832f;
  for (int i = 0; i < 7; i++) {
    float an = ph - 2.36f + i * 0.26f;
    gfx_circle(cx + cosf(an) * 8.5f, cy + sinf(an) * 8.5f, 1.5f, ACC2);
  }
}
/* "40", or "40 of 100" where there is no room for all of an addon's streams */
static void count_text(const SrcList *l, int shown, char *out, size_t cap) {
  char a[16], b[16];
  int total = srclist_total(l, S.showAll);
  snprintf(a, sizeof a, "%d", shown);
  snprintf(b, sizeof b, "%d", total);
  snprintf(out, cap, "%s", shown < total ? T2("{n} of {total}", "n", a, "total", b) : a);
}
static void chip_text(int i, char *lbl, size_t lc, char *cnt, size_t cc) {
  int g = S.chips[i];
  if (g < 0) {
    snprintf(lbl, lc, "%s", T("All"));
    snprintf(cnt, cc, "%d", count());
  } else if (src_filter_res(g)) {
    int found[SRC_RES_N];
    res_found(found);
    snprintf(lbl, lc, "%s", src_res_name(src_filter_res(g)));
    snprintf(cnt, cc, "%d", found[src_filter_res(g)]);
  } else {
    snprintf(lbl, lc, "%s", S.groups[g].name);
    count_text(&S.groups[g].l, S.groups[g].l.n, cnt, cc);
  }
}
static void draw_chip_row(float x0, float y, int rtl) {
  float x = 0;
  float xs[MAXG + 1 + SRC_RES_N], *ws = S.chW;
  if (!S.chipsLaid || S.chLg != i18n_gen()) {
    S.chipsLaid = 1;
    S.chLg = i18n_gen();
    for (int i = 0; i < S.nchips; i++) {
      chip_text(i, S.chLbl[i], sizeof S.chLbl[i], S.chCnt[i], sizeof S.chCnt[i]);
      ws[i] = 44 + text_width(S.chLbl[i], 24, 600, 0) + 10 + text_width(S.chCnt[i], 24, 600, 0);
    }
  }
  for (int i = 0; i < S.nchips; i++) {
    xs[i] = x;
    x += ws[i] + 6;
  }
  int cu = -1;
  for (int i = 0; i < S.nchips; i++)
    if (S.chips[i] == S.filter)
      cu = i;
  int at = S.zone == 1 ? S.chipIdx : cu;
  float want = 0;
  if (at >= 0 && at < S.nchips) {
    float e = xs[at] + ws[at];
    if (e > LW - 20)
      want = e - LW + 20;
  }
  qt_to(&S.chipsX, want, 0.24f);
  gfx_clip_push(x0 - 6, y - 6, LW + 12, 76);
  /* the focus highlight glides from tab to tab as the list's does; the current tab's underline follows it */
  if (S.zone == 1 && S.chipIdx < S.nchips)
    fpill_to(&S.chipPill, xs[S.chipIdx], 0, ws[S.chipIdx], 56, GLIDE_DUR);
  else
    fpill_hide(&S.chipPill);
  if (cu >= 0) {
    float ux = xs[cu] + 20, uw = ws[cu] - 40;
    if (!S.ulOn) {
      qt_set(&S.ulX, ux);
      qt_set(&S.ulW, uw);
      S.ulOn = 1;
    } else {
      qt_to(&S.ulX, ux, GLIDE_DUR);
      qt_to(&S.ulW, uw, GLIDE_DUR);
    }
  } else
    S.ulOn = 0;
#define CHIP_X(lx_, w_) (rtl ? x0 + LW - ((lx_) - S.chipsX.v) - (w_) : x0 + (lx_) - S.chipsX.v)
  {
    float nx = S.zone == 1 ? nudge_x(&S.nudge) : 0;
    if (S.chipPill.a.v > 0.001f) {
      gfx_offset_push(CHIP_X(S.chipPill.x.v, S.chipPill.w.v) - S.chipPill.x.v + nx, y);
      fpill_halo(&S.chipPill, 14, 0.96f, acc_a(0.34f));
      fpill_draw(&S.chipPill, 14, 0.96f);
      gfx_offset_pop();
    }
    if (S.ulOn)
      gfx_rrect(CHIP_X(S.ulX.v, S.ulW.v) + (cu == S.chipIdx && S.zone == 1 ? nx : 0), y + 56 + 5, S.ulW.v, 4, 2,
                acc_a(0.9f));
  } /* 4 px, the text's width, just under the tab */
  for (int i = 0; i < S.nchips; i++) {
    const char *lbl = S.chLbl[i], *cnt = S.chCnt[i];
    int cur = S.chips[i] == S.filter, f = S.zone == 1 && i == S.chipIdx;
    float cx = CHIP_X(xs[i], ws[i]), h = 56;
    float nx = f ? nudge_x(&S.nudge) : 0;
    cx += nx;
    hit_add(cx, y, ws[i], h, chip_focus, chip_act, i, 0);
    uint32_t fg = f ? ACC_FG : cur ? WHITE_A(255) : WHITE_A(191);
    float ty = y + (h - text_line_height(24)) / 2;
    if (rtl) {
      text_draw(cnt, cx + 22, ty, 24, 600, col_alpha(fg, 0.66f), 0, 0, ALIGN_LEFT);
      text_draw(lbl, cx + ws[i] - 22, ty, 24, 600, fg, 0, 0, ALIGN_RIGHT);
    } else {
      float w = text_draw(lbl, cx + 22, ty, 24, 600, fg, 0, 0, ALIGN_LEFT);
      text_draw(cnt, cx + 22 + w + 10, ty, 24, 600, col_alpha(fg, 0.66f), 0, 0, ALIGN_LEFT);
    }
  }
  gfx_clip_pop();
#undef CHIP_X
}
/* a row's way in: rows rise 22 px and fade in one after another (40 ms apart, 0.32 s each, the page's ease-out) when
   the sheet opens or the filter changes; a row an addon just sent fades and rises 12 px; closing, they sink a little
   with the sheet. Alpha and offset only: no extra layer */
static float row_in(int i, int vis, double now, float *dy) {
  float e = (float)((now - S.enterAt - 0.025 * (vis < 8 ? vis : 8)) / 0.24);
  e = e < 0 ? 0 : e > 1 ? 1 : e;
  e = 1 - (1 - e) * (1 - e) * (1 - e);
  float f = S.nwAt[i] > 0 && now - S.nwAt[i] < 0.3 ? (float)((now - S.nwAt[i]) / 0.3) : 1;
  f = 1 - (1 - f) * (1 - f) * (1 - f);
  float out = S.closing ? 1 - S.out.v : 0;
  *dy = (1 - e) * 14 + (1 - f) * 10 + out * 8;
  return e * f;
}
/* the details panel: the best row's accent plate grows into the panel and turns to the sheets' glass on the way; its
   words come in once it has room */
static void draw_info(float x0, int rtl) {
  const Stream *s = S.infoS;
  float k = S.infoK.v, e = clampf(k, 0, 1);
  float px = x0 + lerpf(S.infoFrom[0], S.infoTo[0], e), py = lerpf(S.infoFrom[1], S.infoTo[1], e),
        pw = lerpf(S.infoFrom[2], S.infoTo[2], e), ph = lerpf(S.infoFrom[3], S.infoTo[3], e);
  hit_shield(px, py, pw, ph);
  gfx_shadow(px, py + 14, pw, ph, 20, 46, BLACK_A((int)(120 * e)));
  sglass_draw(&S.pglass, px, py, pw, ph, 20);
  if (e < 1)
    gfx_rrect(px, py, pw, ph, 20, col_alpha(ACC, 1 - e)); /* (the row's accent, fading as it grows) */
  gfx_ring(px, py, pw, ph, 20, 1, WHITE_A((int)(31 * e)));
  float ca = clampf((k - 0.55f) / 0.45f, 0, 1);
  if (ca <= 0.001f)
    return;
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float w = S.infoW, tx = rtl ? px + pw - INFO_PAD : px + INFO_PAD;
  gfx_clip_push(px + 4, py + 4, pw - 8, ph - 8);
  gfx_opacity_push(ca);
  gfx_offset_push(0, (1 - ca) * 8 - S.infoY.v);
  float y = py + INFO_PAD;
  char sub[320];
  info_sub(s, sub, sizeof sub);
  text_draw(info_title(), tx, y, 30, 700, WHITE_A(255), -0.2f, w, al);
  y += text_line_height(30) + 8;
  y += text_draw_wrapped(sub, tx, y + (32 - text_line_height(24)) / 2, w, 3, 24, 600, ACC3, 0, al, 32) * 32.0f;
  for (int i = 0; i < 3; i++) {
    const char *t = info_text(s, i);
    if (!t[0])
      continue;
    y += 26;
    char lb[64];
    snprintf(lb, sizeof lb, "%s", T(INFO_LBL[i]));
    text_upper(lb, sizeof lb);
    text_draw(lb, tx, y, 21, 800, WHITE_A(166), 1.4f, w, al);
    y += text_line_height(21) + 6;
    y += text_draw_wrapped(t, tx, y + (36 - text_line_height(26)) / 2, w, 80, 26, 400, WHITE_A(230), 0, al, 36) * 36.0f;
  }
  gfx_offset_pop();
  gfx_opacity_pop();
  gfx_clip_pop();
  /* more below: a soft hint of it at the bottom edge */
  float mx = S.infoH - (S.infoTo[3] - 2 * INFO_PAD);
  if (mx > 1 && S.infoY.v < mx - 1) {
    gfx_opacity_push(ca);
    gfx_clip_push(px, py + ph - 56, pw, 56);
    gfx_rrect_v(px, py + ph - 76, pw, 76, 20, BLACK_A(0), BLACK_A(90));
    gfx_clip_pop();
    gfx_opacity_pop();
  }
}
static const char *missed_text(void) {
  return T1("No answer from {names}", "names", S.missed.names);
}
static void draw(void) {
  float a = S.closing ? S.out.v : S.open ? S.op.v : 0;
  if (a <= 0.001f)
    return;
  layout(); /* (the rows' words are made there; normally the tick already did) */
  int rtl = app_rtl();
  float sx = sheet_x(), dx = S.x.v * (rtl ? -1 : 1);
  gfx_opacity_push(a);
  gfx_offset_push(dx, 0);
  if (S.open) {
    hit_act(0, 0, SB_W, SB_H, outside_act, 0, 0);
    hit_shield(sx, 0, SW, SB_H);
  }
  /* the sheet: soft leading corners (the far ones are off the screen), its shadow, the glass */
  float bx = rtl ? sx - 40 : sx, bw = SW + 40;
  if (S.glass.ok && S.glass.a.v >= 0.999f)
    gfx_shadow_under(rtl ? bx + 24 : bx - 24, 0, bw, SB_H, 32, 70, BLACK_A(128), bx, 0, bw, SB_H, 32);
  else
    gfx_shadow(rtl ? bx + 24 : bx - 24, 0, bw, SB_H, 32, 70, BLACK_A(128)); /* (the sheet opaque: none under it) */
  sglass_draw(&S.glass, bx, 0, bw, SB_H, 32);
  if (S.open && !S.closing && a >= 0.999f && fabsf(dx) < 0.01f && S.glass.ok && S.glass.a.v >= 0.999f)
    app_occluder(bx + 24, 0, bw - 48, SB_H); /* still and opaque */
  gfx_clip_push(rtl ? sx + SW - 1 : sx, 1, 1, SB_H - 2);
  gfx_ring(bx, 0, bw, SB_H, 32, 1, WHITE_A(18));
  gfx_clip_pop(); /* its inner edge */
  float x0 = sx + PADX, lx = rtl ? x0 + LW : x0;
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float y = 52;
  float hw = text_draw(T("Streams"), lx, y + (30 - text_line_height(24)) / 2, 24, 600, WHITE_A(184), 0, 0, al);
  if (S.spA.v > 0.001f) {
    gfx_opacity_push(S.spA.v);
    spinner(rtl ? lx - hw - 14 - 10 : lx + hw + 14 + 10, y + 15 + 1);
    gfx_opacity_pop();
  }
  { /* Refresh sources, at the line's other end; faint while they are being asked */
    int f = S.zone == 3;
    const char *lb = T("Refresh sources");
    float h = 40, w = 36 + 10 + text_width(lb, 21, 600, 0) + 22, px = rtl ? x0 : x0 + LW - w, py = y + 15 - h / 2;
    if (S.open)
      hit_act(px, py, w, h, refresh_act, 0, 0);
    if (!f)
      gfx_opacity_push(1 - 0.5f * S.spA.v);
    gfx_offset_push(f ? nudge_x(&S.nudge) : 0, 0);
    draw_pill(px, py, w, h, f, WHITE_A(20), "refresh", lb, rtl, al);
    gfx_offset_pop();
    if (!f)
      gfx_opacity_pop();
  }
  y += 30 + 6;
  text_draw(S.title, lx, y + (44 - text_line_height(36)) / 2, 36, 700, WHITE_A(255), -0.4f, LW, al);
  y += 44;
  if (S.ep[0]) {
    y += 4;
    float ew = text_draw(S.ep, lx, y, 24, 500, WHITE_A(199), 0, LW - 300, al);
    if (is_ep_list()) {
      Item it = ep_item();
      int on = lib_is_marked_watched(&it), f = S.zone == 2;
      const char *lb = T(on ? "Watched" : "Mark as watched"); /* its Watched pill */
      float th = text_line_height(24), h = 40, w = 36 + 10 + text_width(lb, 21, 600, 0) + 22,
            px = rtl ? lx - ew - 20 - w : lx + ew + 20, py = y + th / 2 - h / 2, nx = f ? nudge_x(&S.nudge) : 0;
      hit_add(px, py, w, h, NULL, ep_act, 0, 0);
      gfx_offset_push(nx, 0);
      draw_pill(px, py, w, h, f, on ? acc_a(0.4f) : WHITE_A(20), on ? "check" : "eye", lb, rtl, al);
      gfx_offset_pop();
    }
  }
  if (S.nchips > 1)
    draw_chip_row(x0, CHIPS_Y, rtl);
  /* the list */
  gfx_clip_push(x0 - 16, CLIP_Y, LW + 32, SB_H - CLIP_Y);
  gfx_offset_push(0, CLIP_Y + LIST_PAD + S.listY.v); /* (room at the sides for a held row's line too) */
  if (S.msgA.v > 0.001f && !S.n) {
    int silent = S.filter < 0 && !emptyNote[0] ? S.missed.n : 0; /* nobody answered is not "nothing found" */
    const char *m = one_addon()              ? T("No streams from this provider yet…")
                    : emptyNote[0]           ? emptyNote
                    : silent && S.missed.all ? T("Your addons did not answer")
                                             : T("No streams found.");
    if (all_hidden()) { /* every source is in a language the setting leaves out: said, with the way to see them */
      char cnt[16];
      snprintf(cnt, sizeof cnt, "%d", S.hidden);
      float my = 28 + 8 * (1 - S.msgA.v), tx = rtl ? lx - 22 : lx + 22;
      int nl = text_draw_wrapped(T1("All {n} sources are in other languages than the ones you chose in Settings", "n", cnt), tx,
                                 my, LW - 44, 4, 26, 400, WHITE_A((int)(199 * S.msgA.v)), 0, al, 36);
      const char *lb = T("Show all sources");
      float th = 40, w = 36 + 10 + text_width(lb, 21, 600, 0) + 22, py = my + nl * 36 + 18,
            px = rtl ? lx - w : lx;
      hit_act(px, py, w, th, show_all_act, 0, 0);
      draw_pill(px, py, w, th, S.zone < 2, WHITE_A(20), "eye", lb, rtl, al); /* (focused unless a pill above is) */
    } else {
      text_draw(m, rtl ? lx - 22 : lx + 22, 28 + 8 * (1 - S.msgA.v), 26, 400, WHITE_A((int)(199 * S.msgA.v)), 0,
                LW - 44, al);
      float py = 80;
      if (silent)
        py += text_draw_wrapped(S.missed.all ? T("Check your connection and try again.") : missed_text(),
                                rtl ? lx - 22 : lx + 22, 68, LW - 44, 2, 24, 400, WHITE_A((int)(150 * S.msgA.v)), 0, al,
                                34) *
              34;
      if (can_retry()) {
        const char *label = T("Try again");
        float w = text_width(label, 21, 600, 0) + 86;
        float px = rtl ? lx - 22 - w : lx + 22;
        hit_act(px, py, w, 44, retry_act, 0, 0);
        draw_pill(px, py, w, 44, S.zone == 0, WHITE_A(20), "restart", label, rtl, al);
      }
    }
  }
  if (S.phA.v > 0.001f) {
    gfx_opacity_push(S.phA.v); /* rows on their way: an addon's header and rows laid out as the real ones (their plates,
a name line and two lines of words in the waiting look), fading down the list */
    float yy = 0, rh = 18 + NM_LH + 8 + 2 * DS_LH + 20;
    static const float NW[4] = { 0.36f, 0.5f, 0.42f, 0.3f }, DW[4] = { 0.78f, 0.64f, 0.72f, 0.7f };
    ph_text(rtl ? lx - 22 : lx + 22, yy + 26, 170, 1, 24, text_line_height(24), al);
    yy += head_h();
    for (int i = 0; i < 4 && yy < SB_H - CLIP_Y; i++) {
      gfx_opacity_push(1 - 0.22f * i);
      gfx_rrect(x0, yy, LW, rh, 18, WHITE_A(14));
      float tx = rtl ? lx - 24 : x0 + 24;
      ph_text(tx, yy + 18, (LW - 48) * NW[i], 1, NM_PX, NM_LH, al);
      ph_text(tx, yy + 18 + NM_LH + 8, (LW - 48) * DW[i], 2, DS_PX, DS_LH, al);
      gfx_opacity_pop();
      yy += rh + 8;
    }
    gfx_opacity_pop();
  }
  float top = -S.listY.v - 10, bot = -S.listY.v + SB_H - CLIP_Y;
  double now = app_now();
  /* the highlight under the focus, then the rows */
  int vis0 = -1;
  for (int i = 0; i < S.n; i++)
    if (S.itemY[i] + S.itemH[i] >= top) {
      vis0 = i;
      break;
    } /* the stagger counts from the first row in view */
  for (int i = 0; i < S.n; i++) {
    float iy = S.itemY[i], ih = S.itemH[i];
    if (iy > bot)
      break;
    if (iy + ih < top)
      continue; /* every row's plate first, under the highlight too: no hole where it glides to */
    float rdy, fa = row_in(i, i - vis0, now, &rdy);
    gfx_rrect(x0, iy + rdy, LW, ih, 18, WHITE_A((int)(14 * fa + .5f)));
  }
  if (S.zone == 0 && S.n) {
    float pdy, pa = row_in(S.idx, S.idx - vis0, now, &pdy); /* the highlight comes in with its row */
    gfx_opacity_push(pa * (1 - S.infoK.v));
    gfx_offset_push(x0 + nudge_x(&S.nudge), nudge_y(&S.nudge) + pdy);
    fpill_halo(&S.pill, 18, 0.97f, acc_a(0.34f));
    fpill_draw(&S.pill, 18, 0.97f);
    gfx_offset_pop();
    gfx_opacity_pop();
  } /* the rows' own radius */
  for (int i = 0; i < S.n; i++) {
    float iy = S.itemY[i], ih = S.itemH[i];
    if (iy > bot)
      break;
    if (iy + ih < top && (S.headY[i] < 0 || S.headY[i] + head_h() < top))
      continue;
    int g = S.itemGroup[i];
    float rdy, fa = row_in(i, i - vis0, now, &rdy);
    if (fa < 1)
      gfx_opacity_push(fa);
    if (rdy > 0.01f)
      gfx_offset_push(0, rdy);
    if (S.headY[i] >= 0) {
      const Group *G = &S.groups[g];
      float hx = rtl ? lx - 22 : lx + 22, hy = S.headY[i] + 26;
      float nw = text_draw(G->name, hx, hy, 24, 600, WHITE_A(184), 0, LW - 44 - 200, al);
      if (G->shown < srclist_total(&G->l, S.showAll)) { /* (the rest: in its tab, as far as there is room) */
        char c[40];
        count_text(&G->l, G->shown, c, sizeof c);
        text_draw(c, rtl ? hx - nw - 14 : hx + nw + 14, hy, 24, 600, WHITE_A(120), 0, 186, al);
      }
    }
    int f = S.zone == 0 && i == S.idx;
    float nx = f ? nudge_x(&S.nudge) : 0, ny = f ? nudge_y(&S.nudge) : 0;
    hit_add(x0, iy, LW, ih, item_focus, item_act, i, S.rev);
    const char *nm = S.nm[i];
    const char *ds = row_desc(i);
    const char *cache = stream_cache_icon(S.items[i]);
    float cacheW = cache ? CACHE_ICO + 12 : 0;
    int ico = S.kind[i] != R_PLAIN;
    float tx = rtl ? lx - 24 + nx : x0 + 24 + nx, ty = iy + 18 + ny;
    uint32_t nc = f ? ACC_FG : ACC3;
    if (cache)
      icon_draw(cache, rtl ? x0 + 24 + nx : lx - 24 - CACHE_ICO + nx, ty + (NM_LH - CACHE_ICO) / 2, CACHE_ICO, nc);
    if (ico) {
      icon_draw("play", rtl ? tx - ICO : tx, ty + (NM_LH - ICO) / 2 + 1, ICO, nc);
      tx += rtl ? -(ICO + 10) : ICO + 10;
    }
    int nl = text_draw_wrapped(nm, tx, ty + (NM_LH - text_line_height(NM_PX)) / 2,
                               LW - 48 - (ico ? ICO + 10 : 0) - cacheW, 2, NM_PX, 600, nc, 0.2f, al, NM_LH);
    ty += nl * NM_LH + 8;
    if (ds[0])
      text_draw_wrapped(ds, rtl ? lx - 24 + nx : x0 + 24 + nx, ty + (DS_LH - text_line_height(DS_PX)) / 2, LW - 48,
                        DS_MAX, DS_PX, 400, f ? ACC_FG : WHITE_A(204), 0, al, DS_LH);
    if (S.kind[i] != R_PLAIN && f) {
      float ha = (float)((now - S.restAt - 3) / 0.4);
      ha = ha < 0 ? 0 : ha > 1 ? 1 : ha; /* resting on it 3 s: how to see all of it, faint */
      if (S.holding || S.info)
        ha = 0;
      float hc = S.hintLow[i] ? 0 : cacheW; /* (beside the name: clear of the cache mark too) */
      float hy = S.hintLow[i] ? iy + ih - 20 - HINT_LH / 2 + ny : iy + 18 + ny + NM_LH / 2; /* by the name, or under */
      if (ha > 0)
        key_hint(rtl ? x0 + 24 + hc + nx : x0 + LW - 24 - hc + nx, hy, SB_WINDOWED ? K_NONE : K_OK, hint_label(),
                 col_alpha(ACC_FG, 0.8f * ha),
                 !rtl); /* the remote's OK, then what holding it does (a desktop: the words alone) */
      float hk = S.holding ? app_hold_k(S.holdAt) : 0;
      if (hk > 0)
        hold_trace_draw(x0 + nx, iy + ny, LW, ih, 18, ease_apply(EASE_IN_OUT, hk));
    }
    if (rdy > 0.01f)
      gfx_offset_pop();
    if (fa < 1)
      gfx_opacity_pop();
  }
  if (S.n && S.filter < 0 && !S.loading && S.missed.n) /* who is not in the list, quietly under its last row */
    text_draw_wrapped(missed_text(), rtl ? lx - 22 : lx + 22, S.itemY[S.n - 1] + S.itemH[S.n - 1] + 26, LW - 44, 2, 24,
                      400, WHITE_A((int)(150 * (1 - S.spA.v))), 0, al, 34);
  gfx_offset_pop();
  gfx_clip_pop();
  if (S.infoK.v > 0.001f && S.infoS)
    draw_info(x0, rtl);
  gfx_offset_pop();
  gfx_opacity_pop();
}
/* movie streams minimised (opened, then closed with Left/Back): hint how to bring them back */
