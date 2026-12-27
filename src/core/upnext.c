#include "core/upnext.h"
#include "core/dateonly.h"
#include "core/json.h"
#include "core/reltime.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

int sb_video_is_tba(const cJSON *v) {
  const char *n = js_str(v, "name", js_str(v, "title", "")); /* ("title" is the protocol's own word) */
  while (*n == ' ')
    n++;
  return !strncasecmp(n, "TBA", 3) && (n[3] == 0 || n[3] == ' ');
}
int sb_video_release_at(const cJSON *v, time_t *out) {
  const char *keys[2] = { "released", "firstAired" };
  int found = 0;
  for (int i = 0; i < 2; i++) {
    time_t at;
    if (sb_parse_release(js_str(v, keys[i], NULL), &at) && (!found || at > *out)) {
      *out = at;
      found = 1;
    }
  }
  return found;
}
int sb_video_out(const cJSON *v, time_t now) {
  time_t at;
  if (sb_video_release_at(v, &at))
    return at <= now;
  const cJSON *by = cJSON_GetObjectItemCaseSensitive(v, "_by"); /* (sb_videos_undated) */
  return !sb_video_is_tba(v) && (!cJSON_IsNumber(by) || by->valuedouble <= (double)now);
}
/* The rule of weigh_bare, kept beside each episode without a date for those who see only the one: it is out by the time
   a later one is, and never when no later one has a date. A list ends with "Episode 1" of a season only announced */
typedef struct {
  double s, e, at;
} Dated;
static int cmp_dated(const void *a, const void *b) { /* the last one first */
  const Dated *x = a, *y = b;
  return x->s != y->s ? (x->s < y->s ? 1 : -1) : x->e != y->e ? (x->e < y->e ? 1 : -1) : 0;
}
static int dated_of(const cJSON *v, Dated *d) {
  const cJSON *n = cJSON_GetObjectItemCaseSensitive(v, "season"), *e = cJSON_GetObjectItemCaseSensitive(v, "episode");
  if (!cJSON_IsNumber(e))
    e = cJSON_GetObjectItemCaseSensitive(v, "number");
  if (!cJSON_IsNumber(n) || !cJSON_IsNumber(e) || n->valuedouble <= 0)
    return 0; /* (the specials are no part of the run) */
  time_t at;
  d->s = n->valuedouble;
  d->e = e->valuedouble;
  d->at = sb_video_release_at(v, &at) ? (double)at : -1e18;
  return 1;
}
#define BY_NEVER 1e15
/* the name says nothing ("Episode 4", "Folge 4", "4", "第4話"): what a list writes for an episode nobody has seen yet
 */
static int nameless(const cJSON *v, double number) {
  const char *n = js_str(v, "name", js_str(v, "title", ""));
  size_t w = strcspn(n, " .0123456789");
  char *end;
  while (n[w] == ' ' || n[w] == '.')
    w++;
  if (!n[w])
    return !*n; /* (one word alone is a name) */
  double at = strtod(n + w, &end);
  return end != n + w && at == number && (!*end || ((unsigned char)*end >= 0x80 && !strchr(end, ' ')));
}
void sb_videos_undated(cJSON *videos) {
  int nv = cJSON_GetArraySize(videos), n = 0, bare = 0;
  Dated d, *l = nv > 0 ? malloc(sizeof *l * (size_t)nv) : NULL;
  cJSON *v;
  if (!l)
    return;
  cJSON_ArrayForEach(v, videos) {
    cJSON_DeleteItemFromObjectCaseSensitive(v, "_by");
    if (!dated_of(v, &d))
      continue;
    if (d.at > -1e17)
      l[n++] = d;
    else
      bare++;
  }
  if (n && bare) {
    qsort(l, (size_t)n, sizeof *l, cmp_dated);
    for (int i = 1; i < n; i++) /* the first day of this one and all after it */
      l[i].at = l[i].at < l[i - 1].at ? l[i].at : l[i - 1].at;
    cJSON_ArrayForEach(v, videos) {
      if (!dated_of(v, &d) || d.at > -1e17)
        continue;
      int lo = 0, hi = n; /* how many come after it */
      while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (cmp_dated(&l[mid], &d) < 0)
          lo = mid + 1;
        else
          hi = mid;
      }
      if (lo || nameless(v, d.e)) /* (one with a name of its own may well be out: it stays open to be played) */
        cJSON_AddNumberToObject(v, "_by", lo ? l[lo - 1].at : BY_NEVER);
    }
  }
  free(l);
}
int sb_at_end(double at, double length) {
  return length > 0 && at > length * 0.95;
}

