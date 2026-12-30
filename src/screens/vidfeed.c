/* See vidfeed.h. */
#include "screens/vidfeed.h"
#include "core/form.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/reltime.h"
#include "core/store.h"
#include "core/videos.h"
#include "platform/plat.h"
#include "screens/phone.h"
#include "screens/player.h"
#include "screens/revpanel.h"
#include "screens/search.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define CATS 24
#define OPTS 60
#define OLD_S 1200.0
static int items_max(void) { /* (3.6 KB each) */
  int mb = plat_mem_total_mb();
  return mb > 0 && mb < 1200 ? 200 : 500;
}
static void list_reset(VidList *l, int loading) {
  itemlist_clear(&l->items);
  l->gen++;
  l->rev++;
  l->loading = loading;
  l->failed = l->channels = l->more = l->bare = l->asking = 0;
}
static void list_shape(VidList *l) { /* what its entries have in common */
  char m[200];
  l->rev++;
  l->channels = l->bare = l->items.n > 0;
  for (int i = 0; i < l->items.n && (l->channels || l->bare); i++) {
    const Item *it = &l->items.items[i];
    l->channels = l->channels && it->video == VID_CHANNEL;
    vid_meta(it, !it->ep || it->cw, m, sizeof m);
    l->bare = l->bare && !m[0];
  }
}
/* what is new of `add` goes to the end of the list; how many that was */
static int list_add(VidList *l, const ItemList *add) {
  int n = 0, max = items_max();
  Item *a = realloc(l->items.items, (size_t)(l->items.n + add->n + 1) * sizeof *a);
  if (!a)
    return 0;
  l->items.items = a;
  for (int i = 0; i < add->n && l->items.n < max; i++) {
    const Item *it = &add->items[i];
    int dup = !it->video; /* (a film among them is no card of this page) */
    for (int j = 0; j < l->items.n && !dup; j++)
      dup = !strcmp(a[j].id, it->id);
    if (dup)
      continue;
    a[l->items.n++] = *it;
    n++;
  }
  list_shape(l);
  return n;
}

/* ---- the tab ---- */
#define CUR_OWN (-1)
static struct {
  VideoCat *cat;
  int n, cur, opt; /* cur: CUR_OWN for Continue Watching, which is no addon's */
  unsigned long long sig; /* the catalogues as last read */
  unsigned serial, lang, tok;
  char opts[OPTS][64];
  int nopts, orders; /* the first, "", is none chosen: "All", or "Default" when they are orders and no subjects */
  CatalogDef def;
  VidList l;
  int skip, paging;
  double at, pageAt;
} F;
/* the videos left half way, newest first: `raw` as the library has them (a channel, for a video of its page), `show`
   as their cards (that video) */
