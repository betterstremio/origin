#include "core/lowq.h"
#include "core/lanstream.h"
#include <stdlib.h>
#include <strings.h>

/* out gets one more piece of an address, as a query's value; 0 when it does not fit */
static int put(char *out, size_t cap, size_t *n, const char *s, size_t len, int escape) {
  static const char HEX[] = "0123456789ABCDEF";
  for (size_t i = 0; i < len; i++) {
    unsigned char c = (unsigned char)s[i];
    if (!escape || (c < 128 && isalnum(c)) || strchr("-._~", c)) {
      if (*n + 1 >= cap)
        return 0;
      out[(*n)++] = (char)c;
    } else {
      if (*n + 3 >= cap)
        return 0;
      out[(*n)++] = '%';
      out[(*n)++] = HEX[c >> 4];
      out[(*n)++] = HEX[c & 15];
    }
  }
  out[*n] = 0;
  return 1;
}
#define PUT(s) put(out, cap, &n, s, strlen(s), 0)

/* where an http(s) link's host ends: at its path, its query, or the end */
static const char *origin_end(const char *url) {
  const char *p = strstr(url, "://");
  return p ? p + 3 + strcspn(p + 3, "/?#") : url;
}
int lowq_takes(const char *url) {
  if (!strncmp(url, "p2p://", 6))
    return strspn(url + 6, "0123456789abcdefABCDEF") == 40;
  if (strncasecmp(url, "http://", 7) && strncasecmp(url, "https://", 8))
    return 0;
  for (const char *p = url; *p; p++)
    if ((unsigned char)*p <= ' ')
      return 0;
  const char *h = strstr(url, "://") + 3, *e = origin_end(url);
  for (const char *p = h; p < e; p++)
    if (*p == '@')
      h = p + 1; /* (the last one: what comes before it is a login) */
  size_t n = (size_t)(e - h);
  if (!n || *h == ':' || !strncmp(h, "127.", 4) || !strncmp(h, "[::", 3))
    return 0;
  size_t name = strcspn(h, ":/?#");
  if (name > n)
    name = n;
  while (name && h[name - 1] == '.')
    name--; /* ("localhost." is the same) */
  if (strspn(h, "0123456789") >= name || (name == 7 && !strncmp(h, "0.0.0.0", 7)))
    return 0;
  return !((name == 9 && !strncasecmp(h, "localhost", 9)) ||
           (name > 10 && !strncasecmp(h + name - 10, ".localhost", 10)));
}
/* "Name: value" lines as the server's proxy reads them: &h=Name%3Avalue each */
static int put_headers(char *out, size_t cap, size_t *n, const char *lines, char key) {
  while (lines && *lines) {
    size_t l = strcspn(lines, "\r\n"), name = strcspn(lines, ":");
    if (name && name < l) {
      const char *v = lines + name + 1;
      size_t vl = l - name - 1;
      while (vl && *v == ' ')
        v++, vl--;
      char k[4] = { '&', key, '=', 0 };
      if (!put(out, cap, n, k, 3, 0) || !put(out, cap, n, lines, name, 1) || !put(out, cap, n, ":", 1, 1) ||
          !put(out, cap, n, v, vl, 1))
        return 0;
    }
    lines += l;
    lines += strspn(lines, "\r\n");
  }
  return 1;
}
int lowq_server_media(const char *server, const char *url, const char *hdrs, const char *rhdrs, char *out, size_t cap) {
  char host[32];
  if (!lowq_takes(url) || !lan_endpoint(server, host, sizeof host))
    return 0;
  if (!strncmp(url, "p2p://", 6))
    return lan_stream(server, url, out, cap);
  size_t n = 0;
  if (!(hdrs && hdrs[0]) && !(rhdrs && rhdrs[0]))
    return PUT(url);
  const char *e = origin_end(url);
  return PUT("http://") && PUT(host) && PUT("/proxy/d=") && put(out, cap, &n, url, (size_t)(e - url), 1) &&
         put_headers(out, cap, &n, hdrs, 'h') && put_headers(out, cap, &n, rhdrs, 'r') && (*e == '/' || PUT("/")) &&
         put(out, cap, &n, e, strcspn(e, "#"), 0);
}
int lowq_server_url(const char *server, const char *id, const char *media, int width, char *out, size_t cap) {
  char host[32], tail[160];
  size_t n = 0;
  if (!media[0] || !lan_endpoint(server, host, sizeof host))
    return 0;
  /* forceTranscoding: without it the server passes on the picture of a file that is H.264 already, as large as it is */
  snprintf(tail, sizeof tail, "&forceTranscoding=1&videoCodecs=h264&audioCodecs=aac&maxAudioChannels=2&maxWidth=%d",
           width);
  return PUT("http://") && PUT(host) && PUT("/hlsv2/") && put(out, cap, &n, id, strlen(id), 1) &&
         PUT("/master.m3u8?mediaURL=") && put(out, cap, &n, media, strlen(media), 1) && PUT(tail);
}
int lowq_is_server(const char *body) {
  return body && strstr(body, "\"serverVersion\"") != NULL;
}
int lowq_width(int was, int res, int panel, int failed) {
  if (was)
    return 1280;
  if (failed)
    return panel && panel < 1080 ? 1280 : 1920;
  return res && res <= 1080 ? 1280 : 1920;
}

