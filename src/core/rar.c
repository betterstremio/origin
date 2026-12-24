#include "core/rar.h"
#include <string.h>
#include <zlib.h>

static const unsigned char SIG4[7] = { 0x52, 0x61, 0x72, 0x21, 0x1a, 0x07, 0x00 };
static const unsigned char SIG5[8] = { 0x52, 0x61, 0x72, 0x21, 0x1a, 0x07, 0x01, 0x00 };

static unsigned le16(const unsigned char *p) {
  return (unsigned)p[0] | (unsigned)p[1] << 8;
}
static unsigned long le32(const unsigned char *p) {
  return (unsigned long)p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24;
}
/* RAR 5's variable-length number at p (up to e): its length, 0 when cut short or longer than 10 bytes */
static int vint(const unsigned char *p, const unsigned char *e, unsigned long long *v) {
  *v = 0;
  for (int i = 0; i < 10 && p + i < e; i++) {
    *v |= (unsigned long long)(p[i] & 0x7f) << (7 * i);
    if (!(p[i] & 0x80))
      return i + 1;
  }
  return 0;
}
static void put_name(char *out, size_t cap, const unsigned char *p, size_t n) {
  size_t l = 0;
  while (l < n && p[l])
    l++; /* (RAR 4's Unicode names: the plain name, then a 0, then the encoded one) */
  if (l >= cap)
    l = cap - 1;
  memcpy(out, p, l);
  out[l] = 0;
  for (size_t i = 0; i < l; i++)
    if (out[i] == '\\')
      out[i] = '/';
}

/* ---- RAR 4 ---- */
static int block4(const unsigned char *b, size_t n, long long at, RarEntry *e, long long *next, int *type) {
  if (n < 7)
    return RAR_SHORT;
  unsigned flags = le16(b + 3), hs = le16(b + 5);
  *type = b[2];
  if (hs < 7)
    return RAR_BAD;
  if (n < hs)
    return RAR_SHORT;
  if ((crc32(0L, b + 2, hs - 2) & 0xffff) != le16(b))
    return RAR_BAD;
  unsigned long long add = 0;
  if (flags & 0x8000) {
    if (hs < 11)
      return RAR_BAD;
    add = le32(b + 7);
  }
  if (b[2] == 0x74) { /* a file */
    if (hs < 32)
      return RAR_BAD;
    unsigned long long packed = le32(b + 7), size = le32(b + 11);
    unsigned nameLen = le16(b + 26);
    size_t nameAt = 32;
    if (flags & 0x100) { /* LHD_LARGE: the high halves of both sizes */
      if (hs < 40)
        return RAR_BAD;
      packed |= (unsigned long long)le32(b + 32) << 32;
      size |= (unsigned long long)le32(b + 36) << 32;
      nameAt = 40;
    }
    if (nameAt + nameLen > hs || packed > (unsigned long long)RAR_SIZE_MAX || size > (unsigned long long)RAR_SIZE_MAX)
      return RAR_BAD;
    memset(e, 0, sizeof *e);
    put_name(e->name, sizeof e->name, b + nameAt, nameLen);
    e->dataAt = at + hs;
    e->packed = (long long)packed;
    e->size = (long long)size;
    e->splitBefore = !!(flags & 0x01);
    e->splitAfter = !!(flags & 0x02);
    e->encrypted = !!(flags & 0x04);
    e->dir = (flags & 0xe0) == 0xe0;
    e->stored = b[25] == 0x30;
    *next = at + hs + (long long)packed;
    return RAR_FILE;
  }
  *next = at + hs + (long long)add;
  return b[2] == 0x7b ? RAR_END : RAR_SKIP;
}

