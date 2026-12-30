#include "core/addon_guide.h"
#include "core/addons.h"
#include "core/json.h"
#include "core/net.h"
#include "core/reltime.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AGAIN 900 /* seconds until a guide in view is asked for again (as the official app does) */
#define RETRY 60 /* the same after a request that failed, doubled each time */
#define AHEAD (26 * 3600) /* programmes that begin later than this are not kept */
#define GUIDES 48
#define CHANNELS 2000
#define SLOTS 4096 /* (a power of two, twice as many as the channels) */
#define PAGED 1000 /* the channels of one guide, its pages one after another */
#define SHOWS_MAX 400 /* of one channel */

/* ---- what is kept: a channel's programmes, their titles in one block ---- */
typedef struct {
  time_t start, stop;
  uint32_t title; /* where it begins in the block */
} Prog;
typedef struct {
  char *id;
  Prog *p;
  char *text;
  int n;
} Chan;
static Chan chans[CHANNELS];
static int nchans;
static short slot[SLOTS]; /* a channel's number + 1, by its id */
static unsigned gen;

static unsigned hash_of(const char *s) {
  unsigned h = 2166136261u;
  for (; *s; s++)
    h = (h ^ (unsigned char)*s) * 16777619u;
  return h;
}
static Chan *chan_of(const char *id, int add) {
  unsigned at = hash_of(id) & (SLOTS - 1);
  for (; slot[at]; at = (at + 1) & (SLOTS - 1))
    if (!strcmp(chans[slot[at] - 1].id, id))
      return &chans[slot[at] - 1];
  if (!add || nchans == CHANNELS || !(chans[nchans].id = strdup(id)))
    return NULL;
  slot[at] = (short)++nchans;
  return &chans[nchans - 1];
}
/* the programmes of one channel's answer (videos with a start and an end) take the place of those kept for the same
   hours; the rest of the kept ones stay, less what ended */
static void chan_take(const char *id, const cJSON *videos, time_t now) {
  static Prog in[SHOWS_MAX];
  static const char *name[SHOWS_MAX];
  const cJSON *v;
  int n = 0, fresh;
  size_t text = 0;
  cJSON_ArrayForEach(v, videos) {
    const char *t = js_str(v, "title", js_str(v, "name", ""));
    time_t a, b;
    if (n == SHOWS_MAX)
      break;
    if (!*t || !sb_parse_release(js_str(v, "endTime", ""), &b) || b <= now ||
        !sb_parse_release(js_str(v, "startTime", ""), &a) || a >= b || a > now + AHEAD)
      continue;
    in[n] = (Prog){ a, b, 0 };
    name[n++] = t;
  }
  Chan *c = n ? chan_of(id, 1) : NULL;
  if (!c)
    return;
  fresh = n;
  for (int i = 0; i < c->n && n < SHOWS_MAX; i++) {
    int keep = c->p[i].stop > now;
    for (int k = 0; k < fresh && keep; k++)
      keep = c->p[i].stop <= in[k].start || c->p[i].start >= in[k].stop;
    if (!keep)
      continue;
    in[n] = c->p[i];
    name[n++] = c->text + c->p[i].title;
  }
  for (int i = 0; i < n; i++)
    text += strlen(name[i]) + 1;
  Prog *p = malloc((size_t)n * sizeof *p);
  char *s = malloc(text);
  if (!p || !s) {
    free(p);
    free(s);
    return;
  }
  text = 0;
  for (int i = 0; i < n; i++) {
    size_t l = strlen(name[i]) + 1;
    p[i] = in[i];
    p[i].title = (uint32_t)text;
    memcpy(s + text, name[i], l);
    text += l;
  }
  free(c->p);
  free(c->text);
  c->p = p;
  c->text = s;
  c->n = n;
}
int addon_guide_shows(const char *id, time_t now, LiveShow *out, int max) {
  const Chan *c = chan_of(id, 0);
  int n = 0;
  for (int i = 0; c && i < c->n; i++)
    if (c->p[i].stop > now)
      n = live_show_put(out, n, max, c->text + c->p[i].title, c->p[i].start, c->p[i].stop);
  return n;
}
int addon_guide_has(const char *id, time_t now) {
  const Chan *c = chan_of(id, 0);
  for (int i = 0; c && i < c->n; i++)
    if (c->p[i].stop > now)
      return 1;
  return 0;
}
unsigned addon_guide_gen(void) {
  return gen;
}