static void air_day(time_t at, struct tm *out) { /* the viewer's day; a date alone is the day written */
  if (date_only(at))
    gmtime_r(&at, out);
  else
    localtime_r(&at, out);
}
int sb_video_air_day(const cJSON *v, char out[16]) {
  time_t at;
  struct tm tm;
  out[0] = 0;
  if (!sb_video_release_at(v, &at))
    return 0;
  air_day(at, &tm);
  return strftime(out, 16, "%Y-%m-%d", &tm) > 0;
}
static long day_no(const struct tm *tm) { /* (days between two calendar dates, whatever the clocks do in between) */
  struct tm d = { .tm_year = tm->tm_year, .tm_mon = tm->tm_mon, .tm_mday = tm->tm_mday };
  return (long)(timegm(&d) / 86400);
}
int sb_airs_in(time_t now, time_t at, int *n) {
  struct tm a, b;
  *n = 0;
  if (at <= now)
    return AIRS_NOT;
  if (!date_only(at) && at - now < 86400) {
    *n = (int)((at - now + 3599) / 3600);
    return AIRS_HOURS;
  }
  localtime_r(&now, &a);
  air_day(at, &b);
  long days = day_no(&b) - day_no(&a);
  if (days > AIRS_DAYS_MAX)
    return AIRS_NOT;
  *n = days > 0 ? (int)days : 0;
  return days <= 0 ? AIRS_TODAY : days == 1 ? AIRS_TOMORROW : AIRS_DAYS;
}
time_t sb_airs_change(time_t now, time_t at) {
  if (at <= now)
    return 0;
  if (!date_only(at) && at - now < 86400)
    return at - (at - now - 1) / 3600 * 3600;
  struct tm tm;
  localtime_r(&now, &tm);
  tm.tm_mday++;
  tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
  tm.tm_isdst = -1;
  time_t next = mktime(&tm), hours = date_only(at) ? at : at - 86400 + 1;
  if (next <= now) /* (a clock that cannot say) */
    next = now + 3600;
  return next < hours ? next : hours;
}

