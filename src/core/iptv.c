#include "core/iptv.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- the arena: every text of a playlist, one after the other (offset 0 is the empty text) ---- */
typedef struct {
  IptvList *l;
  size_t cap;
  int full; /* the arena's cap was reached */
  char listId[IPTV_LIST_ID_LEN + 1];
  unsigned hdrs[8]; /* the headers put last: a playlist gives all of its channels the same few */
  int hdrAt;
} Ctx;

static int arena_put(Ctx *c, const char *s, size_t n, unsigned *off) {
  if (!n) {
    *off = 0;
    return 1;
  }
  IptvList *l = c->l;
  if (l->arenaLen + n + 1 > IPTV_MAX_ARENA) {
    c->full = 1;
    return 0;
  }
  if (l->arenaLen + n + 1 > c->cap) {
    size_t nc = c->cap ? c->cap * 2 : 64 * 1024;
    while (nc < l->arenaLen + n + 1)
      nc *= 2;
    if (nc > IPTV_MAX_ARENA)
      nc = IPTV_MAX_ARENA;
    char *p = realloc(l->arena, nc);
    if (!p)
      return -1;
    l->arena = p;
    c->cap = nc;
  }
  *off = (unsigned)l->arenaLen;
  memcpy(l->arena + l->arenaLen, s, n);
  l->arena[l->arenaLen + n] = 0;
  l->arenaLen += n + 1;
  return 1;
}

/* ---- hashing: FNV-1a, 64 bits ---- */
static uint64_t fnv(uint64_t h, const char *s, size_t n) {
  for (size_t i = 0; i < n; i++) {
    h ^= (unsigned char)s[i];
    h *= 1099511628211ULL;
  }
  return h;
}
#define FNV0 14695981039346656037ULL

/* ---- small text helpers ---- */
static int is_ws(int c) {
  return c == ' ' || c == '\t' || c == '\v' || c == '\f';
}
/* the text between a and b, trimmed of spaces, its control characters turned to spaces, in a scratch buffer */
static size_t clean(const char *a, const char *b, char *out, size_t cap) {
  while (a < b && (is_ws((unsigned char)*a)))
    a++;
  while (b > a && is_ws((unsigned char)b[-1]))
    b--;
  size_t n = (size_t)(b - a);
  if (n >= cap) {
    n = cap - 1;
    while (n && ((unsigned char)a[n] & 0xc0) == 0x80)
      n--; /* never a letter cut in half */
  }
  for (size_t i = 0; i < n; i++)
    out[i] = (unsigned char)a[i] < 32 ? ' ' : a[i];
  out[n] = 0;
  return n;
}
static int starts_ci(const char *s, const char *p) {
  return !strncasecmp(s, p, strlen(p));
}
static int scheme_ok(const char *s) {
  return starts_ci(s, "http://") || starts_ci(s, "https://");
}
/* the same for a line of the text, which ends at e (no NUL there) */
static int line_starts_ci(const char *s, const char *e, const char *p) {
  size_t n = strlen(p);
  return (size_t)(e - s) >= n && !strncasecmp(s, p, n);
}
static int line_scheme_ok(const char *s, const char *e) {
  return line_starts_ci(s, e, "http://") || line_starts_ci(s, e, "https://");
}
static int line_has_scheme(const char *s, const char *e) { /* a "://" in the line, and only in it */
  for (; e - s >= 3; s++)
    if (s[0] == ':' && s[1] == '/' && s[2] == '/')
      return 1;
  return 0;
}

/* ---- one #EXTINF line ---- */
typedef struct {
  char name[256], tvgName[256], logo[512], group[128], tvgId[128];
  int have; /* an #EXTINF came, and no address yet */
} Inf;

/* ---- the request headers a channel wants. Only these two: they are what a server checks a player by (a stream's
   headers are kept in 512 bytes: both fit) ---- */
