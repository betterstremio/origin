#include "core/iptv_guide.h"
#include "core/iptv.h"
#include "core/reltime.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* XMLTV subset: programme start, stop, channel and first title. No external resources.
   The strings point into one owned copy. Keep only the next day. */
typedef struct {
  char *id, *title;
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
static int by_time(const void *a, const void *b) {
  const Show *x = a, *y = b;
  int cmp = strcmp(x->id, y->id);
  return cmp ? cmp : (x->start > y->start) - (x->start < y->start);
}
static int stamp(const char *s, time_t *out) {
  if (!s || strspn(s, "0123456789") != 14)
    return 0;
  const char *tz = s + 14;
  while (isspace((unsigned char)*tz))
    tz++;
  if (*tz && (strlen(tz) != 5 || (*tz != '+' && *tz != '-') || strspn(tz + 1, "0123456789") != 4))
    return 0;
  char iso[32];
  snprintf(iso, sizeof iso, "%.4s-%.2s-%.2sT%.2s:%.2s:%.2s%.5s", s, s+4, s+6, s+8, s+10, s+12, tz);
  return sb_parse_release(iso, out);
}
static void unescape(char *s) {
  static const char *const entity[] = { "&amp;", "&lt;", "&gt;", "&quot;", "&apos;" };
  char *out = s;
  while (*s) {
    int k = 0;
    if (*s == '&') {
      while (k < 5 && strncmp(s, entity[k], strlen(entity[k])))
        k++;
      if (k < 5) {
        *out++ = "&<>\"'"[k];
        s += strlen(entity[k]);
        continue;
      }
    }
    *out++ = isspace((unsigned char)*s) ? ' ' : *s;
    s++;
  }
  *out = 0;
}
static int programme(char *p, Show *show) {
  char *end = strchr(p, '>');
  if (!end)
    return 0;
  *end++ = 0;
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
  p = strstr(end, "<title");
  if (!p || !(p = strchr(p, '>')))
    return 0;
  show->title = ++p;
  end = strstr(p, "</title>");
  if (!end || end == p)
    return 0;
  *end = 0;
  unescape(show->id);
  unescape(show->title);
  return 1;
}
IptvGuide *iptv_guide_read(const unsigned char *body, size_t len, time_t now) {
  if (!body || !len || len > IPTV_MAX_BYTES)
    return NULL;
  IptvGuide *g = calloc(1, sizeof *g);
  if (!g || !(g->xml = malloc(len + 1)))
    goto fail;
  memcpy(g->xml, body, len);
  g->xml[len] = 0;
  char *p = g->xml;
  int cap = 0;
  while (g->n < 100000 && (p = strstr(p, "<programme"))) {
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
static int first_show(const IptvGuide *g, const char *id) {
  int lo = 0, hi = g->n;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (strcmp(g->shows[mid].id, id) < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo;
}
int iptv_guide_shows(const IptvGuide *g, const char *id, time_t from, IptvShow *out, int max) {
  int n = 0;
  if (!g || !id || !*id)
    return 0;
  for (int i = first_show(g, id); i < g->n && n < max && !strcmp(id, g->shows[i].id); i++)
    if (g->shows[i].stop > from)
      out[n++] = (IptvShow){ g->shows[i].title, g->shows[i].start, g->shows[i].stop };
  return n;
}
static int format_shows(const IptvGuide *g, const char *id, time_t now, char *out, size_t cap, int skip, int limit) {
  if (!cap)
    return 0;
  *out = 0;
  if (!g || !id || !*id)
    return 0;
  int lo = first_show(g, id), count = 0;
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