/* a season or episode number as Stremio's own apps take it: a whole number from 0 */
static int ep_no(const cJSON *n) {
  return cJSON_IsNumber(n) && n->valuedouble >= 0 && n->valuedouble <= UINT_MAX &&
         n->valuedouble == (double)(unsigned)n->valuedouble;
}
typedef struct {
  const char *id;
  double s, e; /* its season (the specials after every other one) and episode */
  time_t at;
  int i, both, dated, series; /* series: some video of the list has both numbers */
} Ord;
static int cmp_id(const void *a, const void *b) {
  const Ord *x = a, *y = b;
  int c = strcmp(x->id, y->id);
  return c ? c : x->i < y->i ? -1 : x->i > y->i;
}
static int cmp_ord(const void *a, const void *b) {
  const Ord *x = a, *y = b;
  if (x->both != y->both)
    return x->both ? -1 : 1;
  if (x->both) {
    if (x->s != y->s)
      return x->s < y->s ? -1 : 1;
    if (x->e != y->e)
      return x->e < y->e ? -1 : 1;
  } else {
    if (x->dated != y->dated)
      return x->dated ? -1 : 1;
    if (x->dated && x->at != y->at)
      return (x->at < y->at) == x->series ? -1 : 1;
  }
  return x->i < y->i ? -1 : x->i > y->i;
}
int *sb_video_order(const cJSON *videos, int *count) {
  int nv = cJSON_GetArraySize(videos), n = 0, series = 0;
  *count = 0;
  Ord *o = malloc(sizeof *o * (size_t)(nv ? nv : 1));
  int *pos = malloc(sizeof *pos * (size_t)(nv ? nv : 1)), *first = malloc(sizeof *first * (size_t)(nv ? nv : 1));
  if (!o || !pos || !first) {
    free(o);
    free(pos);
    free(first);
    return NULL;
  }
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(v, "season"), *e = cJSON_GetObjectItemCaseSensitive(v, "episode");
    Ord *x = &o[n];
    *x = (Ord){ .id = js_str(v, "id", ""), .i = n, .both = ep_no(s) && ep_no(e) };
    if (x->both) {
      x->s = s->valuedouble > 0 ? s->valuedouble : UINT_MAX;
      x->e = e->valuedouble;
      series = 1;
    } else
      x->dated = sb_parse_release(js_str(v, "released", NULL), &x->at);
    n++;
  }
  /* an id listed twice counts once, where it comes first */
  qsort(o, (size_t)n, sizeof *o, cmp_id);
  int nu = 0;
  for (int i = 0; i < n; i++) {
    int same = nu && !strcmp(o[nu - 1].id, o[i].id);
    first[o[i].i] = same ? o[nu - 1].i : o[i].i;
    if (!same)
      o[nu++] = o[i];
  }
  for (int i = 0; i < nu; i++)
    o[i].series = series;
  qsort(o, (size_t)nu, sizeof *o, cmp_ord);
  for (int i = 0; i < nu; i++)
    pos[o[i].i] = i;
  for (int i = 0; i < n; i++)
    pos[i] = pos[first[i]];
  free(o);
  free(first);
  *count = nu;
  return pos;
}
static int b64dec(const char *s, unsigned char *out, int cap) {
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int val = 0, bits = -8, o = 0;
  for (; *s && *s != '='; s++) {
    const char *p = strchr(A, *s);
    if (!p)
      continue;
    val = ((val << 6) | (int)(p - A)) & 0xffff;
    bits += 6;
    if (bits >= 0) {
      if (o < cap)
        out[o++] = (unsigned char)((val >> bits) & 255);
      bits -= 8;
    }
  }
  return o;
}

enum { PH_SETUP, PH_NV, PH_WE, PH_CUR, PH_BEST, PH_DONE };
typedef struct {
  const cJSON *v; /* NULL: none */
  int i; /* its place in the list */
} Ep;
typedef struct {
  char id[64], cur[80];
  unsigned lv, mrev, stamp;
  const cJSON *l, *videos; /* what the cursors point into: used only while these are still the current ones */
  int nv, phase, own;
  int *flags;
  const cJSON *vn, *en; /* the video being read and the entry it is compared with */
  int k, j, mid;
  int kinds[3], apart; /* the videos of each kind (ep_kind); apart: the specials are looked through, not the rest */
  Ep now, seen[3], last; /* cur; the furthest one seen of each kind; the one the series goes on after */
  int watching, dated; /* cur is not finished; some video has a date */
  /* what follows last: the first not seen that is out, that is not, that has a name and no date; the furthest one out.
     And one missed before it, and the first of all */
  Ep next, soon, bare, newest, missed, first;
} Scan;