typedef struct {
  char agent[240], referer[240];
} Want;
static int hexv(int c) {
  return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
}
/* 1 when key names one of the two; a value that does not fit is left out (a cut one would be wrong) */
static int want_set(Want *w, const char *key, size_t kn, const char *a, const char *b, int percent) {
  static const char *const names[] = { "user-agent", "http-user-agent", "referer",
                                       "referrer",   "http-referrer",   "http-referer" };
  size_t k = 0;
  while (k < 6 && (strlen(names[k]) != kn || strncasecmp(key, names[k], kn)))
    k++;
  if (k == 6)
    return 0;
  char *out = k < 2 ? w->agent : w->referer;
  size_t cap = sizeof w->agent, o = 0;
  while (a < b && is_ws((unsigned char)*a))
    a++;
  while (b > a && is_ws((unsigned char)b[-1]))
    b--;
  if (b - a >= 2 && (*a == '"' || *a == '\'') && b[-1] == *a) {
    a++;
    b--;
  }
  for (; a < b; a++) {
    int c = (unsigned char)*a;
    if (percent && c == '%' && b - a > 2 && hexv(a[1]) >= 0 && hexv(a[2]) >= 0) {
      c = hexv(a[1]) * 16 + hexv(a[2]);
      a += 2;
    }
    if (c < 32 || c == 127) /* (a line break would begin another header) */
      continue;
    if (o + 1 >= cap) {
      o = 0;
      break;
    }
    out[o++] = (char)c;
  }
  out[o] = 0;
  return 1;
}
/* Kodi's "User-Agent=...&Referer=...", its values percent-encoded; also with a "|" between them */
static void want_pairs(Want *w, const char *s, const char *e) {
  while (s < e) {
    const char *end = s, *eq;
    char quote = 0; /* (a value in quotes may hold either) */
    for (; end < e && (quote || (*end != '&' && *end != '|')); end++)
      if (*end == '"')
        quote = !quote && memchr(end + 1, '"', (size_t)(e - end - 1));
    eq = memchr(s, '=', (size_t)(end - s));
    if (eq)
      want_set(w, s, (size_t)(eq - s), eq + 1, end, 1);
    s = end + 1;
  }
}
/* one of the texts of a small JSON object, "key":"value", taken apart at its quotes */
static void want_json(Want *w, const char *s, const char *e) {
  const char *key = NULL;
  size_t kn = 0;
  while ((s = memchr(s, '"', (size_t)(e - s)))) {
    char t[240];
    size_t n = 0;
    const char *from = ++s;
    for (; s < e && *s != '"'; s++) {
      if (*s == '\\' && s + 1 < e && *++s == 'u')
        n = sizeof t; /* (a letter by its number: no header of a channel needs one, and half a value is none) */
      if (n < sizeof t)
        t[n++] = *s;
    }
    if (s >= e)
      return;
    s++;
    while (s < e && is_ws((unsigned char)*s))
      s++;
    if (s < e && *s == ':') {
      key = from;
      kn = strcspn(from, "\"");
    } else if (key) {
      if (n < sizeof t)
        want_set(w, key, kn, t, t + n, 0);
      key = NULL;
    }
  }
}
/* "#EXTVLCOPT:http-user-agent=...", "#EXTHTTP:{"User-Agent":"..."}" and
 * "#KODIPROP:inputstream.adaptive.stream_headers=User-Agent=...&Referer=..." */
static void want_line(Want *w, const char *s, const char *e) {
  int kodi = line_starts_ci(s, e, "#KODIPROP:");
  if (line_starts_ci(s, e, "#EXTHTTP:")) {
    want_json(w, s + 9, e);
    return;
  }
  if (!kodi && !line_starts_ci(s, e, "#EXTVLCOPT:"))
    return;
  s = (const char *)memchr(s, ':', (size_t)(e - s)) + 1;
  while (s < e && is_ws((unsigned char)*s))
    s++;
  const char *eq = memchr(s, '=', (size_t)(e - s));
  if (!eq)
    return;
  if (!kodi)
    want_set(w, s, (size_t)(eq - s), eq + 1, e, 0);
  else if (eq - s > 8 && !strncasecmp(eq - 8, "_headers", 8))
    want_pairs(w, eq + 1, e);
}
static int put_headers(Ctx *c, const Want *w, unsigned *off) {
  char t[520];
  int n = 0;
  if (w->agent[0])
    n = snprintf(t, sizeof t, "User-Agent: %s\n", w->agent);
  if (w->referer[0])
    n += snprintf(t + n, sizeof t - (size_t)n, "Referer: %s\n", w->referer);
  *off = 0;
  if (!n)
    return 1;
  for (int i = 0; i < 8; i++)
    if (c->hdrs[i] && !strcmp(c->l->arena + c->hdrs[i], t)) {
      *off = c->hdrs[i];
      return 1;
    }
  int r = arena_put(c, t, (size_t)n, off);
  if (r > 0)
    c->hdrs[c->hdrAt++ & 7] = *off;
  return r;
}

static void attr_set(Inf *f, const char *key, size_t kn, const char *a, const char *b) {
  if (kn == 6 && !strncasecmp(key, "tvg-id", 6))
    clean(a, b, f->tvgId, sizeof f->tvgId);
  else if (kn == 8 && !strncasecmp(key, "tvg-name", 8))
    clean(a, b, f->tvgName, sizeof f->tvgName);
  else if (kn == 8 && !strncasecmp(key, "tvg-logo", 8))
    clean(a, b, f->logo, sizeof f->logo);
  else if (kn == 11 && !strncasecmp(key, "group-title", 11))
    clean(a, b, f->group, sizeof f->group);
}
/* line: what follows "#EXTINF:"; end: its end (before the line break) */
static void inf_parse(Inf *f, Want *w, const char *p, const char *end) {
  memset(f, 0, sizeof *f);
  f->have = 1;
  while (p < end && *p != ' ' && *p != ',' && *p != '\t') /* the duration */
    p++;
  while (p < end) {
    while (p < end && is_ws((unsigned char)*p))
      p++;
    if (p >= end)
      return;
    if (*p == ',') {
      clean(p + 1, end, f->name, sizeof f->name);
      return;
    }
    const char *k = p;
    while (p < end && (isalnum((unsigned char)*p) || *p == '-' || *p == '_'))
      p++;
    size_t kn = (size_t)(p - k);
    if (kn && p < end && *p == '=') {
      p++;
      const char *va, *vb;
      if (p < end && (*p == '"' || *p == '\'')) {
        char q = *p++;
        va = p;
        while (p < end && *p != q)
          p++;
        vb = p;
        if (p < end)
          p++;
      } else {
        va = p;
        while (p < end && !is_ws((unsigned char)*p) && *p != ',')
          p++;
        vb = p;
      }
      if (!want_set(w, k, kn, va, vb, 0))
        attr_set(f, k, kn, va, vb);
    } else if (p == k)
      p++; /* a character that begins nothing: on */
  }
}