static struct {
  ItemList raw, show;
  unsigned lib;
  int read, out, ntried; /* the details the cards miss: a few asked for at once, each once per change of the library */
  unsigned long long tried[64];
} W;
static unsigned long long mix(unsigned long long h, const char *s) {
  for (; *s; s++)
    h = (h ^ (unsigned char)*s) * 1099511628211ull;
  return h * 31 + 7;
}
static void opts_read(void) {
  int req = 0;
  const cJSON *opts = NULL, *o;
  F.nopts = F.orders = 0;
  if (F.cur < 0 || F.cur >= F.n || !addon_cat_extra(F.cat[F.cur].cat, "genre", &req, &opts, NULL) || !opts)
    return;
  if (!req)
    F.opts[F.nopts++][0] = 0;
  cJSON_ArrayForEach(o, opts)
    if (!req && cJSON_IsString(o) && (!strcasecmp(o->valuestring, "default") || !strcasecmp(o->valuestring, "all")))
      continue; /* (the addon's own name for none chosen) */
    else if (F.nopts < OPTS && cJSON_IsString(o) && o->valuestring[0] && strlen(o->valuestring) < sizeof F.opts[0]) {
      static const char *const K[] = { "revers", "relevan", "upload", "newest", "oldest", "latest" };
      for (size_t i = 0; i < sizeof K / sizeof *K; i++)
        F.orders |= !strncasecmp(o->valuestring, K[i], strlen(K[i]));
      snprintf(F.opts[F.nopts++], sizeof F.opts[0], "%s", o->valuestring);
    }
  if (F.nopts < 2)
    F.nopts = 0;
}
static void page_done(ItemList *l, int more) {
  int first = F.l.loading;
  F.paging = 0;
  F.l.loading = 0;
  if (!l || l->total < 0) {
    F.l.failed = first;
    F.pageAt = app_now() + 10;
    F.l.more = !first && F.l.more;
  } else {
    int n = list_add(&F.l, l);
    (void)more; /* (hasMore is not believed: the channels addon says false with hundreds to come) */
    F.skip += l->total;
    F.l.more = F.def.skip && n > 0 && F.l.items.n < items_max();
  }
  itemlist_free(l);
}
static void on_page(ItemList *l, int more, void *ud) {
  if ((unsigned)(uintptr_t)ud != F.tok)
    itemlist_free(l);
  else
    page_done(l, more);
}
static void on_whole(ItemList *l, int cached, void *ud) {
  (void)cached;
  on_page(l, 0, ud);
}
static void ask(void) {
  F.paging = 1;
  F.tok++;
  if (F.def.skip)
    sb_catalog_page(&F.def, F.skip, on_page, (void *)(uintptr_t)F.tok);
  else
    sb_search_catalog(F.def.url, F.def.type, items_max(), 0, on_whole, (void *)(uintptr_t)F.tok);
}
static int own_there(void) {
  return W.show.n > 0;
}
static void own_show(void) { /* (in place: the page keeps where it was) */
  itemlist_clear(&F.l.items);
  F.l.items.items = malloc((size_t)(W.show.n + 1) * sizeof(Item));
  if (F.l.items.items && W.show.n) {
    memcpy(F.l.items.items, W.show.items, (size_t)W.show.n * sizeof(Item));
    F.l.items.n = W.show.n;
  }
  F.l.loading = F.l.failed = F.l.more = 0;
  list_shape(&F.l);
}
static void own_read(void);
static void on_own_meta(cJSON *m, void *ud) {
  (void)m;
  if ((unsigned)(uintptr_t)ud != W.lib)
    return;
  W.out -= W.out > 0;
  own_read(); /* (with none too: the next one's turn) */
}
/* a card of it: a channel's entry becomes the video that was left, as its page would show it. 0: its details are not
   at hand */