static int spend(long *work, long n) {
  if (*work < n)
    return 0;
  *work -= n;
  return 1;
}
static void rewind_videos(Scan *s) {
  s->vn = s->videos ? s->videos->child : NULL;
  s->en = NULL;
  s->k = s->j = s->mid = 0;
}
/* (at most half of what the caller has for a frame, so the longest list still gets its turn) */
static long setup_cost(int nv) {
  int lg = 0;
  while ((1 << lg) < nv && lg < 24)
    lg++;
  long c = 2L * nv * (lg + 2) + 128;
  return c < 100000 ? c : 100000;
}
#define BITS_MAX 4096 /* bytes: 32768 episodes */
/* the bits of "<anchor video id>:<anchor index+1>:<base64(zlib(bits))>"; how many bytes, 0 when it cannot be read */
static int bits_read(const char *b64, unsigned char bytes[BITS_MAX]) {
  unsigned char comp[BITS_MAX + 64];
  int cn = b64dec(b64, comp, sizeof comp);
  uLongf bn = BITS_MAX;
  return cn > 0 && uncompress(bytes, &bn, comp, (uLong)cn) == Z_OK ? (int)bn : 0;
}
/* the marks of the bitfield, read in one piece. The anchor says where the list it was written for starts in this one */
static int setup_bits(Scan *s, const char *str) {
  const char *b64 = strrchr(str, ':'), *len = b64;
  while (len && len > str && len[-1] != ':')
    len--;
  if (!b64 || len == str)
    return 0;
  size_t an = (size_t)(len - 1 - str);
  unsigned char bytes[BITS_MAX];
  int bn = bits_read(b64 + 1, bytes), nid;
  if (!bn)
    return 0;
  int *pos = sb_video_order(s->videos, &nid);
  if (!pos)
    return -1;
  int ai = -1, k = 0, specials = 0, bare = 0, anchorLate = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, s->videos) {
    const char *id = js_str(v, "id", "");
    const cJSON *se = cJSON_GetObjectItemCaseSensitive(v, "season");
    int nb = !ep_no(se) || !ep_no(cJSON_GetObjectItemCaseSensitive(v, "episode")), sp = !nb && se->valuedouble == 0;
    specials += sp;
    bare += nb;
    if (ai < 0 && !strncmp(id, str, an) && !id[an]) {
      ai = pos[k];
      anchorLate = nb || sp;
    }
    k++;
  }
  if (ai >= 0) {
    long off = strtol(len, NULL, 10) - ai - 1;
    /* this app used to put the videos without numbers and then the specials before the first season instead of after
       the last one: the specials' marks written so are read back (the bits just before the first season's) */
    int regular = nid - specials - bare, old = specials && !anchorLate && off == specials + bare && nid == s->nv;
    for (int i = 0; i < s->nv; i++) {
      long p = pos[i] + off;
      if (old && pos[i] >= regular && pos[i] < regular + specials)
        p = pos[i] - regular + bare;
      if (p >= 0 && p < nid && (p >> 3) < bn && ((bytes[p >> 3] >> (p & 7)) & 1))
        s->flags[i] = 1;
    }
  }
  free(pos);
  return 0;
}
static void b64enc(const unsigned char *in, size_t n, char *out) {
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  for (size_t i = 0; i < n; i += 3) {
    unsigned v = (unsigned)in[i] << 16 | (i + 1 < n ? (unsigned)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    *out++ = A[(v >> 18) & 63];
    *out++ = A[(v >> 12) & 63];
    *out++ = i + 1 < n ? A[(v >> 6) & 63] : '=';
    *out++ = i + 2 < n ? A[v & 63] : '=';
  }
  *out = 0;
}
char *sb_watched_bits(const cJSON *videos, const int *flags) {
  int nid, k = 0, last = 0;
  int *pos = sb_video_order(videos, &nid);
  if (!pos)
    return NULL;
  unsigned char bytes[BITS_MAX] = { 0 }, comp[BITS_MAX + 64];
  const char *anchor = NULL;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    int p = pos[k];
    if (p < BITS_MAX * 8) {
      if (flags[k])
        bytes[p >> 3] |= (unsigned char)(1 << (p & 7));
      if (!anchor ? p == 0 || flags[k] : flags[k] && p > last) {
        anchor = js_str(v, "id", "");
        last = p;
      }
    }
    k++;
  }
  free(pos);
  if (!anchor)
    anchor = "undefined";
  if (nid > BITS_MAX * 8)
    nid = BITS_MAX * 8;
  uLongf cn = sizeof comp;
  if (compress(comp, &cn, bytes, (uLong)(nid + 7) / 8) != Z_OK)
    return NULL;
  size_t cap = strlen(anchor) + 16 + (cn + 2) / 3 * 4 + 1;
  char *out = malloc(cap);
  if (out)
    b64enc(comp, cn, out + snprintf(out, cap, "%s:%d:", anchor, last + 1));
  return out;
}
int sb_watched_bits_any(const char *str) {
  const char *b64 = str ? strrchr(str, ':') : NULL;
  if (!b64)
    return 0;
  unsigned char bytes[BITS_MAX];
  int bn = bits_read(b64 + 1, bytes);
  for (int i = 0; i < bn; i++)
    if (bytes[i])
      return 1;
  return 0;
}
/* 1: the flags are complete; 0: out of budget; -1: no memory */
static int map_run(Scan *s, const cJSON *st, long *work) {
  if (s->phase == PH_SETUP) {
    const char *str = js_str(st, "watched", "");
    if (*str && s->nv) {
      if (!spend(work, setup_cost(s->nv)))
        return 0;
      if (setup_bits(s, str) < 0)
        return -1;
    }
    s->phase = PH_NV;
    rewind_videos(s);
  }
  if (s->phase == PH_NV) {
    const cJSON *ne = js_arr(st, "nvEps");
    while (ne && ne->child && s->vn) {
      const cJSON *se = cJSON_GetObjectItemCaseSensitive(s->vn, "season"),
                  *ep = cJSON_GetObjectItemCaseSensitive(s->vn, "episode");
      int has = cJSON_IsNumber(se) && cJSON_IsNumber(ep);
      char key[48] = "";
      if (has)
        snprintf(key, sizeof key, "%d:%d", (int)se->valuedouble, (int)ep->valuedouble);
      if (!s->mid) {
        if (!spend(work, 1))
          return 0;
        s->mid = 1;
        s->en = ne->child;
      }
      for (; has && s->en; s->en = s->en->next) {
        if (!spend(work, 1))
          return 0;
        if (cJSON_IsString(s->en) && !strcmp(s->en->valuestring, key)) {
          s->flags[s->k] = 1;
          break;
        }
      }
      s->vn = s->vn->next;
      s->k++;
      s->mid = 0;
    }
    s->phase = PH_WE;
    rewind_videos(s);
  }
  if (s->phase == PH_WE) {
    const cJSON *we = js_arr(st, "watchedEpisodes");
    while (we && we->child && s->vn) {
      const char *id = js_str(s->vn, "id", "");
      if (!s->mid) {
        if (!spend(work, 1))
          return 0;
        s->mid = 1;
        s->en = we->child;
      }
      for (; s->en; s->en = s->en->next) {
        if (!spend(work, 1))
          return 0;
        if (cJSON_IsString(s->en) && !strcmp(s->en->valuestring, id)) {
          s->flags[s->k] = 1;
          break;
        }
      }
      s->vn = s->vn->next;
      s->k++;
      s->mid = 0;
    }
    s->phase = PH_CUR;
    rewind_videos(s);
  }
  return 1;
}
void sb_watched_map(const cJSON *lit, const cJSON *videos, int *flags) {
  Scan s = { .l = lit, .videos = videos, .nv = cJSON_GetArraySize(videos), .flags = flags };
  for (int i = 0; i < s.nv; i++)
    flags[i] = 0;
  rewind_videos(&s);
  long work = LONG_MAX;
  map_run(&s, js_obj(lit, "state"), &work);
}
/* ---- which episode follows: the one rule of the player, Continue Watching and the title pages ---- */
/* the order a series is watched in: by season and episode, the specials last; as listed when those are the same */
static int ep_after(const cJSON *a, const cJSON *b) {
  double as = js_num(a, "season", 0), bs = js_num(b, "season", 0);
  if ((as > 0) != (bs > 0))
    return bs > 0;
  if (as != bs)
    return as > bs;
  return js_num(a, "episode", js_num(a, "number", 0)) > js_num(b, "episode", js_num(b, "number", 0));
}
static int later(Ep a, Ep b) {
  return ep_after(a.v, b.v) || (a.i > b.i && !ep_after(b.v, a.v));
}
static void take_first(Ep *best, Ep e) {
  if (!best->v || later(*best, e))
    *best = e;
}
static void take_last(Ep *best, Ep e) {
  if (!best->v || later(e, *best))
    *best = e;
}
enum { EP_SEASON, EP_BARE, EP_SPECIAL }; /* in a season; without one; in season 0 */
static int ep_kind(const cJSON *v) {
  double s = js_num(v, "season", -1);
  return s > 0 ? EP_SEASON : s < 0 ? EP_BARE : EP_SPECIAL;
}
/* the specials are no part of the series' run: season 0, and with seasons what has none. In a list of one kind only,
   that is the run */