/* ---- the channel's id: stable while its tvg-id (or its name) stays ---- */
typedef struct {
  uint64_t *h;
  unsigned *c; /* how many times the hash came up */
  size_t cap;
} Seen;
static int seen_init(Seen *s, size_t n) {
  size_t cap = 16;
  while (cap < n * 2)
    cap *= 2;
  s->h = calloc(cap, sizeof *s->h);
  s->c = calloc(cap, sizeof *s->c);
  s->cap = cap;
  if (!s->h || !s->c) {
    free(s->h);
    free(s->c);
    return 0;
  }
  return 1;
}
static size_t seen_at(const Seen *s, uint64_t h) { /* where h is, or would go */
  size_t i = (size_t)(h ^ (h >> 29)) & (s->cap - 1);
  while (s->h[i] && s->h[i] != h)
    i = (i + 1) & (s->cap - 1);
  return i;
}
/* 1 when h was there already (and bumps its count: the number of times is *times) */
static int seen_add(Seen *s, uint64_t h, int *times) {
  if (!h)
    h = 1;
  size_t i = seen_at(s, h);
  if (!s->h[i]) {
    s->h[i] = h;
    s->c[i] = 1;
    *times = 1;
    return 0;
  }
  s->c[i]++; /* (at most a list's channels: every repeat gets a suffix of its own, never a long chain of "+") */
  *times = (int)s->c[i];
  return 1;
}
static unsigned seen_count(const Seen *s, uint64_t h) {
  return s->c[seen_at(s, h ? h : 1)];
}
/* lowercased letters and digits only (bytes of other scripts kept), so "Das Erste HD" and "das-erste hd" agree */
static void norm_key(const char *s, char *out, size_t cap) {
  size_t o = 0;
  for (; *s && o + 1 < cap; s++) {
    unsigned char ch = (unsigned char)*s;
    if (ch >= 0x80 || isalnum(ch))
      out[o++] = ch >= 0x80 ? (char)ch : (char)tolower(ch);
  }
  out[o] = 0;
}

/* ---- the whole text ---- */
static int add_group(Ctx *c, const char *g, int *cap, unsigned short *out) {
  IptvList *l = c->l;
  for (int i = l->ngroups - 1; i >= 0; i--) /* (the latest first: channels come grouped) */
    if (!strcmp(l->arena + l->groupName[i], g)) {
      *out = (unsigned short)i;
      return 1;
    }
  if (l->ngroups >= IPTV_MAX_GROUPS) {
    *out = 0; /* group 0 is the one with no name */
    return 1;
  }
  if (l->ngroups >= *cap) {
    int nc = *cap ? *cap * 2 : 16;
    unsigned *np = realloc(l->groupName, (size_t)nc * sizeof *np);
    if (!np)
      return -1;
    l->groupName = np;
    *cap = nc;
  }
  unsigned off;
  int r = arena_put(c, g, strlen(g), &off);
  if (r <= 0)
    return r;
  l->groupName[l->ngroups] = off;
  *out = (unsigned short)l->ngroups++;
  return 1;
}

void iptv_free(IptvList *l) {
  if (!l)
    return;
  free(l->ch);
  free(l->arena);
  free(l->groupName);
  free(l->groupCount);
  free(l->slots);
  free(l->other);
  memset(l, 0, sizeof *l);
}

static int list_id_ok(const char *id) {
  if (!id || strlen(id) != IPTV_LIST_ID_LEN)
    return 0;
  for (int i = 0; i < IPTV_LIST_ID_LEN; i++)
    if (!isxdigit((unsigned char)id[i]))
      return 0;
  return 1;
}

/* the last part of an address's path (its host when it has none), for a channel with no name at all */
static void url_tail(const char *u, char *out, size_t cap) {
  const char *s = u + (starts_ci(u, "https://") ? 8 : 7), *e = u + strcspn(u, "?#"), *slash = NULL;
  for (const char *q = s; q < e; q++)
    if (*q == '/')
      slash = q;
  if (slash && slash + 1 < e)
    clean(slash + 1, e, out, cap);
  else
    clean(s, s + strcspn(s, "/?#"), out, cap);
}

