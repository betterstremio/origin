#include "core/iptv_guide.h"
#include "core/iptv.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

/* XMLTV subset: programme start, stop, channel and first title. No external resources.
   The strings point into one owned copy. Keep only the next day. A big provider's guide has half a million programmes:
   it is read on a thread of its own (iptv_lists.c), and nothing here may be slow per programme (a sscanf and a timegm
   for each time made 50 000 of them 0.3 s on a desktop, seconds on a TV). */
#define MAX_SHOWS 200000
typedef struct {
  char *id, *title;
  const char *rest; /* the programme's text after its title, read only when it is asked for */
  time_t start, stop;
} Show;
struct IptvGuide {
  char *xml;
  Show *shows;
  int n;
};
void iptv_guide_free(IptvGuide *g) {
  if (g) {
    free(g->shows);
    free(g->xml);
    free(g);
  }
}
/* ids in order whatever their capitals ("La1.es" in a playlist is "la1.ES" in a guide from elsewhere), and, when a
   guide holds two that differ only in those, each one's shows together */
static int by_id(const char *a, const char *b) {
  int cmp = strcasecmp(a, b);
  return cmp ? cmp : strcmp(a, b);
}
static int by_time(const void *a, const void *b) {
  const Show *x = a, *y = b;
  int cmp = by_id(x->id, y->id);
  return cmp ? cmp : (x->start > y->start) - (x->start < y->start);
}
static int digits(const char *s, int n) { /* n digits, known to be digits */
  int v = 0;
  while (n--)
    v = v * 10 + (*s++ - '0');
  return v;
}
/* the zones named by letters that a guide may use (the format's own example is "BST"): minutes from UTC, or -1 */
static int zone_named(const char *z, size_t n) {
  static const struct {
    const char *name;
    int min;
  } Z[] = { { "UTC", 0 },  { "GMT", 0 },    { "Z", 0 },     { "WET", 0 },    { "WEST", 60 }, { "BST", 60 },
            { "CET", 60 }, { "CEST", 120 }, { "EET", 120 }, { "EEST", 180 }, { "MSK", 180 } };
  for (size_t i = 0; i < sizeof Z / sizeof *Z; i++)
    if (strlen(Z[i].name) == n && !strncmp(z, Z[i].name, n))
      return Z[i].min;
  return -1;
}
/* "20260102150405 +0100": the zone may be missing (UTC) or a name, and the seconds and the minutes may be left out */
static int stamp(const char *s, time_t *out) {
  size_t n = s ? strspn(s, "0123456789") : 0;
  if (n != 14 && n != 12 && n != 10)
    return 0;
  const char *tz = s + n;
  while (isspace((unsigned char)*tz))
    tz++;
  size_t nz = strlen(tz);
  while (nz && isspace((unsigned char)tz[nz - 1]))
    nz--;
  long off = 0;
  if (*tz == '+' || *tz == '-') {
    size_t h = strspn(tz + 1, "0123456789");
    const char *m = h == 2 && tz[3] == ':' ? tz + 4 : tz + 3; /* "+01:00" */
    if ((h != 4 && m == tz + 3) || strspn(m, "0123456789") != 2 || (size_t)(m + 2 - tz) != nz)
      return 0;
    off = (digits(tz + 1, 2) * 60L + digits(m, 2)) * (*tz == '-' ? -60 : 60);
  } else if (nz) {
    int z = zone_named(tz, nz);
    if (z < 0)
      return 0;
    off = z * 60L;
  }
  int y = digits(s, 4), m = digits(s + 4, 2), d = digits(s + 6, 2), hh = digits(s + 8, 2),
      mm = n > 10 ? digits(s + 10, 2) : 0, ss = n == 14 ? digits(s + 12, 2) : 0;
  if (y < 1970 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31 || hh > 24 || mm > 59 || ss > 60 || off < -50400 ||
      off > 50400)
    return 0;
  y -= m < 3; /* (the days since 1970, the year counted from March so that a leap day is its last) */
  long era = y / 400, yoe = y - era * 400, doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  long days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  int64_t t = (int64_t)days * 86400 + hh * 3600L + mm * 60L + ss - off;
  *out = (time_t)t;
  return (int64_t)*out == t; /* (a 32-bit TV's time_t ends in January 2038) */
}
/* "&#039;", "&#x27;" (PHP writes an apostrophe so, and Xtream panels are PHP): its UTF-8 in out, how much of s it is;
   0 when it is not one, or a control character. A line break or a tab is a space */