static int ep_apart(const int kinds[3], const cJSON *v) {
  int k = ep_kind(v);
  return kinds[EP_SEASON] ? k != EP_SEASON : kinds[EP_BARE] ? k == EP_SPECIAL : 0;
}
/* one video of the first walk over the list: what it has, where cur is, how far it was seen */
static void look_at(Scan *s, Ep e) {
  int k = ep_kind(e.v);
  s->kinds[k]++;
  if (!s->now.v && s->cur[0] && !strcmp(js_str(e.v, "id", ""), s->cur))
    s->now = e;
  if (s->flags && s->flags[e.i])
    take_last(&s->seen[k], e);
}
/* after it: the series goes on after cur; after a special (or a cur not in the list) from the furthest episode seen */
static void go_on_from(Scan *s, const cJSON *st) {
  if (s->now.v) {
    double to = js_num(st, "timeOffset", 0);
    if (sb_at_end(to, js_num(st, "duration", 0)))
      s->flags[s->now.i] = 1;
    else /* (one seen before and begun again is being watched too) */
      s->watching = to > 0 || !s->flags[s->now.i];
  }
  s->last = s->now;
  if (!s->now.v || ep_apart(s->kinds, s->now.v))
    s->last = s->seen[s->kinds[EP_SEASON] ? EP_SEASON : s->kinds[EP_BARE] ? EP_BARE : EP_SPECIAL];
}
/* one video of the second walk */
static void weigh(Scan *s, Ep e, time_t now) {
  const char *id = js_str(e.v, "id", "");
  if (!id[0] || ep_apart(s->kinds, e.v) != s->apart)
    return;
  take_first(&s->first, e);
  int seen = s->flags && s->flags[e.i];
  time_t at;
  if (s->last.v && !later(e, s->last)) {
    if (!s->dated)
      s->dated = sb_video_release_at(e.v, &at);
    if (!seen && e.i != s->last.i && sb_video_out(e.v, now))
      take_first(&s->missed, e);
    return;
  }
  int dated = sb_video_release_at(e.v, &at), out = dated && at <= now;
  s->dated |= dated;
  if (out)
    take_last(&s->newest, e);
  if (seen || (s->last.v && !strcmp(id, js_str(s->last.v, "id", "")))) /* (an id listed twice) */
    return;
  take_first(out ? &s->next : dated || sb_video_is_tba(e.v) ? &s->soon : &s->bare, e);
}
/* after it: an episode with a name and no date is out when a later one is, or when no episode has a date. Else it may
   be one only announced: it is not started by itself */