static int own_card(Item *it) {
  const cJSON *m = sb_meta_cached(it->type, it->id), *v;
  if (!m)
    return 0;
  if (it->video == VID_CHANNEL) {
    cJSON_ArrayForEach(v, js_arr(m, "videos"))
      if (!strcmp(js_str(v, "id", ""), it->videoId)) {
        snprintf(it->epName, sizeof it->epName, "%s", js_str(v, "title", js_str(v, "name", "")));
        if (!it->epName[0])
          break;
        const char *th = js_str(v, "thumbnailHigh", js_str(v, "thumbnail", ""));
        if (*th) /* (else the channel's own) */
          vid_picture(th, it->poster, sizeof it->poster);
        vid_line(v, it->metaLine, sizeof it->metaLine);
        it->ep = 1;
        it->video = VID_VIDEO;
        break;
      }
  } else {
    vid_line(m, it->metaLine, sizeof it->metaLine);
    vid_channel(m, it->channel, sizeof it->channel);
  }
  return 1;
}
static void own_read(void) {
  if (!W.read || W.lib != lib_version())
    W.out = W.ntried = 0;
  W.read = 1;
  W.lib = lib_version();
  itemlist_clear(&W.raw);
  itemlist_clear(&W.show);
  lib_cw_items_k(&W.raw, LIB_CW_ALL);
  int n = 0;
  for (int i = 0; i < W.raw.n; i++)
    if (W.raw.items[i].video && !W.raw.items[i].up) {
      if (n != i)
        W.raw.items[n] = W.raw.items[i];
      n++;
    }
  W.raw.n = n;
  W.show.items = malloc((size_t)(n + 1) * sizeof(Item));
  if (W.show.items) {
    if (n)
      memcpy(W.show.items, W.raw.items, (size_t)n * sizeof(Item));
    W.show.n = n;
  }
  int ask[6], na = 0;
  for (int i = 0; i < W.show.n; i++) {
    unsigned long long h = 1469598103934665603ull;
    int k = 0;
    if (own_card(&W.show.items[i]) || W.out + na >= 6 || W.ntried >= (int)(sizeof W.tried / sizeof *W.tried))
      continue;
    for (const char *p = W.show.items[i].id; *p; p++)
      h = (h ^ (unsigned char)*p) * 1099511628211ull;
    while (k < W.ntried && W.tried[k] != h)
      k++;
    if (k < W.ntried)
      continue;
    W.tried[W.ntried++] = h;
    ask[na++] = i;
  }
  W.out += na;
  for (int i = 0; i < W.show.n; i++) /* (the menu of a channel's entry says which video it is) */
    if (W.show.items[i].ep)
      snprintf(W.raw.items[i].epName, sizeof W.raw.items[i].epName, "%s", W.show.items[i].epName);
  if (F.cur < 0) {
    if (own_there())
      own_show();
    else { /* the last one was finished or taken off: on to the addons' */
      F.cur = 0;
      F.opt = 0;
      opts_read();
      vf_refresh();
    }
  }
  for (int k = 0; k < na && ask[k] < W.show.n; k++) { /* (an answer at once reads the list again) */
    char type[16], id[64];
    snprintf(type, sizeof type, "%s", W.show.items[ask[k]].type);
    snprintf(id, sizeof id, "%s", W.show.items[ask[k]].id);
    sb_meta(type, id, on_own_meta, (void *)(uintptr_t)W.lib);
  }
}
const Item *vf_held(const Item *it) {
  if (it->ep && it->cw && it->video)
    for (int i = 0; i < W.raw.n; i++)
      if (!strcmp(W.raw.items[i].id, it->id))
        return &W.raw.items[i];
  return it;
}
void vf_refresh(void) {
  F.tok++;
  F.skip = 0;
  F.paging = 0;
  F.at = app_now();
  list_reset(&F.l, F.cur >= 0 && F.n > 0);
  if (F.cur < 0) { /* (the details that did not come are asked for again) */
    W.read = 0;
    own_read();
    return;
  }
  if (F.cur >= F.n)
    return;
  F.def = F.cat[F.cur].def;
  F.l.channels = !strcmp(F.def.type, "channel");
  if (F.nopts && F.opts[F.opt][0])
    sb_video_cat_with(&F.cat[F.cur], F.opts[F.opt], &F.def);
  ask();
}
static void cats_read(void) { /* the addons may have changed: the same catalogue goes on when it is still there */
  char was[96] = "", url[sizeof F.cat->def.url] = "", opt[64] = "";
  if (F.cur >= 0 && F.cur < F.n) {
    snprintf(was, sizeof was, "%s", F.cat[F.cur].name);
    snprintf(url, sizeof url, "%s", F.cat[F.cur].def.url);
    if (F.nopts)
      snprintf(opt, sizeof opt, "%s", F.opts[F.opt]);
  }
  if (!F.cat && !(F.cat = malloc(CATS * sizeof *F.cat)))
    return;
  F.serial = store_serial();
  F.n = sb_video_cats(F.cat, CATS); /* (the addons' JSON it points into is good until the store next changes) */
  unsigned long long h = 14695981039346656037ull;
  for (int i = 0; i < F.n; i++)
    h = mix(mix(h, F.cat[i].def.url), F.cat[i].name);
  h = h * 31 + 1;
  int cur = -1, named = -1; /* (two addons may have one of the same name; an addon's address may change) */
  for (int i = F.n - 1; i >= 0; i--) {
    if (*url && !strcmp(F.cat[i].def.url, url))
      cur = i;
    if (*was && !strcmp(F.cat[i].name, was))
      named = i;
  }
  cur = cur >= 0 ? cur : named >= 0 ? named : 0;
  int same = h == F.sig;
  if (!same && F.cur >= 0)
    F.cur = cur;
  opts_read();
  F.sig = h;
  if (same || F.cur < 0)
    return;
  F.opt = 0;
  for (int i = 0; i < F.nopts; i++)
    if (*opt && !strcmp(F.opts[i], opt))
      F.opt = i;
  vf_refresh();
}
void vf_enter(void) {
  cats_read();
  if (!W.read || W.lib != lib_version())
    own_read();
  if (F.cur >= 0 && F.n && !F.l.loading && (F.l.failed || app_now() - F.at > OLD_S))
    vf_refresh();
}
void vf_tick(int last) {
  if (F.serial != store_serial())
    cats_read();
  if (W.lib != lib_version())
    own_read();
  if (F.l.more && !F.paging && last >= F.l.items.n - 12 && app_now() >= F.pageAt)
    ask();
}
const VidList *vf_list(void) {
  return &F.l;
}
int vf_cats(void) {
  return F.n ? F.n + own_there() : 0;
}
const char *vf_cat_name(int i) {
  static char b[200];
  if ((i -= own_there()) < 0)
    return T("Continue Watching");
  const VideoCat *c = &F.cat[i];
  const char *nm = *c->name ? c->name : T(!strcmp(c->def.type, "channel") ? "Channels" : "Videos");
  int twice = 0; /* two addons with a catalogue of one name: each says whose it is */
  for (int k = 0; k < F.n; k++)
    twice = twice || (k != i && !strcmp(F.cat[k].name, c->name) && strcmp(F.cat[k].addon, c->addon));
  if (twice)
    snprintf(b, sizeof b, "%s · %s", nm, c->addon);
  else
    snprintf(b, sizeof b, "%s", nm);
  return b;
}
int vf_own(void) {
  return own_there();
}
int vf_cat(void) {
  return F.cur + own_there();
}
void vf_set_cat(int i) {
  if (F.serial != store_serial())
    cats_read();
  i -= own_there();
  if (i == F.cur || i < -own_there() || i >= F.n)
    return;
  F.cur = i;
  F.opt = 0;
  opts_read();
  vf_refresh();
}
int vf_opts(void) {
  return F.nopts;
}
const char *vf_opt_name(int i) {
  return F.opts[i][0] ? F.opts[i] : T(F.orders ? "Default" : "All");
}
int vf_opt(void) {
  return F.opt;
}
void vf_set_opt(int i) {
  if (F.serial != store_serial())
    cats_read();
  if (i == F.opt || i < 0 || i >= F.nopts)
    return;
  F.opt = i;
  vf_refresh();
}
void vf_search(void) {
  search_set_live_only(SEARCH_VIDEOS);
  if (form_touch())
    phone_go_tab(SCR_SEARCH);
  else
    app_go(SCR_SEARCH, NULL, 0);
}