/* ---- the ids ----
   A channel whose tvg-id is its alone has the tvg-id's key: its name may change. Channels that share one (HD, FHD, 4K)
   have the key of the tvg-id and their name: told apart by the order they come in, a favourite moved to another channel
   when the provider added one before it. With no tvg-id, the name is the key. */
#define ID48 0xffffffffffffULL
typedef struct {
  uint64_t *own, *name, *old; /* per channel: the key its id is made of; that of its name (one no other channel has);
                                 the one older versions gave (the repeats counted in their order) */
} Keys;
static void keys_free(Keys *k) {
  free(k->own);
  free(k->name);
  free(k->old);
  memset(k, 0, sizeof *k);
}
/* h, or, when it came up already, another key made of it and the number of times it did */
static uint64_t apart(Seen *s, uint64_t h) {
  int times;
  if (!seen_add(s, h, &times))
    return h;
  char suf[24];
  int sn = snprintf(suf, sizeof suf, "#%d", times), again;
  h = fnv(h, suf, (size_t)sn);
  while (seen_add(s, h, &again))
    h = fnv(h, "+", 1); /* (a hash that meets another's: vanishingly rare) */
  return h;
}
static int keys_make(const IptvList *l, const char *listId, Keys *k) {
  size_t n = (size_t)l->n;
  Seen all = { 0 }, names = { 0 };
  k->own = malloc(n * sizeof *k->own);
  k->name = malloc(n * sizeof *k->name);
  k->old = malloc(n * sizeof *k->old);
  if (!k->own || !k->name || !k->old || !seen_init(&all, n) || !seen_init(&names, n)) {
    if (all.cap) { /* (seen_init leaves nothing behind when it fails) */
      free(all.h);
      free(all.c);
    }
    keys_free(k);
    return 0;
  }
  uint64_t h0 = fnv(FNV0, listId, IPTV_LIST_ID_LEN);
  char key[300];
  for (int i = 0; i < l->n; i++) {
    const char *id = iptv_tvg_id(l, i), *url = iptv_url(l, i);
    norm_key(*id ? id : iptv_name(l, i), key, sizeof key);
    k->own[i] = *key ? fnv(h0, key, strlen(key)) : fnv(h0, url, strlen(url));
    k->old[i] = apart(&all, k->own[i]);
  }
  for (int i = 0; i < l->n; i++) {
    uint64_t h = k->own[i];
    int tvg = 0;
    if (*iptv_tvg_id(l, i)) {
      tvg = 1;
      norm_key(iptv_name(l, i), key, sizeof key);
      h = fnv(fnv(h, "\n", 1), key, strlen(key));
    }
    k->name[i] = apart(&names, h);
    if (!tvg || seen_count(&all, k->own[i]) > 1)
      k->own[i] = k->name[i];
  }
  free(all.h);
  free(all.c);
  free(names.h);
  free(names.c);
  return 1;
}
static int by_key(const void *a, const void *b) {
  uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
  return (x > y) - (x < y);
}
static int by_kept_name(const void *a, const void *b) {
  return by_key(&((const IptvKept *)a)->name, &((const IptvKept *)b)->name);
}
static int has_key(const uint64_t *t, int n, uint64_t k) {
  return n && bsearch(&k, t, (size_t)n, sizeof *t, by_key);
}
/* the ids in kept, in order: no other channel may take one. NULL when there are none (or no memory) */
static uint64_t *kept_ids(const IptvKept *kept, int n) {
  uint64_t *t = n > 0 ? malloc((size_t)n * sizeof *t) : NULL;
  for (int i = 0; t && i < n; i++)
    t[i] = kept[i].id;
  if (t)
    qsort(t, (size_t)n, sizeof *t, by_key);
  return t;
}
static void id_text(const char *listId, uint64_t h, char out[IPTV_ID_MAX]) {
  snprintf(out, IPTV_ID_MAX, "iptv:%.8s:%012llx", listId, (unsigned long long)(h & ID48));
}
/* every id; kept is in the order of its names */
static int make_ids(IptvList *l, const char *listId, const IptvKept *kept, int nkept) {
  Keys k = { 0 };
  if (!keys_make(l, listId, &k))
    return 0;
  uint64_t *taken = kept_ids(kept, nkept);
  for (int i = 0; i < l->n; i++) {
    uint64_t h = k.own[i] & ID48;
    IptvKept me = { k.name[i] & ID48, 0 },
             *hit = taken ? bsearch(&me, kept, (size_t)nkept, sizeof me, by_kept_name) : NULL;
    if (hit)
      h = hit->id;
    else if (has_key(taken, taken ? nkept : 0, h))
      for (h = me.name; has_key(taken, nkept, h);)
        h = fnv(h, "+", 1) & ID48;
    id_text(listId, h, l->ch[i].id);
  }
  free(taken);
  keys_free(&k);
  return 1;
}
/* where an id starts in the table: the end of its own hash */
static unsigned id_slot(const char *id, unsigned nslots) {
  size_t n = strlen(id);
  return (unsigned)strtoul(id + (n > 7 ? n - 7 : 0), NULL, 16) & (nslots - 1);
}
/* the channels by id: Live TV looks one up for every card it shows, among up to 20 000 */
static void index_ids(IptvList *l) {
  unsigned n = 64;
  while (n < (unsigned)l->n * 2)
    n *= 2;
  free(l->slots);
  l->nslots = 0;
  l->slots = calloc(n, sizeof *l->slots);
  if (!l->slots)
    return;
  l->nslots = n;
  for (int i = 0; i < l->n; i++) {
    unsigned k = id_slot(l->ch[i].id, n);
    while (l->slots[k])
      k = (k + 1) & (n - 1);
    l->slots[k] = i + 1;
  }
}
/* room for one more channel */
static int grow(Ctx *c, int *chCap) {
  IptvList *l = c->l;
  if (l->n < *chCap)
    return 1;
  int nc = *chCap ? *chCap * 2 : 256;
  if (nc > IPTV_MAX_CHANNELS)
    nc = IPTV_MAX_CHANNELS;
  IptvChan *np = realloc(l->ch, (size_t)nc * sizeof *np);
  if (!np)
    return 0;
  l->ch = np;
  *chCap = nc;
  return 1;
}