/* ---- the requests: a day after the other, a page after the other ---- */
typedef struct {
  CatalogDef d;
  time_t next; /* when it is due */
  int busy, came, fails, day, days, skip;
  time_t from;
  char first[128]; /* the first channel of the page before: an addon that does not know pages sends the same again */
} Guide;
static Guide *guides[GUIDES];
static int nguides;

static void ask(Guide *g);
static void on_page(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  Guide *g = ud;
  cJSON *j = status == 200 ? net_json(body) : NULL;
  const cJSON *l = js_arr(j, "metasDetailed"), *m;
  int n = 0, same = 0;
  time_t now = time(NULL);
  if (!l)
    l = js_arr(j, "metas");
  if (!l) {
    fprintf(stderr, "[live] the guide of %s did not come (%d)\n", g->d.title, status);
    g->busy = 0;
    g->next = now + (g->fails > 3 ? AGAIN : RETRY << g->fails);
    g->fails++;
    gen++; /* (each channel is asked for by itself meanwhile) */
    net_json_free(j);
    return;
  }
  cJSON_ArrayForEach(m, l) {
    const char *id = js_str(m, "id", "");
    if (!n++) {
      same = g->skip && !strcmp(g->first, id);
      snprintf(g->first, sizeof g->first, "%s", id);
    }
    if (*id && !same)
      chan_take(id, js_arr(m, "videos"), now);
  }
  g->came = 1;
  g->fails = 0;
  gen++;
  net_json_free(j);
  g->skip += n;
  if (!n || same || !g->d.skip || g->skip >= PAGED) {
    g->skip = 0;
    g->day++;
  }
  if (g->day < g->days) {
    ask(g);
    return;
  }
  g->busy = 0;
  g->next = now + AGAIN;
}
static void ask(Guide *g) {
  char ex[320], v[24], t[340], url[ADDON_URL_MAX + 360];
  time_t at = g->from + g->day * (time_t)86400;
  struct tm tm;
  if (!gmtime_r(&at, &tm))
    return;
  snprintf(ex, sizeof ex, "%s", g->d.extra);
  strftime(v, sizeof v, "%Y-%m-%d", &tm);
  addon_extra_add(ex, sizeof ex, "date", v);
  if (g->skip) {
    snprintf(v, sizeof v, "%d", g->skip);
    addon_extra_add(ex, sizeof ex, "skip", v);
  }
  snprintf(t, sizeof t, "/%s.json", ex);
  addon_join(url, sizeof url, g->d.path, t);
  g->busy = 1;
  net_get(url, on_page, g);
}
int addon_guide_seen(const CatalogDef *d, time_t now) {
  Guide *g = NULL;
  if (!d->guide)
    return 0;
  for (int i = 0; i < nguides && !g; i++)
    if (!strcmp(guides[i]->d.url, d->url))
      g = guides[i];
  if (!g) {
    if (nguides == GUIDES || !(g = calloc(1, sizeof *g)))
      return 0;
    g->d = *d;
    guides[nguides++] = g;
  }
  if (!g->busy && (now >= g->next || g->next > now + AGAIN)) { /* (or the clock was put back) */
    g->from = now;
    g->day = g->skip = 0;
    g->days = now % 86400 >= 43200 ? 2 : 1; /* (the day is UTC's: its last half needs the next one too) */
    ask(g);
  }
  return g->busy && !g->came && !g->fails;
}