/* ---- a channel's page ---- */
static struct {
  Item it;
  VidList l;
  char *seen; /* one per video */
  unsigned tok, lib, lang, ver; /* ver: sb_meta_version() of what is shown */
  int total; /* the videos the addon lists: the page holds items_max() of them */
  double at; /* when its addon was asked */
  const cJSON *src; /* the details shown: only ever compared, they may be gone */
  char count[64];
} C;
static void channel_seen(const cJSON *videos) { /* which were watched, as the library has them */
  C.lib = lib_version();
  const cJSON *lit = lib_get(C.it.id), *v;
  int nv = cJSON_GetArraySize(videos), *flags = nv ? calloc((size_t)nv, sizeof *flags) : NULL, *ix;
  if (!flags || !C.seen)
    return;
  ix = malloc((size_t)(C.l.items.n + 1) * sizeof *ix);
  if (ix) {
    if (lit)
      lib_ep_watched_map(lit, videos, flags);
    int k = vid_order(videos, ix, C.l.items.n);
    for (int i = 0; i < C.l.items.n; i++)
      C.seen[i] = i < k && (v = cJSON_GetArrayItem(videos, ix[i])) && flags[ix[i]] &&
                  !strcmp(js_str(v, "id", ""), C.l.items.items[i].videoId);
    free(ix);
  }
  free(flags);
}
static void on_channel(cJSON *m, void *ud) {
  if ((unsigned)(uintptr_t)ud != C.tok)
    return;
  C.l.loading = 0;
  if (C.l.asking) {
    C.l.asking = 0;
    if (!m || C.ver == sb_meta_version())
      return; /* (nothing newer) */
    itemlist_clear(&C.l.items);
  }
  C.ver = sb_meta_version();
  C.src = m;
  if (!m) {
    C.l.failed = 1;
    return;
  }
  Item f; /* what the card did not say */
  sb_fill_item(&f, m, C.it.type);
  if (f.name[0] && !C.it.name[0]) /* (else the card's: some details say "Name - Videos") */
    snprintf(C.it.name, sizeof C.it.name, "%s", f.name);
  if (f.description[0])
    snprintf(C.it.description, sizeof C.it.description, "%s", f.description);
  if (f.video)
    C.it.video = f.video;
  if (!C.it.poster[0])
    snprintf(C.it.poster, sizeof C.it.poster, "%s", f.poster);
  const cJSON *videos = js_arr(m, "videos");
  int max = items_max(), *ix = malloc((size_t)max * sizeof *ix), n = ix ? vid_order(videos, ix, max) : 0;
  C.total = cJSON_GetArraySize(videos);
  C.l.items.items = calloc((size_t)n + 1, sizeof(Item));
  free(C.seen);
  C.seen = calloc((size_t)n + 1, 1);
  if (!C.l.items.items || !C.seen)
    n = 0;
  /* (one walk of the list: a place looked up on its own walks it from the start) */
  const cJSON **at = calloc((size_t)cJSON_GetArraySize(videos) + 1, sizeof *at), *v;
  int k = 0;
  if (at)
    cJSON_ArrayForEach(v, videos)
      at[k++] = v;
  else
    n = 0;
  for (int i = 0; i < n; i++) {
    Item *it = &C.l.items.items[C.l.items.n];
    v = at[ix[i]];
    const char *id = js_str(v, "id", ""), *th = js_str(v, "thumbnailHigh", js_str(v, "thumbnail", ""));
    if (strlen(id) >= sizeof it->videoId)
      continue;
    snprintf(it->id, sizeof it->id, "%s", C.it.id);
    snprintf(it->type, sizeof it->type, "%s", C.it.type);
    snprintf(it->name, sizeof it->name, "%s", C.it.name);
    snprintf(it->videoId, sizeof it->videoId, "%s", id);
    snprintf(it->epName, sizeof it->epName, "%s", js_str(v, "title", js_str(v, "name", "")));
    vid_picture(th, it->poster, sizeof it->poster);
    snprintf(it->background, sizeof it->background, "%s", it->poster);
    vid_line(v, it->metaLine, sizeof it->metaLine);
    it->ep = 1;
    it->video = VID_VIDEO;
    C.l.items.n++;
  }
  free(at);
  free(ix);
  list_shape(&C.l);
  channel_seen(videos);
  C.lang = 0;
}
static void channel_ask(void) {
  C.tok++;
  list_reset(&C.l, 1);
  sb_meta(C.it.type, C.it.id, on_channel, (void *)(uintptr_t)C.tok);
}
void vc_open(const Item *it) {
  if (it) {
    int lately = !strcmp(C.it.id, it->id) && app_now() - C.at < OLD_S;
    C.it = *it;
    C.it.cw = 0;
    C.it.videoId[0] = 0;
    channel_ask();
    if (C.l.items.n && !lately)
      vc_refresh(); /* (from memory, whatever its age: its addon may have more by now) */
    else if (!C.l.items.n)
      C.at = app_now();
  } else if (C.it.id[0] && (C.l.failed || (!C.l.items.n && !C.l.loading)))
    channel_ask();
}
void vc_refresh(void) {
  if (C.it.id[0] && C.l.items.n) {
    C.tok++;
    C.l.asking = 1;
    C.at = app_now();
    sb_meta_again(C.it.type, C.it.id, on_channel, (void *)(uintptr_t)C.tok);
  } else if (C.it.id[0])
    channel_ask();
}
void vc_tick(void) {
  if (C.l.items.n && !C.l.asking && C.ver != sb_meta_version()) {
    /* (a list from the disk was shown, and its addon has answered since) */
    cJSON *now = sb_meta_cached(C.it.type, C.it.id);
    if (now && now != C.src) {
      C.l.asking = 1;
      on_channel(now, (void *)(uintptr_t)C.tok);
    }
    C.ver = sb_meta_version();
  }
  if (C.lib != lib_version() && C.l.items.n) {
    const cJSON *m = sb_meta_cached(C.it.type, C.it.id);
    if (m)
      channel_seen(js_arr(m, "videos"));
    C.lib = lib_version();
  }
}
const VidList *vc_list(void) {
  return &C.l;
}
const Item *vc_channel(void) {
  return &C.it;
}
const char *vc_count(void) {
  if (!C.l.items.n)
    return "";
  if (C.lang != i18n_gen()) {
    C.lang = i18n_gen();
    snprintf(C.count, sizeof C.count, "%s",
             C.l.items.n == 1 ? T("1 video") : Tn("{n} videos", C.l.items.n < items_max() ? C.l.items.n : C.total));
  }
  return C.count;
}