int iptv_parse(const char *text, size_t len, const char *listId, IptvList *out) {
  memset(out, 0, sizeof *out);
  if (!text || !len)
    return 0;
  Ctx c;
  memset(&c, 0, sizeof c);
  c.l = out;
  snprintf(c.listId, sizeof c.listId, "%s", list_id_ok(listId) ? listId : "00000000");
  if (len >= 3 && !memcmp(text, "\xef\xbb\xbf", 3)) {
    text += 3;
    len -= 3;
  }
  if (len > IPTV_MAX_BYTES) { /* the start of a larger text, cut at a line end */
    len = IPTV_MAX_BYTES;
    while (len && text[len - 1] != '\n' && text[len - 1] != '\r')
      len--;
    out->truncated = 1;
  }
  int chCap = 0, grCap = 0;
  out->arena = malloc(c.cap = 64 * 1024);
  if (!out->arena)
    goto nomem;
  out->arena[0] = 0; /* offset 0: the empty text every missing field points at */
  out->arenaLen = 1;
  unsigned short g0;
  if (add_group(&c, "", &grCap, &g0) < 0) /* group 0: the channels with no category */
    goto nomem;
  Inf inf;
  memset(&inf, 0, sizeof inf);
  Want want;
  memset(&want, 0, sizeof want);
  char extgrp[128] = "";
  const char *p = text, *end = text + len;
  while (p < end) {
    const char *ls = p;
    while (p < end && *p != '\n' && *p != '\r')
      p++;
    const char *le = p;
    while (p < end && (*p == '\n' || *p == '\r'))
      p++;
    while (ls < le && is_ws((unsigned char)*ls))
      ls++;
    while (le > ls && is_ws((unsigned char)le[-1]))
      le--;
    if (ls == le)
      continue;
    if (*ls == '#') {
      if (le - ls >= 8 && !strncasecmp(ls, "#EXTINF:", 8))
        inf_parse(&inf, &want, ls + 8, le);
      else if (le - ls >= 8 && !strncasecmp(ls, "#EXTGRP:", 8))
        clean(ls + 8, le, extgrp, sizeof extgrp);
      else
        want_line(&want, ls, le);
      continue; /* #EXTM3U and the rest: nothing we use */
    }
    if (!line_scheme_ok(ls, le)) {
      if (line_has_scheme(ls, le)) /* rtmp, rtsp, udp...: a TV's player may not play it */
        out->skipped++;
      inf.have = 0;
      extgrp[0] = 0;
      memset(&want, 0, sizeof want);
      continue;
    }
    size_t un = (size_t)(le - ls);
    const char *bar = memchr(ls, '|', un); /* Kodi's "address|Header=value&Header=value" */
    if (bar) {
      want_pairs(&want, bar + 1, le);
      un = (size_t)(bar - ls);
    }
    while (un && is_ws((unsigned char)ls[un - 1]))
      un--;
    if (un > IPTV_URL_MAX || un < 8 || memchr(ls, ' ', un)) {
      out->skipped++;
      inf.have = 0;
      extgrp[0] = 0;
      memset(&want, 0, sizeof want);
      continue;
    }
    if (out->n >= IPTV_MAX_CHANNELS) {
      out->truncated = 1;
      break;
    }
    char url[IPTV_URL_MAX + 1], tail[256];
    memcpy(url, ls, un);
    url[un] = 0;
    const char *name = inf.have ? inf.name : "";
    if (!*name && inf.have)
      name = inf.tvgName;
    if (!*name && inf.have)
      name = inf.tvgId;
    if (!*name) {
      url_tail(url, tail, sizeof tail);
      name = tail;
    }
    const char *logo = inf.have ? inf.logo : "", *tvgId = inf.have ? inf.tvgId : "";
    const char *group = inf.have && inf.group[0] ? inf.group : extgrp;
    unsigned short g = 0;
    int r = group[0] ? add_group(&c, group, &grCap, &g) : 1;
    if (r == 0) { /* the arena is full */
      out->truncated = 1;
      break;
    }
    if (r < 0 || !grow(&c, &chCap))
      goto nomem;
    IptvChan *ch = &out->ch[out->n];
    memset(ch, 0, sizeof *ch);
    if (r > 0)
      r = arena_put(&c, name, strlen(name), &ch->name);
    if (r > 0)
      r = arena_put(&c, logo, strlen(logo), &ch->logo);
    if (r > 0)
      r = arena_put(&c, url, un, &ch->url);
    if (r > 0)
      r = arena_put(&c, tvgId, strlen(tvgId), &ch->tvgid);
    if (r > 0)
      r = put_headers(&c, &want, &ch->hdrs);
    if (r < 0)
      goto nomem;
    if (r == 0) { /* the arena is full: this is the start of a larger playlist */
      out->truncated = 1;
      break;
    }
    ch->group = g;
    out->n++;
    inf.have = 0;
    extgrp[0] = 0;
    memset(&want, 0, sizeof want);
  }
  if (!out->n) {
    int skipped = out->skipped;
    iptv_free(out);
    out->skipped = skipped;
    return 0;
  }
  if (!make_ids(out, c.listId, NULL, 0))
    goto nomem;
  out->groupCount = calloc((size_t)out->ngroups, sizeof(int));
  if (!out->groupCount)
    goto nomem;
  for (int i = 0; i < out->n; i++)
    out->groupCount[out->ch[i].group]++;
  { /* the arena and the channels shrunk to what they hold */
    char *a = realloc(out->arena, out->arenaLen);
    if (a)
      out->arena = a;
    IptvChan *k = realloc(out->ch, (size_t)out->n * sizeof *k);
    if (k)
      out->ch = k;
  }
  index_ids(out);
  return out->n;
nomem:
  iptv_free(out);
  return -1;
}

