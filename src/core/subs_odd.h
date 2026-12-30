/* subs_odd.h : what core/subs.c reads besides SRT, WebVTT and SubStation: a file inside a .zip, and the older formats
   of one line per subtitle (MicroDVD, MPL2, TMPlayer) or with both times in one line and no arrow (SubViewer, YouTube's
   .sbv). For subs.c alone; pure functions of bytes */
#ifndef SB_SUBS_ODD_H
#define SB_SUBS_ODD_H
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#define ZIP_SUB_MAX (16u << 20)
static unsigned zip_u16(const unsigned char *p) {
  return p[0] | (unsigned)p[1] << 8;
}
static size_t zip_u32(const unsigned char *p) {
  return zip_u16(p) | (size_t)zip_u16(p + 2) << 16;
}
/* the first subtitle file of the archive, unpacked (malloc'd); NULL when it has none that can be read. sure: only with
   an ending that nothing else has (a ".txt" may be a note, a ".sub" pictures) */
static unsigned char *zip_pick(const unsigned char *b, size_t n, size_t *len, int sure) {
  if (n < 22 || memcmp(b, "PK\3\4", 4))
    return NULL;
  size_t dir = n - 22;
  while (memcmp(b + dir, "PK\5\6", 4)) /* the directory's own entry, before a comment of up to 64 KB */
    if (!dir-- || n - dir > 22 + 65535)
      return NULL;
  size_t at = zip_u32(b + dir + 16);
  for (unsigned i = zip_u16(b + dir + 10); i && at < dir && dir - at >= 46 && !memcmp(b + at, "PK\1\2", 4); i--) {
    const unsigned char *d = b + at;
    size_t nl = zip_u16(d + 28), packed = zip_u32(d + 20), whole = zip_u32(d + 24), f = zip_u32(d + 42);
    if (nl > dir - at - 46)
      return NULL;
    const char *ext = (const char *)d + 46 + nl - 4;
    int ours = 0;
    static const char *const E[] = { ".srt", ".ass", ".ssa", ".vtt", ".sub", ".sbv", ".txt" };
    for (size_t k = 0; k < sizeof E / sizeof *E && nl > 4 && (!sure || k < 4); k++)
      ours |= !strncasecmp(ext, E[k], 4);
    const char *name = (const char *)d + 46 + nl;
    while (name > (const char *)d + 46 && name[-1] != '/')
      name--;
    if (ours &&
        ((nl > 9 && !memcmp(d + 46, "__MACOSX/", 9)) || !strncmp(name, "._", 2))) /* (a Mac's notes about the file) */
      ours = 0;
    at += 46 + nl + zip_u16(d + 30) + zip_u16(d + 32);
    if (!ours || !whole || whole > ZIP_SUB_MAX || (zip_u16(d + 8) & 1) || f >= n || n - f < 30 ||
        memcmp(b + f, "PK\3\4", 4))
      continue;
    size_t data = f + 30 + zip_u16(b + f + 26) + zip_u16(b + f + 28);
    if (data > n || packed > n - data)
      continue;
    unsigned char *out = malloc(whole);
    if (!out)
      return NULL;
    unsigned how = zip_u16(d + 10);
    if (how == 0 && packed == whole) {
      memcpy(out, b + data, whole);
      *len = whole;
      return out;
    }
    z_stream z;
    memset(&z, 0, sizeof z);
    if (how == 8 && inflateInit2(&z, -MAX_WBITS) == Z_OK) {
      z.next_in = (unsigned char *)b + data;
      z.avail_in = (uInt)packed;
      z.next_out = out;
      z.avail_out = (uInt)whole;
      inflate(&z, Z_FINISH);
      *len = whole - z.avail_out;
      inflateEnd(&z);
      if (*len)
        return out;
    }
    free(out);
  }
  return NULL;
}
static unsigned char *zip_sub(const unsigned char *b, size_t n, size_t *len) {
  unsigned char *out = zip_pick(b, n, len, 1);
  return out ? out : zip_pick(b, n, len, 0);
}

