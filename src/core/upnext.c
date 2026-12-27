#include "core/upnext.h"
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
  return sb_video_release_at(v, &at) ? at <= now : !sb_video_is_tba(v);
}
int sb_at_end(double at, double length) {
  return length > 0 && at > length * 0.95;
}

static int date_alone(time_t at) {
  return at % 86400 == 0;
}
static void air_day(time_t at, struct tm *out) { /* the viewer's day; a date alone is the day written */
  if (date_alone(at))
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
  if (!date_alone(at) && at - now < 86400) {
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
  if (!date_alone(at) && at - now < 86400)
    return at - (at - now - 1) / 3600 * 3600;
  struct tm tm;
  localtime_r(&now, &tm);
  tm.tm_mday++;
  tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
  tm.tm_isdst = -1;
  time_t next = mktime(&tm), hours = date_alone(at) ? at : at - 86400 + 1;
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

enum { PH_SETUP, PH_NV, PH_WE, PH_CUR, PH_BEST };
typedef struct {
  char id[64], cur[80];
  unsigned lv, mrev, stamp;
  const cJSON *l, *videos; /* what the cursors point into: used only while these are still the current ones */
  int nv, phase, own;
  int *flags;
  const cJSON *vn, *en; /* the video being read and the entry it is compared with */
  int k, j, mid;
  double cs, ce, bs, be;
  int curDone, haveBest, haveSoon;
  char bestId[80], soonId[80];
  double ss, se; /* the first episode not out yet, and when it airs (0: no date, or no name) */
  time_t airs;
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
/* The marks of a bitfield string, laid over a list. The anchor (an episode's id and its number then) says where the
   list they were written for starts in this one; stremio-core reads them the same way */
typedef struct {
  unsigned char bytes[BITS_MAX];
  int bn, *pos, nid; /* pos: sb_video_order's, freed by the caller */
  long off; /* a video's bit: its place plus this */
  int regular, specials, bare, old;
  int gap; /* the anchor has left the list: the videos from this place on are one bit further. -1: it is there */
  char anchor[EP_ID_MAX]; /* (only then) */
} Marks;
static int bit_on(const unsigned char *bytes, long p) {
  return (bytes[p >> 3] >> (p & 7)) & 1;
}
static long mark_bit(const Marks *m, int pos) { /* -1: none kept for it */
  long p = pos + m->off + (m->gap >= 0 && pos >= m->gap);
  if (m->old && pos >= m->regular && pos < m->regular + m->specials)
    p = pos - m->regular + m->bare;
  return p >= 0 && (p >> 3) < m->bn ? p : -1;
}
/* The anchor is not in this list: taken out, or numbered anew. When its id and those of the list say which episode they
   are ("tt1:2:4") and as many come before it here as did then (`before`), these are still the episodes the marks were
   made for: its place. Anything else is another list, whose marks would land on the wrong episodes: -1 */
static int anchor_gap(const char *anchor, long before, const cJSON *videos, const int *pos) {
  char id[EP_ID_MAX], want[EP_ID_MAX + 24];
  unsigned as, ae;
  int used = 0, n = -1, k = 0;
  snprintf(id, sizeof id, "%s", anchor);
  char *e = strrchr(id, ':'), *s = NULL;
  for (char *c = id; e && c < e; c++)
    if (*c == ':')
      s = c;
  if (!s || sscanf(s, ":%u:%u%n", &as, &ae, &used) != 2 || s[used])
    return -1;
  *s = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    const cJSON *vs = cJSON_GetObjectItemCaseSensitive(v, "season"),
                *ve = cJSON_GetObjectItemCaseSensitive(v, "episode");
    int p = pos[k++];
    if (!ep_no(vs) || !ep_no(ve))
      continue;
    unsigned se = (unsigned)vs->valuedouble, ep = (unsigned)ve->valuedouble;
    snprintf(want, sizeof want, "%s:%u:%u", id, se, ep);
    if (strcmp(js_str(v, "id", ""), want))
      return -1;
    int first = se == as ? ep < ae : (se ? se : UINT_MAX) < (as ? as : UINT_MAX);
    if (n < first * (p + 1))
      n = first * (p + 1);
  }
  return n == before ? n : -1;
}
/* 1: read; 0: there are marks, but not to be read in this list; -1: no memory */
static int marks_read(Marks *m, const char *str, const cJSON *videos) {
  const char *b64 = strrchr(str, ':'), *len = b64;
  *m = (Marks){ .gap = -1 };
  while (len && len > str && len[-1] != ':')
    len--;
  if (!b64 || len == str || !(m->bn = bits_read(b64 + 1, m->bytes)))
    return !*str;
  if (!(m->pos = sb_video_order(videos, &m->nid)))
    return -1;
  size_t an = (size_t)(len - 1 - str);
  int ai = -1, k = 0, anchorLate = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    const char *id = js_str(v, "id", "");
    const cJSON *se = cJSON_GetObjectItemCaseSensitive(v, "season");
    int nb = !ep_no(se) || !ep_no(cJSON_GetObjectItemCaseSensitive(v, "episode")), sp = !nb && se->valuedouble == 0;
    m->specials += sp;
    m->bare += nb;
    if (ai < 0 && !strncmp(id, str, an) && !id[an]) {
      ai = m->pos[k];
      anchorLate = nb || sp;
    }
    k++;
  }
  long at = strtol(len, NULL, 10) - 1;
  if (ai < 0) {
    if (!sb_watched_bits_any(str))
      return 1;
    if (an >= sizeof m->anchor)
      return 0;
    memcpy(m->anchor, str, an);
    m->gap = anchor_gap(m->anchor, at, videos, m->pos);
    return m->gap >= 0;
  }
  m->off = at - ai;
  /* this app used to put the videos without numbers and then the specials before the first season instead of after
     the last one: the specials' marks written so are read back (the bits just before the first season's) */
  m->regular = m->nid - m->specials - m->bare;
  m->old = m->specials && !anchorLate && m->off == m->specials + m->bare && m->nid == k;
  return 1;
}
static void marks_flags(const Marks *m, int nv, int *flags) { /* (only ever sets) */
  for (int i = 0; m->pos && i < nv; i++) {
    long p = mark_bit(m, m->pos[i]);
    if (p >= 0 && bit_on(m->bytes, p))
      flags[i] = 1;
  }
}
static int setup_bits(Scan *s, const char *str) {
  Marks m;
  int r = marks_read(&m, str, s->videos);
  if (r > 0)
    marks_flags(&m, s->nv, s->flags);
  free(m.pos);
  return r < 0 ? -1 : 0;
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
/* flags over the marks in `bytes` (kept as they are where no video of the list has its bit); off: the first video's bit
 */
static char *marks_write(unsigned char bytes[BITS_MAX], int bn, long off, const cJSON *videos, const int *pos, int nid,
                         const int *flags) {
  unsigned char comp[BITS_MAX + 64];
  int k = 0, last = 0;
  const char *anchor = NULL;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    int p = pos[k], on = flags[k];
    long b = p + off;
    k++;
    if (b >= BITS_MAX * 8)
      continue;
    if (on)
      bytes[b >> 3] |= (unsigned char)(1 << (b & 7));
    if (!anchor ? p == 0 || on : on && p > last) {
      anchor = js_str(v, "id", "");
      last = p;
    }
  }
  if (!anchor)
    anchor = "undefined";
  long n = (nid + off + 7) / 8;
  if (n < bn)
    n = bn;
  if (n > BITS_MAX)
    n = BITS_MAX;
  uLongf cn = sizeof comp;
  if (compress(comp, &cn, bytes, (uLong)n) != Z_OK)
    return NULL;
  size_t cap = strlen(anchor) + 24 + (cn + 2) / 3 * 4 + 1;
  char *out = malloc(cap);
  if (out)
    b64enc(comp, cn, out + snprintf(out, cap, "%s:%ld:", anchor, last + off + 1));
  return out;
}
char *sb_watched_bits(const cJSON *videos, const int *flags) {
  unsigned char bytes[BITS_MAX] = { 0 };
  int nid, *pos = sb_video_order(videos, &nid);
  char *out = pos ? marks_write(bytes, 0, 0, videos, pos, nid, flags) : NULL;
  free(pos);
  return out;
}
/* the marks of no video in this list are left alone in m->bytes; whether there are any */
static int marks_outside(Marks *m, int nv) {
  for (int i = 0; m->pos && i < nv; i++) {
    long p = mark_bit(m, m->pos[i]);
    if (p >= 0)
      m->bytes[p >> 3] &= (unsigned char)~(1 << (p & 7));
  }
  for (int i = 0; i < m->bn; i++)
    if (m->bytes[i])
      return 1;
  return 0;
}
/* The string for these flags in the place of m's marks. The marks of episodes this list leaves out (a season another
   addon does not have) stay: the bits are still counted from where they were, which the anchor tells every reader.
   gone: the anchor, when it has left the list with its mark, which no bit can say any more */
static char *marks_replace(Marks *m, const cJSON *videos, const int *flags, char gone[EP_ID_MAX]) {
  gone[0] = 0;
  if (m->gap >= 0) {
    if (m->gap < m->bn * 8 && bit_on(m->bytes, m->gap))
      snprintf(gone, EP_ID_MAX, "%s", m->anchor);
  } else if (marks_outside(m, cJSON_GetArraySize(videos)) && !m->old && m->off >= 0)
    return marks_write(m->bytes, m->bn, m->off, videos, m->pos, m->nid, flags);
  return sb_watched_bits(videos, flags);
}
int sb_watched_replace(const char *was, const cJSON *videos, const int *flags, char **out, char gone[EP_ID_MAX]) {
  Marks m;
  int r = marks_read(&m, was, videos);
  *out = r > 0 ? marks_replace(&m, videos, flags, gone) : NULL;
  free(m.pos);
  return r > 0 && !*out ? -1 : r;
}
int sb_watched_join(const char *here, const char *there, const char *base, const cJSON *videos, char **out, int *aside,
                    char gone[2][EP_ID_MAX]) {
  int nv = cJSON_GetArraySize(videos), r = -1, br = 0;
  Marks h = { 0 }, t = { 0 }, b = { 0 };
  int *f = calloc(nv ? (size_t)nv * 3 : 1, sizeof *f);
  *out = NULL;
  gone[0][0] = gone[1][0] = 0;
  memset(aside, 0, sizeof *aside * (size_t)nv);
  if (!f)
    return -1;
  int *ft = f + nv, *fb = ft + nv;
  int hr = marks_read(&h, here, videos), tr = marks_read(&t, there, videos);
  if (base)
    br = marks_read(&b, base, videos);
  if (hr < 0 || tr < 0 || br < 0)
    goto end;
  r = hr;
  if (!r)
    goto end;
  marks_flags(&h, nv, f);
  marks_flags(&t, nv, ft);
  marks_flags(&b, nv, fb);
  if (!tr) { /* marks of a list this device does not have: they stay, and what was marked here goes beside them */
    for (int i = 0; i < nv; i++)
      aside[i] = f[i] && !(br && fb[i]);
    *out = strdup(there);
  } else {
    for (int i = 0; i < nv; i++)
      if (br ? f[i] == fb[i] : ft[i])
        f[i] = ft[i];
    int ho = h.gap < 0 && marks_outside(&h, nv), to = t.gap < 0 && marks_outside(&t, nv);
    if (ho && to && h.off != t.off) { /* two lists, neither of which this one is */
      r = 0;
      goto end;
    }
    if (ho && to) {
      for (int i = 0; i < BITS_MAX; i++)
        t.bytes[i] |= h.bytes[i];
      t.bn = h.bn > t.bn ? h.bn : t.bn;
    }
    *out = marks_replace(ho && !to ? &h : &t, videos, f, gone[0]);
    if (h.gap >= 0 && h.gap < h.bn * 8 && bit_on(h.bytes, h.gap))
      snprintf(gone[1], EP_ID_MAX, "%s", h.anchor);
  }
  r = *out ? 1 : -1;
end:
  free(h.pos);
  free(t.pos);
  free(b.pos);
  free(f);
  return r;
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
/* 1: done; 0: out of budget; -1: no memory */
static int scan_run(Scan *s, long *work, time_t now) {
  const cJSON *st = js_obj(s->l, "state");
  int r = map_run(s, st, work);
  if (r <= 0)
    return r;
  if (s->phase == PH_CUR) {
    double to = js_num(st, "timeOffset", 0), d = js_num(st, "duration", 0);
    while (s->cur[0] && s->vn) {
      if (!spend(work, 1))
        return 0;
      if (!strcmp(js_str(s->vn, "id", ""), s->cur)) {
        s->cs = js_num(s->vn, "season", -1);
        s->ce = js_num(s->vn, "episode", 0);
        s->curDone = s->flags[s->k] || sb_at_end(to, d);
      }
      s->vn = s->vn->next;
      s->k++;
    }
    s->phase = PH_BEST;
    rewind_videos(s);
  }
  while (s->cs > 0 && s->curDone && s->vn) {
    if (!spend(work, 1))
      return 0;
    const cJSON *v = s->vn;
    double se = js_num(v, "season", -1), ep = js_num(v, "episode", 0);
    int seen = s->flags[s->k];
    time_t released;
    s->vn = v->next;
    s->k++;
    if (!js_str(v, "id", "")[0] || seen || se <= 0 || !(se > s->cs || (se == s->cs && ep > s->ce)))
      continue;
    int dated = sb_video_release_at(v, &released);
    if (!dated || released > now) {
      if (!s->haveSoon || se < s->ss || (se == s->ss && ep < s->se)) {
        s->haveSoon = 1;
        s->ss = se;
        s->se = ep;
        s->airs = dated && !sb_video_is_tba(v) ? released : 0;
        snprintf(s->soonId, sizeof s->soonId, "%s", js_str(v, "id", ""));
      }
      continue;
    }
    if (!s->haveBest || se < s->bs || (se == s->bs && ep < s->be)) {
      s->haveBest = 1;
      s->bs = se;
      s->be = ep;
      snprintf(s->bestId, sizeof s->bestId, "%s", js_str(v, "id", ""));
    }
  }
  return 1;
}

/* the order a series is watched in: by season and episode, the specials last; as listed when those are the same */
static int ep_after(const cJSON *a, const cJSON *b) {
  double as = js_num(a, "season", 0), bs = js_num(b, "season", 0);
  if ((as > 0) != (bs > 0))
    return bs > 0;
  if (as != bs)
    return as > bs;
  return js_num(a, "episode", js_num(a, "number", 0)) > js_num(b, "episode", js_num(b, "number", 0));
}
const cJSON *sb_series_next(const cJSON *l, const cJSON *videos, time_t now) {
  int nv = cJSON_GetArraySize(videos), k = 0, regular = 0;
  int *flags = calloc(nv ? (size_t)nv : 1, sizeof *flags);
  if (!nv || !flags) {
    free(flags);
    return NULL;
  }
  const cJSON *st = js_obj(l, "state"), *v, *last = NULL;
  const char *cur = js_str(st, "video_id", "");
  double to = js_num(st, "timeOffset", 0);
  if (l)
    sb_watched_map(l, videos, flags);
  int lastAt = -1;
  cJSON_ArrayForEach(v, videos) {
    regular |= js_num(v, "season", 0) > 0;
    if (*cur && !last && !strcmp(js_str(v, "id", ""), cur)) {
      last = v;
      lastAt = k;
    }
    k++;
  }
  if (last) {
    if (sb_at_end(to, js_num(st, "duration", 0)))
      flags[lastAt] = 1;
    else if (to > 0 || !flags[lastAt]) { /* (one seen before and begun again goes on too, as in Continue Watching) */
      free(flags);
      return last;
    }
    if (regular && !(js_num(last, "season", 0) > 0))
      last = NULL; /* a special: the series goes on after its last real episode */
  }
  if (!last) { /* watched elsewhere, or marked by hand: from the furthest one */
    k = 0;
    cJSON_ArrayForEach(v, videos) {
      if (flags[k] && (!regular || js_num(v, "season", 0) > 0) && (!last || !ep_after(last, v))) {
        last = v;
        lastAt = k;
      }
      k++;
    }
  }
  const cJSON *next = NULL, *missed = NULL, *soon = NULL, *first = NULL;
  k = 0;
  cJSON_ArrayForEach(v, videos) {
    int i = k++, seen = flags[i];
    if (!js_str(v, "id", "")[0] || (regular && !(js_num(v, "season", 0) > 0)))
      continue;
    if (!first || ep_after(first, v))
      first = v;
    if (seen)
      continue;
    int out = sb_video_out(v, now), later = !last || ep_after(v, last) || (i > lastAt && !ep_after(last, v));
    const cJSON **best = out && later ? &next : out ? &missed : &soon;
    if (!*best || ep_after(*best, v))
      *best = v;
  }
  free(flags);
  return next ? next : missed ? missed : soon ? soon : first;
}

int sb_eps_before(const cJSON *videos, const int *flags, const char *vid, time_t now, const char **ids) {
  const cJSON *v, *at = NULL, *prev = NULL;
  int regular = 0, prevSeen = 0, n = 0, k = 0;
  cJSON_ArrayForEach(v, videos) {
    regular |= js_num(v, "season", 0) > 0;
    if (!at && *vid && !strcmp(js_str(v, "id", ""), vid))
      at = v;
  }
  if (!at || (regular && !(js_num(at, "season", 0) > 0)))
    return 0;
  cJSON_ArrayForEach(v, videos) {
    int seen = flags[k++];
    const char *id = js_str(v, "id", "");
    if (!*id || (regular && !(js_num(v, "season", 0) > 0)) || !ep_after(at, v) || !sb_video_out(v, now))
      continue;
    if (!prev || ep_after(v, prev)) {
      prev = v;
      prevSeen = seen;
    }
    if (!seen)
      ids[n++] = id;
  }
  return prevSeen ? 0 : n;
}
int sb_eps_season(const cJSON *videos, const int *flags, int season, time_t now, const char **ids, int *on) {
  const cJSON *v;
  int n = 0;
  for (*on = 1; *on >= 0; --*on) { /* first those to mark; none: those to unmark */
    int k = 0;
    cJSON_ArrayForEach(v, videos) {
      int seen = flags[k++];
      const char *id = js_str(v, "id", "");
      if (*id && (int)js_num(v, "season", 0) == season && (*on ? !seen && sb_video_out(v, now) : seen))
        ids[n++] = id;
    }
    if (n)
      return n;
  }
  *on = 1;
  return 0;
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
  s->cs = -1;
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
  if (r == 1 && s->haveBest) {
    snprintf(pick->next, sizeof pick->next, "%s", s->bestId);
    pick->se = (int)s->bs;
    pick->ep = (int)s->be;
  } else if (r == 1 && s->haveSoon && s->airs) {
    snprintf(pick->soon, sizeof pick->soon, "%s", s->soonId);
    pick->soonSe = (int)s->ss;
    pick->soonEp = (int)s->se;
    pick->airs = s->airs;
  }
  if (r != 0)
    scan_free(at);
  return r;
}