/* ---- a card ---- */
const char *vid_title(const Item *it) {
  return it->ep && it->epName[0] ? it->epName : it->name;
}
/* how long ago; a date still to come (a premiere) as the episodes' dates, "Dec 3, 2026"; a year alone as it is */
static void date_text(const char *iso, char *out, size_t cap) {
  static const char *const M[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  time_t at, now = time(NULL);
  if (!sb_parse_release(iso, &at)) {
    snprintf(out, cap, "%s", iso);
    return;
  }
  struct tm d = *gmtime(&at), t = *localtime(&now);
  t.tm_hour = t.tm_min = t.tm_sec = 0;
  int days = (int)((timegm(&t) - at) / 86400);
  if (days >= -1) { /* (tomorrow's date is today somewhere) */
    days_ago_text(days < 0 ? 0 : days, out, cap);
    return;
  }
  char mon[32], ds[16], b[96];
  snprintf(mon, sizeof mon, "%s", T(M[d.tm_mon]));
  snprintf(ds, sizeof ds, "%d", d.tm_mday);
  snprintf(b, sizeof b, "%s", T2("{mon} {d}, {y}", "mon", mon, "d", ds));
  char *yp = strstr(b, "{y}");
  if (yp) {
    *yp = 0;
    snprintf(out, cap, "%s%d%s", b, d.tm_year + 1900, yp + 3);
  } else
    snprintf(out, cap, "%s", b);
}
void vid_length(const Item *it, char *out, size_t cap) {
  VidLine p;
  vid_line_parts(it->metaLine, &p);
  int mn = strchr(p.length, ':') ? 0 : sb_runtime_min(p.length);
  if (mn > 0)
    sb_fmt_runtime(mn, out, cap);
  else
    snprintf(out, cap, "%s", p.length);
}
void vid_meta(const Item *it, int withChannel, char *out, size_t cap) {
  VidLine p;
  char date[96] = "";
  vid_line_parts(it->metaLine, &p);
  const char *who = !withChannel ? "" : p.channel[0] ? p.channel : it->ep ? it->name : "";
  if (p.date[0])
    date_text(p.date, date, sizeof date);
  snprintf(out, cap, "%s%s%s", who, who[0] && date[0] ? "  ·  " : "", date);
}
int vid_channel_of(const Item *it, Item *out) {
  char id[sizeof it->channel], *sl;
  VidLine p;
  snprintf(id, sizeof id, "%s", it->channel);
  if (it->video != VID_VIDEO || it->ep || (!id[0] && !vid_channel(sb_meta_cached(it->type, it->id), id, sizeof id)))
    return 0;
  vid_line_parts(it->metaLine, &p);
  memset(out, 0, sizeof *out);
  sl = strchr(id, '/');
  if (sl)
    *sl++ = 0;
  snprintf(out->id, sizeof out->id, "%s", sl ? sl : id);
  snprintf(out->type, sizeof out->type, "%s", sl ? id : it->type);
  snprintf(out->name, sizeof out->name, "%s", p.channel);
  out->video = VID_CHANNEL;
  return 1;
}
int vid_state(const VidList *l, int i, float *pct) {
  const Item *it = &l->items.items[i];
  const cJSON *lit = lib_get(it->id);
  CwInfo ci;
  *pct = 0;
  if (it->video == VID_CHANNEL || !lit)
    return 0;
  if (lib_cw_info_node(lit, it, &ci) && (!it->ep || !strcmp(ci.vid, it->videoId)))
    *pct = ci.pct > 1 ? 1 : ci.pct;
  if (it->ep)
    return l == &C.l && C.seen && C.seen[i];
  return lib_movie_watched(lit);
}

/* a video plays at once; when its details are not at hand they are asked for first: they say which of its addon's
   entries is the video, and hold its sources */
static struct {
  Item it;
  unsigned tok;
  Scr from;
  int busy;
} P;
static void play_now(const Item *it, const cJSON *m) {
  const char *vid = it->videoId;
  const cJSON *videos = js_arr(m, "videos");
  int one[2];
  if (!it->ep && (!*vid || !strcmp(vid, it->id))) {
    vid = js_str(js_obj(lib_get(it->id), "state"), "video_id", "");
    if (!*vid)
      vid = js_str(js_obj(m, "behaviorHints"), "defaultVideoId", "");
    int n = *vid ? 0 : vid_order(videos, one, 2);
    if (n > 1) { /* a playlist, or a channel its card did not tell apart: a page of videos too */
      app_go(SCR_CHAN, it, 0);
      return;
    }
    if (n)
      vid = js_str(cJSON_GetArrayItem(videos, one[0]), "id", "");
    if (!*vid)
      vid = it->id;
  }
  char v[80];
  snprintf(v, sizeof v, "%s", vid);
  player_choose_best(it->type, it->id, v);
}
static void on_play_meta(cJSON *m, void *ud) {
  if ((unsigned)(uintptr_t)ud != P.tok || !P.busy)
    return;
  P.busy = 0;
  toast_drop(T("Loading the video…"));
  if (SCR != P.from || app_overlay || player_open())
    return; /* (gone elsewhere meanwhile) */
  play_now(&P.it, m);
}
void videos_open(const Item *it) {
  if (it->video == VID_CHANNEL && !(it->cw && it->videoId[0] && strcmp(it->videoId, it->id))) {
    app_go(SCR_CHAN, it, 0);
    return;
  }
  const cJSON *m = sb_meta_cached(it->type, it->id);
  P.busy = 0;
  P.tok++;
  if (m) {
    play_now(it, m);
    return;
  }
  P.it = *it;
  P.from = SCR;
  P.busy = 1;
  toast(T("Loading the video…"), 30000, NULL);
  sb_meta(it->type, it->id, on_play_meta, (void *)(uintptr_t)P.tok);
}