enum { ODD_NONE, ODD_DVD, ODD_MPL2, ODD_TMP, ODD_VIEWER };
typedef struct {
  double a, b; /* b < 0: the format does not say when it goes */
  const char *text;
} OddLine;
static const char *odd_num(const char *p, char open, char shut, double *v) { /* {123} */
  char *e;
  if (*p != open || !isdigit((unsigned char)p[1]))
    return NULL;
  *v = strtod(p + 1, &e);
  return *e == shut && e - p < 12 ? e + 1 : NULL;
}
static const char *odd_clock(const char *p, double *v) { /* 0:00:01, with or without a fraction */
  int f[3] = { 0, 0, 0 };
  for (int i = 0; i < 3; i++) {
    int k = 0;
    for (; k < 3 && isdigit((unsigned char)*p); k++)
      f[i] = f[i] * 10 + *p++ - '0';
    if (!k || (i < 2 && *p++ != ':'))
      return NULL;
  }
  *v = f[0] * 3600.0 + f[1] * 60.0 + f[2];
  if (*p == '.') {
    double unit = .1;
    for (p++; isdigit((unsigned char)*p); p++, unit /= 10)
      *v += (*p - '0') * unit;
  }
  return p;
}
static int odd_line(const char *p, OddLine *l) {
  const char *q;
  if ((q = odd_num(p, '{', '}', &l->a))) {
    if (!strncmp(q, "{}", 2)) {
      l->b = -1;
      l->text = q + 2;
      return ODD_DVD;
    }
    return (l->text = odd_num(q, '{', '}', &l->b)) ? ODD_DVD : ODD_NONE;
  }
  if ((q = odd_num(p, '[', ']', &l->a))) {
    if (!strncmp(q, "[]", 2)) {
      l->b = -1;
      l->text = q + 2;
      return ODD_MPL2;
    }
    return (l->text = odd_num(q, '[', ']', &l->b)) ? ODD_MPL2 : ODD_NONE;
  }
  if ((q = odd_clock(p, &l->a))) {
    const char *z;
    if (*q == ',' && (z = odd_clock(q + 1, &l->b)) && z[strspn(z, " \t")] == '\n') {
      l->text = z;
      return ODD_VIEWER;
    }
    l->b = -1;
    l->text = q + 1;
    return *q == ':' || *q == '=' ? ODD_TMP : ODD_NONE;
  }
  return ODD_NONE;
}
static double odd_rate(const char *p) { /* {1}{1}25.000, or 23,976: the pictures a second */
  double v = 0, unit = 0;
  for (int i = 0; i < 8 && (isdigit((unsigned char)*p) || ((*p == '.' || *p == ',') && unit == 0)); i++, p++)
    if (!isdigit((unsigned char)*p))
      unit = 1;
    else if (unit == 0)
      v = v * 10 + *p - '0';
    else
      v += (*p - '0') * (unit /= 10);
  return v;
}
/* reads buf (line ends '\n') as one of them; put gets each line's times and words, '\n' between its rows. 1 when it was
   one: at least two lines, and most of the file's */
static int odd_read(const char *buf, void (*put)(double s, double e, const char *text, const char *end, void *ud),
                    void *ud) {
  for (int pass = 0, kind = 0; pass < 2; pass++) {
    int hits = 0, others = 0, inside = 0;
    double fps = 23.976;
    for (const char *p = buf, *nx; *p; p = nx) {
      const char *z = p + strcspn(p, "\n");
      OddLine l;
      nx = *z ? z + 1 : z;
      if (z == p) {
        inside = 0;
        continue;
      }
      int k = *z ? odd_line(p, &l) : ODD_NONE;
      if (!*z) { /* (a last line without its end) */
        char last[2048];
        size_t n = (size_t)(z - p) < sizeof last - 2 ? (size_t)(z - p) : sizeof last - 2;
        memcpy(last, p, n);
        last[n] = '\n';
        last[n + 1] = 0;
        k = odd_line(last, &l);
        l.text = k ? p + (l.text - last) : p;
      }
      if (!k || (kind && k != kind)) {
        others += !inside && !hits ? 0 : !inside;
        continue;
      }
      if (!kind)
        kind = k;
      hits++;
      inside = k == ODD_VIEWER;
      if (!pass)
        continue;
      double end = l.b, start = l.a;
      const char *text = l.text;
      if (k == ODD_DVD) {
        double said = hits == 1 && l.a <= 1 && l.b <= 1 ? odd_rate(l.text) : 0;
        if (said > 5 && said < 121) {
          fps = said;
          continue;
        }
        start /= fps;
        end = end < 0 ? end : end / fps;
      } else if (k == ODD_MPL2) {
        start /= 10;
        end = end < 0 ? end : end / 10;
      } else if (k == ODD_VIEWER) { /* the rows below, up to an empty one */
        text = *z ? z + 1 : z;
        for (z = text; *z && *z != '\n'; z += *z == '\n')
          z += strcspn(z, "\n");
      }
      if (end <= start) { /* until the next one, for as long as it takes to read */
        OddLine n;
        double stay = 1.5 + (double)(z - text) * .06;
        end = start + (stay > 7 ? 7 : stay);
        if (*nx && odd_line(nx, &n) == k) {
          double at = k == ODD_DVD ? n.a / fps : k == ODD_MPL2 ? n.a / 10 : n.a;
          if (at > start && at < end)
            end = at;
        }
      }
      put(start, end, text, z, ud);
    }
    if (hits < 2 || others > hits)
      return 0;
  }
  return 1;
}
#endif
