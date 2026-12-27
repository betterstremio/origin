/* See vidfeed.h. */
#include "screens/vidfeed.h"
#include "core/form.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/store.h"
#include "core/videos.h"
#include "screens/profiles.h"
#include "platform/plat.h"
#include "screens/phone.h"
#include "screens/player.h"
#include "screens/search.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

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
  l->loading = loading;
  l->failed = l->channels = 0;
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
  l->channels = l->items.n > 0;
  for (int i = 0; i < l->items.n; i++)
    l->channels = l->channels && a[i].video == VID_CHANNEL;
  return n;
}

/* ---- the tab ---- */
static struct {
  VideoCat *cat;
  int n, cur, opt;
  unsigned long long sig; /* the catalogues as last read */
  unsigned serial, lang, tok;
  char opts[OPTS][64];
  int nopts, orders; /* the first, "", is none chosen: "All", or "Default" when they are orders and no subjects */
  CatalogDef def;
  VidList l;
  int skip, more, paging;
  double at, pageAt;
} F;
static unsigned long long mix(unsigned long long h, const char *s) {
  for (; *s; s++)
    h = (h ^ (unsigned char)*s) * 1099511628211ull;
  return h * 31 + 7;
}
static void opts_read(void) {
  int req = 0;
  const cJSON *opts = NULL, *o;
  F.nopts = F.orders = 0;
  if (F.cur >= F.n || !addon_cat_extra(F.cat[F.cur].cat, "genre", &req, &opts, NULL) || !opts)
    return;
  if (!req)
    F.opts[F.nopts++][0] = 0;
  cJSON_ArrayForEach(o, opts)
    if (F.nopts < OPTS && cJSON_IsString(o) && o->valuestring[0] && strlen(o->valuestring) < sizeof F.opts[0]) {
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
    F.more = !first && F.more;
  } else {
    int n = list_add(&F.l, l);
    (void)more; /* (hasMore is not believed: the channels addon says false with hundreds to come) */
    F.skip += l->total;
    F.more = F.def.skip && n > 0 && F.l.items.n < items_max();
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
void vf_refresh(void) {
  F.tok++;
  F.skip = 0;
  F.more = F.paging = 0;
  F.at = app_now();
  list_reset(&F.l, F.n > 0);
  if (F.cur >= F.n)
    return;
  F.def = F.cat[F.cur].def;
  if (F.nopts && F.opts[F.opt][0])
    sb_video_cat_with(&F.cat[F.cur], F.opts[F.opt], &F.def);
  ask();
}
static void cats_read(void) { /* the addons may have changed: the same catalogue goes on when it is still there */
  char was[96] = "", opt[64] = "";
  if (F.cur < F.n) {
    snprintf(was, sizeof was, "%s", F.cat[F.cur].name);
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
  int cur = 0;
  for (int i = 0; i < F.n; i++)
    if (*was && !strcmp(F.cat[i].name, was)) {
      cur = i;
      break;
    }
  int same = h == F.sig;
  if (!same)
    F.cur = cur;
  opts_read();
  if (same)
    return;
  F.sig = h;
  F.opt = 0;
  for (int i = 0; i < F.nopts; i++)
    if (*opt && !strcmp(F.opts[i], opt))
      F.opt = i;
  vf_refresh();
}
void vf_enter(void) {
  cats_read();
  if (F.n && !F.l.loading && (F.l.failed || app_now() - F.at > OLD_S))
    vf_refresh();
}
void vf_tick(int last) {
  if (F.serial != store_serial())
    cats_read();
  if (F.more && !F.paging && last >= F.l.items.n - 12 && app_now() >= F.pageAt)
    ask();
}
const VidList *vf_list(void) {
  return &F.l;
}
int vf_cats(void) {
  return F.n;
}
const char *vf_cat_name(int i) {
  static char b[200];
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
int vf_cat(void) {
  return F.cur;
}
void vf_set_cat(int i) {
  if (i == F.cur || i < 0 || i >= F.n)
    return;
  if (F.serial != store_serial())
    cats_read();
  if (i >= F.n)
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
  unsigned tok, lib, lang;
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
    C.it = *it;
    C.it.cw = 0;
    C.it.videoId[0] = 0;
    channel_ask();
  } else if (C.it.id[0] && (C.l.failed || (!C.l.items.n && !C.l.loading)))
    channel_ask();
}
void vc_refresh(void) {
  if (C.it.id[0])
    channel_ask();
}
void vc_tick(void) {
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
    snprintf(C.count, sizeof C.count, "%s", C.l.items.n == 1 ? T("1 video") : Tn("{n} videos", C.l.items.n));
  }
  return C.count;
}

/* ---- a card ---- */
const char *vid_title(const Item *it) {
  return it->ep && it->epName[0] ? it->epName : it->name;
}
static void date_text(const char *iso, char *out,
                      size_t cap) { /* "Dec 3, 2026", as the episodes' dates; a year alone */
  static const char *const M[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  int y = 0, m = 0, d = 0;
  if (sscanf(iso, "%d-%d-%d", &y, &m, &d) != 3 || m < 1 || m > 12) {
    snprintf(out, cap, "%s", iso);
    return;
  }
  char mon[32], ds[16], t[96];
  snprintf(mon, sizeof mon, "%s", T(M[m - 1]));
  snprintf(ds, sizeof ds, "%d", d);
  snprintf(t, sizeof t, "%s", T2("{mon} {d}, {y}", "mon", mon, "d", ds));
  char *yp = strstr(t, "{y}");
  if (yp) {
    *yp = 0;
    snprintf(out, cap, "%s%d%s", t, y, yp + 3);
  } else
    snprintf(out, cap, "%s", t);
}
void vid_meta(const Item *it, int withChannel, char *out, size_t cap) {
  VidLine p;
  char date[96] = "", len[48] = "";
  vid_line_parts(it->metaLine, &p);
  if (p.date[0])
    date_text(p.date, date, sizeof date);
  int mn = sb_runtime_min(p.length);
  if (mn > 0)
    sb_fmt_runtime(mn, len, sizeof len);
  else
    snprintf(len, sizeof len, "%s", p.length);
  const char *part[3] = { withChannel ? p.channel : "", date, len };
  out[0] = 0;
  for (int i = 0; i < 3; i++) {
    size_t n = strlen(out);
    if (part[i][0] && n < cap)
      snprintf(out + n, cap - n, "%s%s", n ? "  ·  " : "", part[i]);
  }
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
  if (kids_active()) {
    toast(T("This title is not for this profile"), 3000, NULL);
    return;
  }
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