/* a line's end, and where the next one begins */
static size_t line_len(const char *p, const char *end, size_t *next) {
  const char *nl = memchr(p, '\n', (size_t)(end - p));
  size_t l = (size_t)((nl ? nl : end) - p);
  *next = nl ? l + 1 : l;
  while (l && (p[l - 1] == '\r' || p[l - 1] == ' '))
    l--;
  return l;
}
static int starts(const char *p, size_t l, const char *tag) {
  size_t n = strlen(tag);
  return l >= n && !memcmp(p, tag, n);
}
/* an attribute of a tag's line (NAME=value, NAME="value"), its value's length in *vl; a name inside another's quotes,
   or the end of a longer name (AVERAGE-BANDWIDTH), is not it */
static const char *attr(const char *p, size_t l, const char *name, size_t *vl) {
  const char *end = p + l, *c = memchr(p, ':', l);
  size_t nn = strlen(name);
  for (c = c ? c + 1 : end; c < end;) {
    while (c < end && (*c == ' ' || *c == ','))
      c++;
    const char *k = c;
    while (c < end && *c != '=' && *c != ',')
      c++;
    size_t kn = (size_t)(c - k);
    if (c >= end || *c != '=')
      continue;
    const char *v = ++c;
    if (c < end && *c == '"') {
      v = ++c;
      while (c < end && *c != '"')
        c++;
      *vl = (size_t)(c - v);
      if (c < end)
        c++;
    } else {
      while (c < end && *c != ',')
        c++;
      *vl = (size_t)(c - v);
    }
    if (kn == nn && !strncasecmp(k, name, nn))
      return v;
  }
  return NULL;
}
static long num_attr(const char *p, size_t l, const char *name) {
  size_t vl;
  const char *v = attr(p, l, name, &vl);
  long n = 0;
  for (size_t i = 0; v && i < vl && isdigit((unsigned char)v[i]) && n < 100000000; i++)
    n = n * 10 + (v[i] - '0');
  return n;
}
/* the picture's height, a wide film's as if it filled the screen (3840x1600 is 2160); 0 not said */
static int variant_height(const char *p, size_t l) {
  size_t vl;
  const char *v = attr(p, l, "RESOLUTION", &vl);
  char b[24];
  int w = 0, h = 0;
  if (!v || vl >= sizeof b)
    return 0;
  memcpy(b, v, vl);
  b[vl] = 0;
  if (sscanf(b, "%5dx%5d", &w, &h) != 2 || w <= 0 || h <= 0)
    return 0;
  return w * 9 / 16 > h ? w * 9 / 16 : h;
}
#define VARIANT "#EXT-X-STREAM-INF:"
long lowq_list_lower(const char *body, size_t n, long was, int maxH, int *h) {
  const char *end = body + n;
  size_t next, l;
  long top = 0, best = 0, any = 0;
  int sized = 0, bestH = 0, anyH = 0;
  for (const char *p = body; p < end; p += next) {
    l = line_len(p, end, &next);
    if (starts(p, l, VARIANT) && variant_height(p, l))
      sized = 1;
  }
  for (int pass = 0; pass < 2; pass++) /* the best there is, then the best below it */
    for (const char *p = body; p < end; p += next) {
      l = line_len(p, end, &next);
      if (!starts(p, l, VARIANT))
        continue;
      int vh = variant_height(p, l);
      long bw = num_attr(p, l, "BANDWIDTH");
      if (bw <= 0 || (sized && !vh))
        continue; /* (among sized pictures, one with no size is the sound alone) */
      if (!pass)
        top = bw > top ? bw : top;
      else if (bw < (was > 0 && was < top ? was : top)) {
        if (bw > any) {
          any = bw;
          anyH = vh;
        }
        if (vh <= maxH && bw > best) {
          best = bw;
          bestH = vh;
        }
      }
    }
  if (h)
    *h = best ? bestH : anyH;
  return best ? best : any;
}
size_t lowq_list_cut(char *body, size_t n, long bw) {
  const char *end = body + n;
  size_t next, l, k = 0;
  int left = 0, drop = 0;
  if (bw <= 0)
    return n;
  for (const char *p = body; p < end; p += next) {
    l = line_len(p, end, &next);
    left |= starts(p, l, VARIANT) && num_attr(p, l, "BANDWIDTH") <= bw;
  }
  if (!left)
    return n;
  for (const char *p = body; p < end; p += next) {
    l = line_len(p, end, &next);
    int over = num_attr(p, l, "BANDWIDTH") > bw;
    if (starts(p, l, VARIANT)) {
      drop = over; /* (its address, the next line that is no comment, goes with it) */
      if (over)
        continue;
    } else if (starts(p, l, "#EXT-X-I-FRAME-STREAM-INF:") && over)
      continue;
    else if (drop && l && *p != '#') {
      drop = 0;
      continue;
    }
    memmove(body + k, p, next);
    k += next;
  }
  return k;
}
LowqStep lowq_step(int other, int can, int byItself) {
  if (other == 2)
    return LOWQ_OTHER;
  if (can)
    return byItself ? LOWQ_LOWER : LOWQ_ASK;
  return other ? LOWQ_OTHER : LOWQ_ASK;
}