static const char *at(const IptvList *l, unsigned off) {
  return l->arena + off;
}
const char *iptv_name(const IptvList *l, int i) {
  return at(l, l->ch[i].name);
}
const char *iptv_logo(const IptvList *l, int i) {
  return at(l, l->ch[i].logo);
}
const char *iptv_url(const IptvList *l, int i) {
  return at(l, l->ch[i].url);
}
const char *iptv_tvg_id(const IptvList *l, int i) {
  return at(l, l->ch[i].tvgid);
}
const char *iptv_headers(const IptvList *l, int i) {
  return at(l, l->ch[i].hdrs);
}
const char *iptv_group_name(const IptvList *l, int g) {
  return g >= 0 && g < l->ngroups ? at(l, l->groupName[g]) : "";
}
const char *iptv_group(const IptvList *l, int i) {
  return iptv_group_name(l, l->ch[i].group);
}
int iptv_find(const IptvList *l, const char *id) {
  if (l->slots) {
    for (unsigned k = id_slot(id, l->nslots); l->slots[k]; k = (k + 1) & (l->nslots - 1))
      if (!strcmp(l->ch[l->slots[k] - 1].id, id))
        return l->slots[k] - 1;
    return -1;
  }
  for (int i = 0; i < l->n; i++)
    if (!strcmp(l->ch[i].id, id))
      return i;
  return -1;
}