static int char_ref(const char *s, char *out, int *n) {
  if (s[0] != '&' || s[1] != '#')
    return 0;
  int hex = s[2] == 'x' || s[2] == 'X';
  const char *p = s + 2 + hex, *q = p;
  unsigned long c = 0;
  for (; isxdigit((unsigned char)*q) && (hex || isdigit((unsigned char)*q)) && q - p < 8; q++)
    c = c * (hex ? 16 : 10) + (unsigned long)(isdigit((unsigned char)*q) ? *q - '0' : (*q | 32) - 'a' + 10);
  if (c == 9 || c == 10 || c == 13)
    c = ' ';
  if (q == p || *q != ';' || c < 32 || c > 0x10ffff || (c >= 0xd800 && c < 0xe000))
    return 0;
  int k = 0;
  if (c < 0x80)
    out[k++] = (char)c;
  else {
    int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    out[k++] = (char)((more == 1 ? 0xc0 : more == 2 ? 0xe0 : 0xf0) | c >> (6 * more));
    while (more--)
      out[k++] = (char)(0x80 | ((c >> (6 * more)) & 0x3f));
  }
  *n = k; /* (never longer than what it stands for) */
  return (int)(q + 1 - s);
}
/* HTML's names for the Latin letters, which no guide should have and some do: "Caf&eacute;" */
static int html_name(const char *s, char *out, int *n) {
  static const struct {
    char name[8];
    unsigned short c;
  } N[] = { { "nbsp", 32 },     { "iexcl", 0xa1 },  { "laquo", 0xab },  { "raquo", 0xbb },  { "iquest", 0xbf },
            { "deg", 0xb0 },    { "middot", 0xb7 }, { "ordf", 0xaa },   { "ordm", 0xba },   { "szlig", 0xdf },
            { "agrave", 0xe0 }, { "aacute", 0xe1 }, { "acirc", 0xe2 },  { "atilde", 0xe3 }, { "auml", 0xe4 },
            { "aring", 0xe5 },  { "aelig", 0xe6 },  { "ccedil", 0xe7 }, { "egrave", 0xe8 }, { "eacute", 0xe9 },
            { "ecirc", 0xea },  { "euml", 0xeb },   { "igrave", 0xec }, { "iacute", 0xed }, { "icirc", 0xee },
            { "iuml", 0xef },   { "ntilde", 0xf1 }, { "ograve", 0xf2 }, { "oacute", 0xf3 }, { "ocirc", 0xf4 },
            { "otilde", 0xf5 }, { "ouml", 0xf6 },   { "oslash", 0xf8 }, { "ugrave", 0xf9 }, { "uacute", 0xfa },
            { "ucirc", 0xfb },  { "uuml", 0xfc },   { "yacute", 0xfd }, { "yuml", 0xff } };
  char k[8];
  size_t len = 0;
  while (len < sizeof k - 1 && isalpha((unsigned char)s[1 + len])) {
    k[len] = s[1 + len];
    len++;
  }
  if (len < 3 || s[1 + len] != ';')
    return 0;
  k[len] = 0;
  int up = k[0] >= 'A' && k[0] <= 'Z';
  k[0] |= 32;
  for (size_t i = 0; i < sizeof N / sizeof *N; i++) {
    unsigned c = N[i].c;
    if (strcmp(k, N[i].name) || (up && (c < 0xe0 || c == 0xff)))
      continue;
    if (k[0] == 'a' && up && !strcmp(k, "aelig"))
      return 0; /* (it is "&AElig;") */
    c -= up ? 32 : 0;
    *n = c < 0x80 ? 1 : 2;
    out[0] = (char)(c < 0x80 ? c : 0xc0 | c >> 6);
    out[1] = (char)(0x80 | (c & 0x3f));
    return (int)len + 2;
  }
  return 0;
}
/* the text without the spaces and line breaks round it */
static char *trimmed(char *s) {
  s += strspn(s, " \t\r\n");
  size_t n = strlen(s);
  while (n && isspace((unsigned char)s[n - 1]))
    s[--n] = 0;
  return s;
}
/* where a tag ends: a ">" inside one of its values is no end */
static char *tag_end(const char *p) {
  char quote = 0;
  for (const char *q = p; *q; q++) {
    if (quote ? *q == quote : *q == '"' || *q == 39)
      quote = quote ? 0 : *q;
    else if (*q == '>' && !quote)
      return (char *)(uintptr_t)q;
    else if (*q == '<')
      break; /* (a quote is missing) */
  }
  return strchr(p, '>');
}
static void unescape(char *s) {
  static const char *const entity[] = { "&amp;", "&lt;", "&gt;", "&quot;", "&apos;" };
  char *out = s;
  while (*s) {
    if (*s == '&') {
      int k = 0, n;
      while (k < 5 && strncmp(s, entity[k], strlen(entity[k])))
        k++;
      if (k < 5) {
        *out++ = "&<>\"'"[k];
        s += strlen(entity[k]);
        continue;
      }
      char u[4];
      if ((k = char_ref(s, u, &n)) || (k = html_name(s, u, &n))) {
        memcpy(out, u, (size_t)n);
        out += n;
        s += k;
        continue;
      }
    }
    *out++ = isspace((unsigned char)*s) ? ' ' : *s;
    s++;
  }
  *out = 0;
}
static int attributes(char *p, Show *show) { /* a programme's channel and times, from its tag cut before the '>' */
  while (*p) {
    p += strspn(p, " \t\r\n");
    char *key = p;
    char *eq = strchr(p, '=');
    if (!eq)
      break;
    p = eq + 1;
    while (eq > key && isspace((unsigned char)eq[-1]))
      eq--;
    *eq = 0;
    p += strspn(p, " \t\r\n");
    if (*p != '"' && *p != 39)
      return 0;
    char quote = *p++, *val = p;
    p = strchr(p, quote);
    if (!p)
      return 0;
    *p++ = 0;
    if (!strcmp(key, "channel"))
      show->id = val;
    else if (!strcmp(key, "start") && !stamp(val, &show->start))
      return 0;
    else if (!strcmp(key, "stop") && !stamp(val, &show->stop))
      return 0;
  }
  if (!show->id || !*show->id || !show->start || show->stop <= show->start)
    return 0;
  unescape(show->id);
  show->id = trimmed(show->id);
  return *show->id != 0;
}
static int programme(char *p, Show *show) {
  char *end = tag_end(p);
  if (!end)
    return 0;
  *end++ = 0;
  if (!attributes(p, show))
    return 0;
  for (p = end;; p = end + 8) { /* the first title that says something: "<title/>" and "<title></title>" do not */
    while ((p = strstr(p, "<title")) && (p = strchr(p, '>')) && p[-1] == '/')
      ;
    if (!p || !(end = strstr(++p, "</title>")))
      return 0;
    if (end > p)
      break;
  }
  show->title = p;
  *end = 0;
  show->rest = end + 8;
  p += strspn(p, " \t\r\n");
  if (!strncmp(p, "<![CDATA[", 9) && (end = strstr(p, "]]>"))) { /* (text as it is) */
    show->title = p + 9;
    *end = 0;
  } else
    unescape(show->title);
  show->title = trimmed(show->title);
  return *show->title != 0;
}
/* a gzip file (guides are often published as guide.xml.gz), up to the size read of any guide: its text, or NULL */
static char *gunzip(const unsigned char *body, size_t len, size_t *n) {
  z_stream z;
  memset(&z, 0, sizeof z);
  if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK)
    return NULL;
  z.next_in = (Bytef *)(uintptr_t)body;
  z.avail_in = (uInt)len;
  size_t cap = 0, o = 0;
  char *out = NULL;
  for (int rc = Z_OK; o < IPTV_MAX_BYTES;) {
    if (o == cap) {
      size_t nc = cap ? cap * 2 : 1u << 20;
      char *t = realloc(out, nc + 1);
      if (!t)
        break; /* (its start, then) */
      out = t;
      cap = nc;
    }
    z.next_out = (Bytef *)out + o;
    z.avail_out = (uInt)(cap - o);
    rc = inflate(&z, Z_NO_FLUSH);
    o = cap - z.avail_out;
    if (rc == Z_STREAM_END && z.avail_in && inflateReset(&z) == Z_OK)
      continue; /* (several, one after the other) */
    if (rc != Z_OK)
      break; /* the end, or where it is cut or damaged: what came before it is read */
  }
  inflateEnd(&z);
  if (!o) {
    free(out);
    return NULL;
  }
  *n = o < IPTV_MAX_BYTES ? o : IPTV_MAX_BYTES;
  return out;
}
IptvGuide *iptv_guide_read(const unsigned char *body, size_t len, time_t now) {
  if (!body || !len || len > IPTV_MAX_BYTES)
    return NULL;
  IptvGuide *g = calloc(1, sizeof *g);
  if (!g)
    return NULL;
  if (len > 2 && body[0] == 0x1f && body[1] == 0x8b)
    g->xml = gunzip(body, len, &len);
  else if ((g->xml = malloc(len + 1)))
    memcpy(g->xml, body, len);
  if (!g->xml)
    goto fail;
  g->xml[len] = 0;
  char *p = g->xml;
  int cap = 0;
  while (g->n < MAX_SHOWS && (p = strstr(p, "<programme"))) {
    p += 10;
    if (!isspace((unsigned char)*p))
      continue;
    char *end = strstr(p, "</programme>");
    if (!end)
      break;
    *end = 0;
    Show show = {0};
    int valid = programme(p, &show);
    p = end + 12;
    if (!valid || show.stop <= now || show.start >= now + 86400)
      continue;
    if (g->n == cap) {
      cap = cap ? cap * 2 : 256;
      Show *tmp = realloc(g->shows, cap * sizeof *tmp);
      if (!tmp)
        goto fail;
      g->shows = tmp;
    }
    g->shows[g->n++] = show;
  }
  if (g->n) {
    qsort(g->shows, g->n, sizeof *g->shows, by_time);
    return g;
  }
fail:
  iptv_guide_free(g);
  return NULL;
}
/* ---- a guide taken in as it comes ---- */
#define AHEAD_S (36 * 3600) /* the copy on the disk still has a day after a night */
#define TEXT_MAX (512u << 20) /* and no more than this is unpacked, whatever a server sends */
#define ONE_MAX (256u << 10) /* a programme longer than this is none */
typedef struct {
  z_stream z;
  int kind; /* 0: not known yet, 1: text, 2: gzip, 3: gzip that ended badly */
  int first; /* its first byte came alone: that byte + 1 */
} Layer;
struct IptvSieve {
  Layer layer[2]; /* (a .gz file that the server packed once more on the way) */
  uint64_t *keys;
  int n, full;
  time_t now;
  char lang[3]; /* the viewer's language, "" for the first text of each */
  size_t seen;
  char *in, *out; /* what is not looked at yet; what is kept */
  size_t nin, capIn, nout, capOut;
};
uint64_t iptv_guide_key(const char *id) { /* (ids that differ in capitals only are one, as for iptv_guide_shows) */
  uint64_t h = 14695981039346656037ULL;
  for (; *id; id++)
    h = (h ^ (unsigned char)(*id >= 'A' && *id <= 'Z' ? *id | 32 : *id)) * 1099511628211ULL;
  return h;
}
IptvSieve *iptv_sieve_new(const uint64_t *keys, int n, time_t now) {
  IptvSieve *s = calloc(1, sizeof *s);
  if (!s)
    return NULL;
  s->now = now;
  if (n > 0) {
    s->keys = malloc((size_t)n * sizeof *keys);
    if (!s->keys) {
      free(s);
      return NULL;
    }
    memcpy(s->keys, keys, (size_t)n * sizeof *keys);
    s->n = n;
  }
  return s;
}
void iptv_sieve_lang(IptvSieve *s, const char *lang) {
  snprintf(s->lang, sizeof s->lang, "%s", lang);
}
static int asked_for(const IptvSieve *s, const char *id) {
  if (!s->n)
    return 1;
  uint64_t k = iptv_guide_key(id);
  int lo = 0, hi = s->n;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (s->keys[mid] < k)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo < s->n && s->keys[lo] == k;
}
static int room(char **buf, size_t *cap, size_t need) { /* for need bytes and a 0 */
  if (need < *cap)
    return 1;
  size_t c = *cap ? *cap : 64u << 10;
  while (c <= need)
    c *= 2;
  char *t = realloc(*buf, c);
  if (!t)
    return 0;
  *buf = t;
  *cap = c;
  return 1;
}
static void keep(IptvSieve *s, const char *p, size_t n) {
  if (n)
    memcpy(s->out + s->nout, p, n);
  s->nout += n;
}
/* the first of a programme's texts in the viewer's language (<title lang="es">; name: "<title") from p to e: its start,
   and its end in *end. NULL when none says so: the first one is taken, then */