/* ---- RAR 5 ---- */
typedef struct {
  unsigned long long type, flags, extra, data;
  const unsigned char *body, *end, *extraAt; /* body: after the common fields; end: the header's end */
  long long total; /* the whole header with its CRC and size: where its data starts, from the block's start */
} Head5;
static int head5(const unsigned char *b, size_t n, Head5 *h) {
  if (n < 6)
    return RAR_SHORT;
  const unsigned char *e = b + n, *p = b + 4;
  unsigned long long hs;
  int k = vint(p, e, &hs);
  if (!k)
    return n >= 14 ? RAR_BAD : RAR_SHORT;
  if (!hs || hs > (2u << 20))
    return RAR_BAD;
  p += k;
  if ((size_t)(p - b) + hs > n)
    return RAR_SHORT;
  if (crc32(0L, b + 4, (uInt)((size_t)(p - b) - 4 + hs)) != le32(b))
    return RAR_BAD;
  h->end = p + hs;
  h->total = (long long)((size_t)(p - b) + hs);
  h->type = h->flags = h->extra = h->data = 0;
  if (!(k = vint(p, h->end, &h->type)))
    return RAR_BAD;
  p += k;
  if (!(k = vint(p, h->end, &h->flags)))
    return RAR_BAD;
  p += k;
  if (h->flags & 1) {
    if (!(k = vint(p, h->end, &h->extra)))
      return RAR_BAD;
    p += k;
  }
  if (h->flags & 2) {
    if (!(k = vint(p, h->end, &h->data)))
      return RAR_BAD;
    p += k;
  }
  if (h->extra > (unsigned long long)(h->end - p) || h->data > (unsigned long long)RAR_SIZE_MAX)
    return RAR_BAD;
  h->body = p;
  h->extraAt = h->end - h->extra;
  return 1;
}
static int block5(const unsigned char *b, size_t n, long long at, RarEntry *e, long long *next) {
  Head5 h;
  int r = head5(b, n, &h);
  if (r != 1)
    return r;
  *next = at + h.total + (long long)h.data;
  if (h.type == 5)
    return RAR_END;
  if (h.type != 2)
    return RAR_SKIP;
  const unsigned char *p = h.body, *pe = h.extraAt;
  unsigned long long ff, size, attr, comp, os, nl;
  int k;
  if (!(k = vint(p, pe, &ff)))
    return RAR_BAD;
  p += k;
  if (!(k = vint(p, pe, &size)))
    return RAR_BAD;
  p += k;
  if (!(k = vint(p, pe, &attr)))
    return RAR_BAD;
  p += k;
  if (ff & 2)
    p += 4; /* mtime */
  if (ff & 4)
    p += 4; /* the data's CRC32 */
  if (p > pe || !(k = vint(p, pe, &comp)))
    return RAR_BAD;
  p += k;
  if (!(k = vint(p, pe, &os)))
    return RAR_BAD;
  p += k;
  if (!(k = vint(p, pe, &nl)))
    return RAR_BAD;
  p += k;
  if (nl > (unsigned long long)(pe - p) || (!(ff & 8) && size > (unsigned long long)RAR_SIZE_MAX))
    return RAR_BAD;
  memset(e, 0, sizeof *e);
  put_name(e->name, sizeof e->name, p, (size_t)nl);
  e->dataAt = at + h.total;
  e->packed = (long long)h.data;
  e->size = (ff & 8) ? -1 : (long long)size;
  e->splitBefore = !!(h.flags & 0x08);
  e->splitAfter = !!(h.flags & 0x10);
  e->dir = !!(ff & 1);
  e->stored = ((comp >> 7) & 7) == 0;
  for (const unsigned char *x = h.extraAt; x < h.end;) { /* the extra area's records: type 1 is encryption */
    unsigned long long rs, rt;
    if (!(k = vint(x, h.end, &rs)) || !rs || rs > (unsigned long long)(h.end - x - k))
      break;
    int k2 = vint(x + k, h.end, &rt);
    if (k2 && rt == 1)
      e->encrypted = 1;
    x += k + rs;
  }
  return RAR_FILE;
}

int rar_open(const unsigned char *b, size_t n, RarArc *a, long long *next) {
  memset(a, 0, sizeof *a);
  a->volNum = -1;
  if (n >= 8 && !memcmp(b, SIG5, 8)) {
    a->version = 5;
    Head5 h;
    if (head5(b + 8, n - 8, &h) != 1)
      return 0;
    if (h.type == 4) { /* the archive's headers are encrypted */
      a->encHeaders = 1;
      *next = 8 + h.total;
      return 1;
    }
    if (h.type != 1)
      return 0;
    unsigned long long af, vn;
    int k = vint(h.body, h.extraAt, &af);
    if (!k)
      return 0;
    a->volume = !!(af & 1);
    if (af & 2) {
      if (!vint(h.body + k, h.extraAt, &vn))
        return 0;
      a->volNum = (int)(vn < 100000 ? vn : 100000);
    } else
      a->volNum = 0;
    a->first = a->volNum == 0;
    *next = 8 + h.total + (long long)h.data;
    return 1;
  }
  if (n >= 7 + 13 && !memcmp(b, SIG4, 7)) {
    a->version = 4;
    RarEntry e;
    long long nx;
    int type = 0;
    if (block4(b + 7, n - 7, 7, &e, &nx, &type) <= 0 || type != 0x73)
      return 0;
    unsigned flags = le16(b + 7 + 3);
    a->volume = !!(flags & 0x01);
    a->first = !a->volume || !!(flags & 0x100);
    a->encHeaders = !!(flags & 0x80);
    *next = nx;
    return 1;
  }
  return 0;
}
int rar_block(const RarArc *a, const unsigned char *b, size_t n, long long at, RarEntry *e, long long *next) {
  if (a->encHeaders)
    return RAR_BAD;
  if (a->version == 5)
    return block5(b, n, at, e, next);
  int type;
  return block4(b, n, at, e, next, &type);
}