/* ---- ids the viewer's choices were made with ---- */
/* a sorted table of keys and the channel each one means (48 and 16 bits) */
_Static_assert(IPTV_MAX_CHANNELS <= 65536, "a channel's place fits in 16 bits");
static uint64_t *key_table(const uint64_t *key, int n) {
  uint64_t *t = malloc((size_t)(n ? n : 1) * sizeof *t);
  for (int i = 0; t && i < n; i++)
    t[i] = (key[i] & ID48) << 16 | (uint64_t)i;
  if (t)
    qsort(t, (size_t)n, sizeof *t, by_key);
  return t;
}
static int key_find(const uint64_t *t, int n, uint64_t key) { /* the first channel of that key, or -1 */
  int lo = 0, hi = n;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (t[mid] >> 16 < key)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo < n && t[lo] >> 16 == key ? (int)(t[lo] & 0xffff) : -1;
}
typedef struct {
  Keys k;
  uint64_t *name, *old;
  int n, state; /* 0 not made yet, 1 made, -1 no memory */
} Tables;
static int tables(Tables *t, const IptvList *l, const char *listId) {
  if (t->state)
    return t->state > 0;
  t->n = l->n;
  t->state = -1;
  if (!keys_make(l, listId, &t->k))
    return 0;
  t->name = key_table(t->k.name, l->n);
  t->old = key_table(t->k.old, l->n);
  if (t->name && t->old)
    t->state = 1;
  return t->state > 0;
}
static void tables_free(Tables *t) {
  keys_free(&t->k);
  free(t->name);
  free(t->old);
}
static int other_of(const Tables *t, uint64_t id) {
  int i = key_find(t->name, t->n, id);
  return i >= 0 ? i : key_find(t->old, t->n, id);
}
static int kept_put(IptvKept **kept, int *n, uint64_t name, uint64_t id) {
  for (int i = 0; i < *n; i++)
    if ((*kept)[i].name == name || (*kept)[i].id == id)
      return 0; /* (one id for a channel: the first asked for) */
  if (*n >= IPTV_MAX_KEPT)
    return 0;
  if (!(*n & 63)) {
    IptvKept *p = realloc(*kept, (size_t)(*n + 64) * sizeof *p);
    if (!p)
      return 0;
    *kept = p;
  }
  (*kept)[(*n)++] = (IptvKept){ name, id };
  return 1;
}
static int same_channel(const IptvList *a, int i, const IptvList *b, int j) {
  return !strcmp(iptv_name(a, i), iptv_name(b, j)) && !strcmp(iptv_tvg_id(a, i), iptv_tvg_id(b, j));
}
int iptv_keep_ids(const IptvList *was, IptvList *l, const uint64_t *used, int nused, IptvKept **kept, int *nkept) {
  char lid[IPTV_LIST_ID_LEN + 1], id[IPTV_ID_MAX];
  if (l->n < 1 || !iptv_id_list(l->ch[0].id, lid))
    return 0;
  int again = *nkept > 0, had = *nkept;
  if (again) {
    qsort(*kept, (size_t)*nkept, sizeof **kept, by_kept_name);
    if (!make_ids(l, lid, *kept, *nkept))
      return 0;
    index_ids(l);
  }
  Tables tw = { 0 }, tl = { 0 };
  for (int u = 0; u < nused; u++) {
    uint64_t x = used[u] & ID48;
    id_text(lid, x, id);
    int i = was ? iptv_find(was, id) : -1, j = iptv_find(l, id);
    if (j >= 0 && (i < 0 || same_channel(was, i, l, j)))
      continue; /* (nearly always: the rest is only for a tvg-id that is shared, or was) */
    if (!tables(&tl, l, lid) || (was && !tables(&tw, was, lid)))
      break;
    if (was && i < 0)
      i = other_of(&tw, x);
    if (i >= 0) {
      uint64_t name = tw.k.name[i] & ID48;
      int now = key_find(tl.name, tl.n, name);
      /* gone, and one of the others would answer to its id: the id stays its own. (Gone, and the only channel of its
         tvg-id has the id: that is the same channel, renamed) */
      if (now >= 0 ? now != j : j < 0 && other_of(&tl, x) >= 0)
        kept_put(kept, nkept, name, x);
    } else if ((j = other_of(&tl, x)) >= 0)
      kept_put(kept, nkept, tl.k.name[j] & ID48, x);
  }
  tables_free(&tw);
  tables_free(&tl);
  if (*nkept > had) {
    qsort(*kept, (size_t)*nkept, sizeof **kept, by_kept_name);
    if (make_ids(l, lid, *kept, *nkept))
      index_ids(l);
  }
  return *nkept - had;
}
int iptv_find_other(IptvList *l, const char *id, const IptvKept *kept, int nkept) {
  char lid[IPTV_LIST_ID_LEN + 1];
  if (l->n < 1 || !iptv_id_list(id, lid) || strncmp(id, l->ch[0].id, 5 + IPTV_LIST_ID_LEN + 1))
    return -1;
  uint64_t x = strtoull(id + 5 + IPTV_LIST_ID_LEN + 1, NULL, 16) & ID48;
  if (!l->otherTried) {
    l->otherTried = 1;
    Tables t = { 0 };
    uint64_t *taken = kept_ids(kept, nkept);
    if (tables(&t, l, lid) && (l->other = malloc((size_t)l->n * 2 * sizeof *l->other))) {
      for (int i = 0; i < l->n; i++) {
        uint64_t me = strtoull(l->ch[i].id + 5 + IPTV_LIST_ID_LEN + 1, NULL, 16);
        uint64_t two[2] = { t.k.name[i] & ID48, t.k.old[i] & ID48 };
        for (int j = 0; j < 2; j++)
          if (two[j] != me && !(j && two[1] == two[0]) && !has_key(taken, taken ? nkept : 0, two[j]))
            l->other[l->nother++] = two[j] << 16 | (uint64_t)i;
      }
      qsort(l->other, (size_t)l->nother, sizeof *l->other, by_key);
      uint64_t *fit = realloc(l->other, (size_t)(l->nother ? l->nother : 1) * sizeof *fit);
      if (fit)
        l->other = fit;
    }
    free(taken);
    tables_free(&t);
  }
  return l->other ? key_find(l->other, l->nother, x) : -1;
}
int iptv_is_id(const char *id) {
  return id && !strncmp(id, "iptv:", 5);
}
int iptv_id_list(const char *id, char out[IPTV_LIST_ID_LEN + 1]) {
  if (!iptv_is_id(id) || strlen(id) < 5 + IPTV_LIST_ID_LEN + 1 || id[5 + IPTV_LIST_ID_LEN] != ':')
    return 0;
  memcpy(out, id + 5, IPTV_LIST_ID_LEN);
  out[IPTV_LIST_ID_LEN] = 0;
  return list_id_ok(out);
}