static const char *in_lang(const IptvSieve *s, const char *p, const char *e, const char *name, const char **end) {
  char close[12];
  snprintf(close, sizeof close, "</%s>", name + 1);
  while (*s->lang && (p = strstr(p, name)) && p < e) {
    const char *gt = strchr(p, '>'), *l = strstr(p, "lang="), *c = strstr(p, close);
    if (!gt || !c || c >= e)
      return NULL;
    if (gt[-1] == '/') {
      p = gt;
      continue;
    }
    if (l && l < gt && !strncasecmp(l + 6, s->lang, 2) && !isalpha((unsigned char)l[8]) && c > gt + 1) {
      *end = c + strlen(close);
      return p;
    }
    p = c;
  }
  return NULL;
}
/* one programme, after its "<programme" and before its "</programme>" */
static void sieve_one(IptvSieve *s, const char *p) {
  const char *end = tag_end(p), *title = end ? strstr(end, "<title") : NULL, *stop = NULL;
  char tag[1024];
  Show show = { 0 };
  size_t nt = end ? (size_t)(end - p) : 0;
  if (!title || nt >= sizeof tag)
    return;
  memcpy(tag, p, nt);
  tag[nt] = 0;
  if (!attributes(tag, &show) || show.stop <= s->now || show.start >= s->now + AHEAD_S || !asked_for(s, show.id))
    return;
  for (const char *e = title; (e = strstr(e, "</title>")); e += 8)
    stop = e + 8;
  if (!stop)
    return;
  const char *texts = stop, *own = in_lang(s, title, stop, "<title", &stop);
  if (own)
    title = own;
  /* the category, the picture and the actors are not shown; the text about it gives way when there is a lot */
  const char *desc = s->nout < IPTV_MAX_BYTES / 2 ? strstr(texts, "<desc") : NULL,
             *dend = desc ? strstr(desc, "</desc>") : NULL;
  if (dend && (own = in_lang(s, desc, desc + strlen(desc), "<desc", &dend))) {
    desc = own;
    dend -= 7;
  }
  size_t nn = (size_t)(stop - title), nd = dend ? (size_t)(dend + 7 - desc) : 0, all = 10 + nt + 1 + nn + nd + 13;
  if (s->nout + all > IPTV_MAX_BYTES || !room(&s->out, &s->capOut, s->nout + all)) {
    s->full = 1;
    return;
  }
  keep(s, "<programme", 10);
  keep(s, p, nt + 1);
  keep(s, title, nn);
  keep(s, desc, nd);
  keep(s, "</programme>\n", 13);
}
static int sieve_text(IptvSieve *s, const unsigned char *p, size_t n) {
  if (s->full || (s->seen += n) > TEXT_MAX || !room(&s->in, &s->capIn, s->nin + n))
    return 0;
  size_t from = s->nin > 11 ? s->nin - 11 : 0; /* an end cut in two by the pieces */
  memcpy(s->in + s->nin, p, n);
  s->nin += n;
  s->in[s->nin] = 0;
  for (char *z = s->in + s->nin - n; (z = memchr(z, 0, (size_t)(s->in + s->nin - z)));)
    *z = ' ';
  char *at = s->in, *look = s->in + from, *end;
  while (!s->full && (end = strstr(look, "</programme>"))) {
    *end = 0;
    char *b = NULL; /* (the last that begins before this end: one that is empty, or damaged, has no end of its own) */
    for (char *q = at; (q = strstr(q, "<programme")); q += 10)
      if (isspace((unsigned char)q[10]))
        b = q;
    if (b)
      sieve_one(s, b + 10);
    at = look = end + 12;
  }
  size_t left = (size_t)(s->in + s->nin - at);
  if (left > ONE_MAX) { /* what comes before the programmes, or one that does not end */
    const char *b = strstr(at, "<programme");
    size_t rest = b ? (size_t)(s->in + s->nin - b) : 0;
    rest = rest && rest <= ONE_MAX / 2 ? rest : 11;
    at += left - rest;
    left = rest;
  }
  memmove(s->in, at, left + 1);
  s->nin = left;
  return !s->full;
}
static int sieve_layer(IptvSieve *s, int k, const unsigned char *p, size_t n) {
  if (k == 2)
    return sieve_text(s, p, n);
  Layer *l = &s->layer[k];
  if (!n)
    return 1;
  if (!l->kind) {
    unsigned char a = l->first ? (unsigned char)(l->first - 1) : p[0];
    if (!l->first && n == 1) {
      l->first = a + 1;
      return 1;
    }
    l->kind = a == 0x1f && p[l->first ? 0 : 1] == 0x8b && inflateInit2(&l->z, 16 + MAX_WBITS) == Z_OK ? 2 : 1;
    if (l->first && !sieve_layer(s, k, &a, 1))
      return 0;
  }
  if (l->kind == 1)
    return sieve_text(s, p, n);
  if (l->kind == 3)
    return 0;
  unsigned char out[16384];
  l->z.next_in = (Bytef *)(uintptr_t)p;
  l->z.avail_in = (uInt)n;
  for (;;) {
    l->z.next_out = out;
    l->z.avail_out = sizeof out;
    int rc = inflate(&l->z, Z_NO_FLUSH);
    size_t got = sizeof out - l->z.avail_out;
    if (got && !sieve_layer(s, k + 1, out, got))
      return 0;
    if (rc == Z_STREAM_END && l->z.avail_in && inflateReset(&l->z) == Z_OK)
      continue; /* (several, one after the other) */
    if (rc == Z_STREAM_END || rc == Z_BUF_ERROR || (rc == Z_OK && !l->z.avail_in && l->z.avail_out))
      return 1;
    if (rc != Z_OK) { /* damaged: what came before it is read */
      inflateEnd(&l->z);
      l->kind = 3;
      return 0;
    }
  }
}
int iptv_sieve_add(IptvSieve *s, const unsigned char *p, size_t n) {
  return sieve_layer(s, 0, p, n);
}
unsigned char *iptv_sieve_end(IptvSieve *s, size_t *len) {
  if (!s)
    return NULL;
  for (int k = 0; k < 2; k++)
    if (s->layer[k].kind == 2)
      inflateEnd(&s->layer[k].z);
  char *fit = s->nout ? realloc(s->out, s->nout) : NULL;
  unsigned char *out = (unsigned char *)(fit ? fit : s->nout ? s->out : NULL);
  *len = s->nout;
  if (!s->nout)
    free(s->out);
  free(s->in);
  free(s->keys);
  free(s);
  return out;
}
static int id_place(const IptvGuide *g, const char *id, int (*cmp)(const char *, const char *)) {
  int lo = 0, hi = g->n;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (cmp(g->shows[mid].id, id) < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo;
}
/* the first show of a channel; *id becomes the guide's own way to write it: as it is, else with other capitals */
static int first_show(const IptvGuide *g, const char **id) {
  int i = id_place(g, *id, by_id);
  if (i < g->n && !strcmp(g->shows[i].id, *id))
    return i;
  i = id_place(g, *id, strcasecmp);
  if (i < g->n && !strcasecmp(g->shows[i].id, *id))
    *id = g->shows[i].id;
  return i;
}
/* a guide as it came, as a gzip file, to be kept on the device: NULL when it is over cap even so */
unsigned char *iptv_guide_pack(const unsigned char *body, size_t len, size_t cap, size_t *n) {
  int packed = len > 2 && body[0] == 0x1f && body[1] == 0x8b;
  if (!len || (packed && len > cap))
    return NULL;
  unsigned char *out = malloc(packed ? len : cap);
  if (!out)
    return NULL;
  if (packed) {
    memcpy(out, body, *n = len);
    return out;
  }
  z_stream z;
  memset(&z, 0, sizeof z);
  if (deflateInit2(&z, 1, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
    free(out);
    return NULL;
  }
  z.next_in = (Bytef *)(uintptr_t)body;
  z.avail_in = (uInt)len;
  z.next_out = out;
  z.avail_out = (uInt)cap;
  int done = deflate(&z, Z_FINISH) == Z_STREAM_END;
  *n = cap - z.avail_out;
  deflateEnd(&z);
  if (!done) {
    free(out);
    return NULL;
  }
  unsigned char *fit = realloc(out, *n);
  return fit ? fit : out;
}
int iptv_guide_shows(const IptvGuide *g, const char *id, time_t from, IptvShow *out, int max) {
  int n = 0;
  if (!g || !id || !*id)
    return 0;
  for (int i = first_show(g, &id); i < g->n && n < max && !strcmp(id, g->shows[i].id); i++)
    if (g->shows[i].stop > from)
      out[n++] = (IptvShow){ g->shows[i].title, g->shows[i].start, g->shows[i].stop };
  return n;
}
int iptv_guide_desc(const IptvGuide *g, const char *id, time_t start, char *out, size_t cap) {
  if (!cap)
    return 0;
  *out = 0;
  if (!g || !id || !*id)
    return 0;
  for (int i = first_show(g, &id); i < g->n && !strcmp(id, g->shows[i].id); i++) {
    if (g->shows[i].start != start)
      continue;
    const char *p = strstr(g->shows[i].rest, "<desc"), *end = p ? strstr(p, "</desc>") : NULL;
    if (!end || !(p = strchr(p, '>')) || p > end)
      return 0;
    p++;
    p += strspn(p, " \t\r\n");
    int raw = !strncmp(p, "<![CDATA[", 9);
    if (raw) {
      p += 9;
      const char *e = strstr(p, "]]>");
      end = e && e < end ? e : end;
    }
    size_t n = end > p ? (size_t)(end - p) : 0;
    if (n >= cap) {
      n = cap - 1;
      while (n && ((unsigned char)p[n] & 0xc0) == 0x80)
        n--; /* (never half a letter) */
    }
    memcpy(out, p, n);
    out[n] = 0;
    if (!raw)
      unescape(out);
    return *out != 0;
  }
  return 0;
}
static int format_shows(const IptvGuide *g, const char *id, time_t now, char *out, size_t cap, int skip, int limit) {
  if (!cap)
    return 0;
  *out = 0;
  if (!g || !id || !*id)
    return 0;
  int lo = first_show(g, &id), count = 0;
  for (; lo < g->n && count < limit; lo++) {
    const Show *s = &g->shows[lo];
    if (strcmp(id, s->id))
      break;
    if (s->stop <= now)
      continue;
    if (skip > 0) {
      skip--;
      continue;
    }
    struct tm *t = localtime(&s->start);
    if (!t)
      continue;
    size_t off = strlen(out);
    int n = snprintf(out + off, cap - off, "%s%02d:%02d %s", count ? " · " : "", t->tm_hour, t->tm_min, s->title);
    count++;
    if (n < 0 || (size_t)n >= cap - off)
      break;
  }
  return count;
}

int iptv_schedule(const IptvGuide *g, const char *id, time_t now, char *out, size_t cap, int limit) {
  return format_shows(g, id, now, out, cap, 0, limit);
}
int iptv_show_at(const IptvGuide *g, const char *id, time_t now, int pos, char *out, size_t cap) {
  return format_shows(g, id, now, out, cap, pos, 1);
}
