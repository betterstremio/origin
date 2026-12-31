/* See videos.h. */
#include "core/videos.h"
#include "core/json.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <strings.h>

int vid_id(const char *id) {
  if (!id)
    return 0;
  size_t l = !strncasecmp(id, "youtube", 7) ? 7 : !strncasecmp(id, "yt", 2) ? 2 : 0;
  return l && (id[l] == '_' || id[l] == ':' || id[l] == '-');
}
static int vid_prefix(const char *p) { /* (a manifest may leave the separator off: "yt") */
  return vid_id(p) || !strcasecmp(p, "yt") || !strcasecmp(p, "youtube");
}
static int prefixes_of(const cJSON *l, int *n) { /* 0: one of them is not YouTube's */
  const cJSON *p;
  cJSON_ArrayForEach(p, l) {
    if (!cJSON_IsString(p) || !vid_prefix(p->valuestring))
      return 0;
    ++*n;
  }
  return 1;
}
static int only_ids(const cJSON *manifest) {
  int n = 0;
  const cJSON *r;
  if (!prefixes_of(js_arr(manifest, "idPrefixes"), &n))
    return 0;
  cJSON_ArrayForEach(r, js_arr(manifest, "resources"))
    if (!prefixes_of(js_arr(r, "idPrefixes"), &n))
      return 0;
  return n > 0;
}
static int screen_type(const char *t) { /* what the app has pages of its own for */
  static const char *const K[] = { "", "movie", "series", "tv", "anime", "library" };
  for (size_t i = 0; i < sizeof K / sizeof *K; i++)
    if (!strcasecmp(t, K[i]))
      return 1;
  return 0;
}
int vid_type(const char *t) { /* "YouTube", "yt_search", "My YT" */
  int start = 1;
  for (; *t; t++) {
    if (!strncasecmp(t, "youtube", 7) || (start && !strncasecmp(t, "yt", 2) && !isalnum((unsigned char)t[2])))
      return 1;
    start = !isalnum((unsigned char)*t);
  }
  return 0;
}
int vid_catalogue(const cJSON *manifest, const cJSON *cat) {
  const char *t = js_str(cat, "type", "");
  if (screen_type(t))
    return 0;
  return vid_type(t) || only_ids(manifest);
}
int vid_kind(const char *type, const char *id, const char *shape) {
  if (!type || screen_type(type) || !(vid_id(id) || (strcmp(type, "channel") && vid_type(type))))
    return VID_NONE;
  if (shape && !strcmp(shape, "square"))
    return VID_CHANNEL;
  if (shape && !strcmp(shape, "landscape"))
    return VID_VIDEO;
  return !strcmp(type, "channel") ? VID_CHANNEL : VID_VIDEO;
}

