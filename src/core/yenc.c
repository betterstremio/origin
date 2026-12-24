#include "core/yenc.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

/* the value after "key=" on a header line [p, e), as a number; def when the key is not there */
static long long kv_num(const char *p, const char *e, const char *key, long long def) {
  size_t kl = strlen(key);
  for (const char *s = p; s + kl < e; s++)
    if ((s == p || s[-1] == ' ') && !strncmp(s, key, kl)) {
      long long v = 0;
      int any = 0;
      for (s += kl; s < e && *s >= '0' && *s <= '9' && v < (1LL << 50); s++, any = 1)
        v = v * 10 + (*s - '0');
      return any ? v : def;
    }
  return def;
}
static int kv_hex(const char *p, const char *e, const char *key, unsigned *out) {
  size_t kl = strlen(key);
  for (const char *s = p; s + kl < e; s++)
    if ((s == p || s[-1] == ' ') && !strncmp(s, key, kl)) {
      unsigned v = 0;
      int nd = 0;
      for (s += kl; s < e && nd < 8; s++, nd++) {
        char c = *s;
        int d = c >= '0' && c <= '9'   ? c - '0'
                : c >= 'a' && c <= 'f' ? c - 'a' + 10
                : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                       : -1;
        if (d < 0)
          break;
        v = v << 4 | (unsigned)d;
      }
      if (!nd)
        return 0;
      *out = v;
      return 1;
    }
  return 0;
}
/* the next line [*p, end of line) without its CR LF; the position after it in *next */
static const char *line_end(const char *p, const char *e, const char **next) {
  const char *nl = memchr(p, '\n', (size_t)(e - p));
  *next = nl ? nl + 1 : e;
  const char *le = nl ? nl : e;
  if (le > p && le[-1] == '\r')
    le--;
  return le;
}
static int is_kw(const char *p, const char *le, const char *kw) {
  size_t l = strlen(kw);
  return (size_t)(le - p) >= l && !strncmp(p, kw, l);
}
static void read_begin(const char *p, const char *le, YencInfo *info) {
  const char *nm = NULL; /* the name is the line's last value, and the numbers come before it */
  for (const char *s = p; s + 5 <= le; s++)
    if (s[-1] == ' ' && !strncmp(s, "name=", 5)) {
      nm = s + 5;
      break;
    }
  const char *ke = nm ? nm - 5 : le;
  info->size = kv_num(p, ke, "size=", -1);
  info->part = (int)kv_num(p, ke, "part=", 0);
  info->total = (int)kv_num(p, ke, "total=", 0);
  if (nm) {
    size_t l = (size_t)(le - nm);
    while (l && (nm[l - 1] == ' ' || nm[l - 1] == '\t'))
      l--;
    if (l >= sizeof info->name)
      l = sizeof info->name - 1;
    memcpy(info->name, nm, l);
    info->name[l] = 0;
  }
}
int yenc_head(const char *in, size_t n, YencInfo *info) {
  memset(info, 0, sizeof *info);
  const char *p = in, *e = in + n, *next;
  int seen = 0;
  for (int lines = 0; p < e && lines < 64; p = next, lines++) {
    const char *le = line_end(p, e, &next);
    if (is_kw(p, le, "=ybegin ")) {
      read_begin(p + 1, le, info);
      seen = 1;
    } else if (seen && is_kw(p, le, "=ypart ")) {
      info->begin = kv_num(p + 1, le, "begin=", 0);
      info->end = kv_num(p + 1, le, "end=", 0);
      return 1;
    } else if (seen)
      return 1;
  }
  return seen;
}
int yenc_decode(const char *in, size_t n, unsigned char *out, size_t cap, size_t *outLen, YencInfo *info) {
  memset(info, 0, sizeof *info);
  *outLen = 0;
  const char *p = in, *e = in + n, *next;
  /* the =ybegin line (anything before it, a few text lines some posters add, is skipped) */
  for (;; p = next) {
    if (p >= e)
      return YENC_NOHEAD;
    const char *le = line_end(p, e, &next);
    if (is_kw(p, le, "=ybegin ")) {
      read_begin(p + 1, le, info);
      p = next;
      break;
    }
  }
  if (p < e) {
    const char *le = line_end(p, e, &next);
    if (is_kw(p, le, "=ypart ")) {
      info->begin = kv_num(p + 1, le, "begin=", 0);
      info->end = kv_num(p + 1, le, "end=", 0);
      p = next;
    }
  }
  size_t o = 0;
  int ended = 0;
  while (p < e) {
    const char *le = line_end(p, e, &next);
    if (is_kw(p, le, "=yend")) {
      long long sz = kv_num(p + 1, le, "size=", -1);
      unsigned c;
      if (kv_hex(p + 1, le, "pcrc32=", &c) || (!info->begin && kv_hex(p + 1, le, "crc32=", &c))) {
        info->crc = c;
        info->hasCrc = 1;
      }
      ended = 1;
      if (sz >= 0 && (size_t)sz != o)
        return YENC_SIZE;
      break;
    }
    for (const char *s = p; s < le; s++) {
      unsigned char c = (unsigned char)*s;
      if (c == '=') {
        if (++s >= le)
          break; /* (an escape cut at the line's end: nothing follows it) */
        c = (unsigned char)(*s - 64);
      }
      if (o >= cap)
        return YENC_ROOM;
      out[o++] = (unsigned char)(c - 42);
    }
    p = next;
  }
  *outLen = o;
  if (!ended)
    return YENC_NOEND;
  if (info->begin && info->end && (long long)o != info->end - info->begin + 1)
    return YENC_SIZE;
  if (!info->begin && info->size >= 0 && (long long)o != info->size)
    return YENC_SIZE;
  if (info->hasCrc && (unsigned)crc32(0L, out, (uInt)o) != info->crc)
    return YENC_CRC;
  return YENC_OK;
}
const char *yenc_why(int err) {
  switch (err) {
  case YENC_OK:
    return "ok";
  case YENC_NOHEAD:
    return "not a yEnc post";
  case YENC_NOEND:
    return "the post is cut short";
  case YENC_CRC:
    return "CRC mismatch";
  case YENC_SIZE:
    return "size mismatch";
  default:
    return "no room";
  }
}