static void weigh_bare(Scan *s) {
  if (s->bare.v)
    take_first(!s->dated || (s->newest.v && later(s->newest, s->bare)) ? &s->next : &s->soon, s->bare);
}
/* 1: done; 0: out of budget; -1: no memory */
static int scan_run(Scan *s, long *work, time_t now) {
  const cJSON *st = js_obj(s->l, "state");
  int r = map_run(s, st, work);
  if (r <= 0)
    return r;
  for (; s->phase == PH_CUR && s->vn; s->vn = s->vn->next, s->k++) {
    if (!spend(work, 1))
      return 0;
    look_at(s, (Ep){ s->vn, s->k });
  }
  if (s->phase == PH_CUR) {
    go_on_from(s, st);
    s->phase = PH_BEST;
    rewind_videos(s);
  }
  for (; s->phase == PH_BEST && s->vn; s->vn = s->vn->next, s->k++) {
    if (!spend(work, 1))
      return 0;
    weigh(s, (Ep){ s->vn, s->k }, now);
  }
  if (s->phase == PH_BEST)
    weigh_bare(s);
  s->phase = PH_DONE;
  return 1;
}
/* both walks in one go, from episode vid on, whatever its state is */
static void run_from(Scan *s, const char *vid, time_t now) {
  snprintf(s->cur, sizeof s->cur, "%s", vid);
  int i = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, s->videos)
    look_at(s, (Ep){ v, i++ });
  if (!s->now.v)
    return;
  s->last = s->now;
  s->apart = ep_apart(s->kinds, s->now.v);
  i = 0;
  cJSON_ArrayForEach(v, s->videos)
    weigh(s, (Ep){ v, i++ }, now);
  weigh_bare(s);
}
const cJSON *sb_episode_after(const cJSON *videos, const char *vid, time_t now) {
  Scan s = { .videos = videos };
  run_from(&s, vid, now);
  return s.next.v;
}
const cJSON *sb_episode_before(const cJSON *videos, const char *vid) {
  Scan s = { .videos = videos };
  Ep best = { 0 };
  run_from(&s, vid, 0);
  if (!s.now.v)
    return NULL;
  int i = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    Ep e = { v, i++ };
    const char *id = js_str(v, "id", "");
    if (id[0] && strcmp(id, s.cur) && ep_apart(s.kinds, v) == s.apart && later(s.now, e))
      take_last(&best, e);
  }
  return best.v;
}
const cJSON *sb_again_after(const cJSON *l, const cJSON *videos, const char *vid, time_t now) {
  int nv = cJSON_GetArraySize(videos);
  Scan s = { .videos = videos, .flags = l && nv ? calloc((size_t)nv, sizeof *s.flags) : NULL };
  if (!s.flags)
    return NULL;
  sb_watched_map(l, videos, s.flags);
  run_from(&s, vid, now);
  int again = s.now.v && !s.apart && s.flags[s.now.i] && !s.next.v;
  free(s.flags);
  return again ? sb_episode_after(videos, vid, now) : NULL;
}
const cJSON *sb_series_next(const cJSON *l, const cJSON *videos, time_t now) {
  int nv = cJSON_GetArraySize(videos);
  Scan s = { .l = l, .videos = videos, .nv = nv, .flags = nv ? calloc((size_t)nv, sizeof *s.flags) : NULL };
  if (!s.flags)
    return NULL;
  snprintf(s.cur, sizeof s.cur, "%s", js_str(js_obj(l, "state"), "video_id", ""));
  rewind_videos(&s);
  long work = LONG_MAX;
  int r = scan_run(&s, &work, now);
  free(s.flags);
  if (r != 1)
    return NULL;
  if (s.watching)
    return s.now.v;
  const cJSON *next = s.next.v, *missed = s.missed.v, *soon = s.soon.v, *first = s.first.v;
  return next ? next : missed ? missed : soon ? soon : first;
}