/* ---- addresses ---- */
static const char HEXD[] = "0123456789ABCDEF";
/* percent-encodes s into out at *o; 0 when it does not fit */
static int enc(const char *s, char *out, size_t cap, size_t *o) {
  for (; *s; s++) {
    unsigned char ch = (unsigned char)*s;
    if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
      if (*o + 2 > cap)
        return 0;
      out[(*o)++] = (char)ch;
    } else {
      if (*o + 4 > cap)
        return 0;
      out[(*o)++] = '%';
      out[(*o)++] = HEXD[ch >> 4];
      out[(*o)++] = HEXD[ch & 15];
    }
  }
  return 1;
}
/* the authority of an address (host and port): where it begins and its length; the scheme is 0 for none, else its
   length with "://" */
static int authority(const char *s, size_t *scheme, const char **host, size_t *hlen) {
  *scheme = 0;
  if (starts_ci(s, "http://"))
    *scheme = 7;
  else if (starts_ci(s, "https://"))
    *scheme = 8;
  else if (strstr(s, "://"))
    return 0;
  const char *a = s + *scheme;
  size_t n = strcspn(a, "/?#");
  const char *at = memchr(a, '@', n); /* user:password@host: the host after it */
  if (at) {
    n -= (size_t)(at + 1 - a);
    a = at + 1;
  }
  if (!n)
    return 0;
  for (size_t i = 0; i < n; i++) {
    unsigned char ch = (unsigned char)a[i];
    if (!(isalnum(ch) || ch == '.' || ch == '-' || ch == ':' || ch == '_' || ch == '[' || ch == ']'))
      return 0;
  }
  if (a[0] == ':' || a[n - 1] == ':')
    return 0;
  const char *colon = memchr(a, ':', n);
  if (colon && a[0] != '[') { /* host:port with digits only */
    if (colon + 1 == a + n || n - (size_t)(colon + 1 - a) > 5)
      return 0;
    for (const char *q = colon + 1; q < a + n; q++)
      if (!isdigit((unsigned char)*q))
        return 0;
    if (memchr(colon + 1, ':', n - (size_t)(colon + 1 - a)))
      return 0;
  }
  *host = a;
  *hlen = n;
  return 1;
}
int iptv_xtream_url(const char *server, const char *user, const char *pass, char *out, size_t cap) {
  if (!server || !user || !pass || !cap)
    return 0;
  char srv[300];
  clean(server, server + strlen(server), srv, sizeof srv);
  char u[130], pw[130];
  clean(user, user + strlen(user), u, sizeof u);
  clean(pass, pass + strlen(pass), pw, sizeof pw);
  if (!*srv || !*u || !*pw || strlen(user) > 128 || strlen(pass) > 128)
    return 0;
  size_t sch;
  const char *host;
  size_t hl;
  if (!authority(srv, &sch, &host, &hl))
    return 0;
  size_t o = 0;
  int n = snprintf(out, cap, "%s://%.*s/get.php?username=", sch == 8 ? "https" : "http", (int)hl, host);
  if (n < 0 || (size_t)n >= cap)
    return 0;
  o = (size_t)n;
  if (!enc(u, out, cap, &o))
    return 0;
  const char *mid = "&password=";
  if (o + strlen(mid) + 1 > cap)
    return 0;
  memcpy(out + o, mid, strlen(mid));
  o += strlen(mid);
  if (!enc(pw, out, cap, &o))
    return 0;
  const char *tail = "&type=m3u_plus&output=ts";
  if (o + strlen(tail) + 1 > cap)
    return 0;
  memcpy(out + o, tail, strlen(tail) + 1);
  return 1;
}
int iptv_url_ok(const char *url) {
  if (!url || !scheme_ok(url) || strlen(url) > IPTV_URL_MAX)
    return 0;
  for (const char *p = url; *p; p++)
    if ((unsigned char)*p <= 32 || *p == 127)
      return 0;
  size_t sch;
  const char *host;
  size_t hl;
  return authority(url, &sch, &host, &hl);
}
void iptv_url_label(const char *url, char *out, size_t cap) {
  if (!cap)
    return;
  out[0] = 0;
  size_t sch;
  const char *host;
  size_t hl;
  if (!url || !authority(url, &sch, &host, &hl))
    return;
  const char *cut =
      host[0] == '[' ? memchr(host, ']', hl) : memchr(host, ':', hl); /* (an IPv6 address keeps its colons) */
  if (cut)
    hl = (size_t)(cut - host) + (host[0] == '[');
  if (hl >= cap)
    hl = cap - 1;
  memcpy(out, host, hl);
  out[hl] = 0;
}