/* ---- the line ---- */
static int dated(const char *s) { /* YYYY-MM-DD; a year before YouTube is an addon's stand-in for "not known" */
  int y, m, d;
  return s && strlen(s) >= 10 && sscanf(s, "%4d-%2d-%2d", &y, &m, &d) == 3 && y >= 2005 && m >= 1 && m <= 12 &&
         d >= 1 && d <= 31;
}
/* "2026-12-03T02:00:00Z" in the viewer's own time; 0 for a day alone or midnight, which is one too */
static int viewer_day(const char *iso, struct tm *out) {
  struct tm u;
  memset(&u, 0, sizeof u);
  if (sscanf(iso, "%4d-%2d-%2dT%2d:%2d", &u.tm_year, &u.tm_mon, &u.tm_mday, &u.tm_hour, &u.tm_min) != 5 ||
      !strchr(iso, 'Z') || !(u.tm_hour || u.tm_min))
    return 0;
  u.tm_year -= 1900;
  u.tm_mon--;
  time_t at = timegm(&u);
  return localtime_r(&at, out) != NULL;
}
static const char *who(const cJSON *m) {
  const cJSON *l, *d = cJSON_GetObjectItemCaseSensitive(m, "director");
  cJSON_ArrayForEach(l, js_arr(m, "links")) {
    const char *c = js_str(l, "category", ""), *n = js_str(l, "name", "");
    if (*n && (!strncasecmp(c, "director", 8) || !strncasecmp(c, "channel", 7)))
      return n;
  }
  if (cJSON_IsArray(d))
    d = d->child;
  return cJSON_IsString(d) && d->valuestring ? d->valuestring : "";
}
void vid_tidy(cJSON *m) {
  if (vid_kind(js_str(m, "type", NULL), js_str(m, "id", NULL), js_str(m, "posterShape", NULL)) != VID_CHANNEL)
    return;
  const char *n = js_str(m, "name", ""), *w = who(m);
  size_t l = strlen(w);
  if (l && !strncmp(n, w, l) && !strncmp(n + l, " - ", 3))
    cJSON_ReplaceItemInObjectCaseSensitive(m, "name", cJSON_CreateString(w));
}
static void add(char *out, size_t cap, const char *s) { /* (a part's own runs of spaces would read as an end) */
  size_t n = strlen(out);
  if (!*s || n + 5 >= cap)
    return;
  if (n) {
    memcpy(out + n, "   ", 4);
    n += 3;
  }
  size_t n0 = n;
  for (; *s && n + 1 < cap; s++)
    if ((unsigned char)*s > ' ')
      out[n++] = *s;
    else if (n > n0 && out[n - 1] != ' ')
      out[n++] = ' ';
  if (*s) /* cut: never in the middle of a letter */
    while (n > n0 && ((unsigned char)*s & 0xC0) == 0x80)
      s--, n--;
  while (n > n0 && out[n - 1] == ' ')
    n--;
  out[n] = 0;
}
static int is_length(const char *s) { /* "12 min", "12m", "1h 2m", "12:34"; not "0 min" (not known, or live) */
  if (!isdigit((unsigned char)*s) || !strpbrk(s, "123456789"))
    return 0;
  int unit = 0;
  for (; *s; s++)
    if (*s == ':' || !strncasecmp(s, "min", 3) ||
        ((*s == 'h' || *s == 'm' || *s == 's') && !isalpha((unsigned char)s[1])))
      unit = 1;
    else if (!isdigit((unsigned char)*s) && *s != ' ' && !isalpha((unsigned char)*s))
      return 0;
  return unit;
}
void vid_line(const cJSON *m, char *out, size_t cap) {
  char date[12] = "", len[24] = "";
  const char *rel = js_str(m, "released", ""), *info = js_str(m, "releaseInfo", ""), *rt = js_str(m, "runtime", "");
  const cJSON *year = cJSON_GetObjectItemCaseSensitive(m, "releaseInfo");
  struct tm t;
  if (dated(rel) && viewer_day(rel, &t)) /* (its hour is known: the day where the viewer is) */
    snprintf(date, sizeof date, "%04d-%02d-%02d", (t.tm_year + 1900) % 10000, t.tm_mon + 1, t.tm_mday);
  else if (dated(rel))
    snprintf(date, sizeof date, "%.10s", rel);
  else if (cJSON_IsNumber(year) && year->valuedouble >= 2005 && year->valuedouble < 3000)
    snprintf(date, sizeof date, "%d", (int)year->valuedouble);
  else if (atoi(info) >= 2005 && atoi(info) < 3000 && !strchr(info, ':'))
    snprintf(date, sizeof date, "%.4s", info);
  if (is_length(rt) && strlen(rt) < sizeof len)
    snprintf(len, sizeof len, "%s", rt);
  else if (is_length(info) && strlen(info) < sizeof len)
    snprintf(len, sizeof len, "%s", info);
  out[0] = 0;
  add(out, cap, date);
  add(out, cap, len);
  add(out, cap, who(m));
}
void vid_line_parts(const char *line, VidLine *o) {
  memset(o, 0, sizeof *o);
  for (const char *p = line; *p;) {
    const char *e = strstr(p, "   ");
    size_t n = e ? (size_t)(e - p) : strlen(p);
    char t[96];
    snprintf(t, sizeof t, "%.*s", (int)(n < sizeof t ? n : sizeof t - 1), p);
    if (p == line && (dated(t) || (n == 4 && strspn(t, "0123456789") == 4)))
      snprintf(o->date, sizeof o->date, "%.11s", t);
    else if (!o->length[0] && !o->channel[0] && n < sizeof o->length && is_length(t))
      snprintf(o->length, sizeof o->length, "%.23s", t);
    else
      snprintf(o->channel, sizeof o->channel, "%.95s", t);
    p += n;
    while (*p == ' ')
      p++;
  }
}