#define SCANS 8
static Scan *scans[SCANS];
static unsigned scanStamp;
static void scan_free(int i) {
  if (!scans[i])
    return;
  if (scans[i]->own)
    free(scans[i]->flags);
  free(scans[i]);
  scans[i] = NULL;
}
void sb_next_scan_forget(const char *id) {
  char key[64];
  snprintf(key, sizeof key, "%s", id);
  for (int i = 0; i < SCANS; i++)
    if (scans[i] && !strcmp(scans[i]->id, key))
      scan_free(i);
}
void sb_next_scan_reset(void) {
  for (int i = 0; i < SCANS; i++)
    scan_free(i);
}
int sb_next_scans_open(void) {
  int n = 0;
  for (int i = 0; i < SCANS; i++)
    n += scans[i] != NULL;
  return n;
}
static Scan *scan_new(const cJSON *l, const cJSON *videos, unsigned lv, unsigned mrev, const char *id,
                      const char *cur) {
  Scan *s = calloc(1, sizeof *s);
  if (!s)
    return NULL;
  int nv = cJSON_GetArraySize(videos);
  s->flags = calloc(nv > 0 ? (size_t)nv : 1, sizeof *s->flags);
  if (!s->flags) {
    free(s);
    return NULL;
  }
  s->own = 1;
  snprintf(s->id, sizeof s->id, "%s", id);
  snprintf(s->cur, sizeof s->cur, "%s", cur);
  s->lv = lv;
  s->mrev = mrev;
  s->l = l;
  s->videos = videos;
  s->nv = nv;
  rewind_videos(s);
  return s;
}
int sb_next_scan_step(const cJSON *l, const cJSON *videos, unsigned lv, unsigned mrev, long *work, time_t now,
                      UpNextPick *pick) {
  *pick = (UpNextPick){ 0 };
  for (int i = 0; i < SCANS; i++)
    if (scans[i] && scans[i]->lv != lv)
      scan_free(i);
  char id[64], cur[80];
  snprintf(id, sizeof id, "%s", js_str(l, "_id", ""));
  snprintf(cur, sizeof cur, "%s", js_str(js_obj(l, "state"), "video_id", ""));
  int at = -1, nv = cJSON_GetArraySize(videos);
  for (int i = 0; i < SCANS; i++)
    if (scans[i] && !strcmp(scans[i]->id, id) && !strcmp(scans[i]->cur, cur)) {
      at = i;
      break;
    }
  if (at >= 0 && (scans[at]->mrev != mrev || scans[at]->videos != videos || scans[at]->l != l || scans[at]->nv != nv)) {
    scan_free(at);
    at = -1;
  }
  if (*work <= 0 || (at < 0 && *work < setup_cost(nv)))
    return 0;
  if (at < 0) {
    for (int i = 0; i < SCANS && at < 0; i++)
      if (!scans[i])
        at = i;
    if (at < 0) {
      at = 0;
      for (int i = 1; i < SCANS; i++)
        if (scans[i]->stamp < scans[at]->stamp)
          at = i;
      scan_free(at);
    }
    scans[at] = scan_new(l, videos, lv, mrev, id, cur);
    if (!scans[at])
      return -1;
  }
  Scan *s = scans[at];
  s->stamp = ++scanStamp;
  int r = scan_run(s, work, now);
  /* (only after a finished episode of the list) */
  const cJSON *next = r == 1 && s->now.v && !s->watching ? s->next.v : NULL,
              *soon = r == 1 && s->now.v && !s->watching && !next ? s->soon.v : NULL;
  time_t airs;
  if (next) {
    snprintf(pick->next, sizeof pick->next, "%s", js_str(next, "id", ""));
    pick->se = (int)js_num(next, "season", -1);
    pick->ep = (int)js_num(next, "episode", js_num(next, "number", -1));
  } else if (soon && !sb_video_is_tba(soon) && sb_video_release_at(soon, &airs)) {
    snprintf(pick->soon, sizeof pick->soon, "%s", js_str(soon, "id", ""));
    pick->soonSe = (int)js_num(soon, "season", -1);
    pick->soonEp = (int)js_num(soon, "episode", js_num(soon, "number", 0));
    pick->airs = airs;
  }
  if (r != 0)
    scan_free(at);
  return r;
}