/* ---- a video's channel ---- */
int vid_channel_link(const char *url, char *type, size_t tcap, char *id, size_t icap) {
  const char *t = strstr(url, ":///discover/"), *v;
  size_t n = 0;
  if (t)
    t = strchr(t + 13, '/'); /* (past the addon's address, which is one part, encoded) */
  else if ((t = strstr(url, ":///detail/")))
    t += 10;
  if (!t || !(v = strchr(++t, '/')) || (size_t)(v - t) >= tcap)
    return 0;
  snprintf(type, tcap, "%.*s", (int)(v - t), t);
  for (v++; *v && *v != '?' && *v != '/' && n + 1 < icap; v++) {
    unsigned c = (unsigned char)*v;
    if (c == '%' && isxdigit((unsigned char)v[1]) && isxdigit((unsigned char)v[2])) {
      char h[3] = { v[1], v[2], 0 };
      c = (unsigned)strtoul(h, NULL, 16);
      v += 2;
    }
    id[n++] = (char)c;
  }
  id[n] = 0;
  return (!*v || *v == '?') && vid_kind(type, id, NULL) && !strchr(id, '/');
}
int vid_channel(const cJSON *m, char *out, size_t cap) {
  const cJSON *l;
  char t[24], id[64];
  cJSON_ArrayForEach(l, js_arr(m, "links")) {
    const char *c = js_str(l, "category", "");
    if ((!strncasecmp(c, "director", 8) || !strncasecmp(c, "channel", 7)) &&
        vid_channel_link(js_str(l, "url", ""), t, sizeof t, id, sizeof id) && strcmp(id, js_str(m, "id", ""))) {
      snprintf(out, cap, "%s/%s", t, id);
      return 1;
    }
  }
  out[0] = 0;
  return 0;
}

/* ---- pictures and order ---- */
void vid_picture(const char *url, char *out, size_t cap) {
  snprintf(out, cap, "%s", url ? url : "");
  char *h = strstr(out, "ytimg.com/vi"), *f = h ? strrchr(out, '/') : NULL;
  if (!f || (strncmp(f, "/default.jpg", 12) && strncmp(f, "/mqdefault.jpg", 14)))
    return;
  if ((size_t)(f - out) + 15 < cap)
    memcpy(f, "/hqdefault.jpg", 15); /* (what followed it signed the size asked for: it goes too) */
}
static int plays(const cJSON *v) { /* not only links to a web page (an addon's own options for the channel) */
  const cJSON *ss = js_arr(v, "streams"), *s;
  if (!ss || !ss->child)
    return *js_str(v, "id", "") != 0;
  cJSON_ArrayForEach(s, ss)
    if (js_str(s, "url", NULL) || js_str(s, "ytId", NULL) || js_str(s, "infoHash", NULL))
      return *js_str(v, "id", "") != 0;
  return 0;
}
typedef struct {
  char date[32];
  int i;
} Ord;
static int later(const void *a, const void *b) {
  const Ord *x = a, *y = b;
  int c = strcmp(y->date, x->date); /* (ISO dates sort as text; "" goes last) */
  return c ? c : x->i - y->i;
}
int vid_order(const cJSON *videos, int *idx, int max) {
  int total = cJSON_GetArraySize(videos), n = 0, i = 0;
  Ord *o = total > 0 && max > 0 ? malloc((size_t)total * sizeof *o) : NULL;
  if (!o)
    return 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    if (plays(v)) {
      const char *r = js_str(v, "released", "");
      snprintf(o[n].date, sizeof o[n].date, "%.31s", dated(r) ? r : "");
      o[n++].i = i;
    }
    i++;
  }
  qsort(o, (size_t)n, sizeof *o, later);
  if (n > max)
    n = max;
  for (i = 0; i < n; i++)
    idx[i] = o[i].i;
  free(o);
  return n;
}
