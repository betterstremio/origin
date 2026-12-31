#include "core/picsub.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef const unsigned char cu8;
#define REGIONS 16
#define OBJECTS 64
#define CLUTS 16
#define WIDE 1920
#define HIGH 1088

typedef struct {
  int id, w, h, clut, on; /* on: it has been described */
  unsigned char *px; /* w * h colours */
} Region;
typedef struct {
  int id;
  uint32_t two[4], four[16], eight[256]; /* RGBA, the first byte red */
} Clut;
typedef struct {
  int region, x, y;
} Shown;
typedef struct { /* where an object goes: a region says it before the object comes */
  int id, region, x, y;
} Use;
struct PicDec {
  int kind;
  PgsDec *pgs;
  int fw, fh;
  /* a DVD's */
  uint32_t colour[16];
  unsigned char *spu;
  long n;
  /* television's */
  Region r[REGIONS];
  Clut c[CLUTS];
  Use use[OBJECTS];
  Shown shown[REGIONS];
  int nuse, nshown;
  int ox, oy; /* where the regions are counted from */
  unsigned char page[4]; /* this track's page, and the one shared with others; all 0: any */
};

static int be16(cu8 *b) {
  return b[0] << 8 | b[1];
}
static uint32_t rgba(int r, int g, int b, int a) {
  unsigned char c[4] = { (unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)a };
  uint32_t v;
  memcpy(&v, c, 4);
  return v;
}
static int byte(float v) {
  return v < 0 ? 0 : v > 255 ? 255 : (int)(v + 0.5f);
}
int picsub_kind(const char *c) {
  return !strcmp(c, "S_HDMV/PGS") ? PICSUB_PGS
         : !strcmp(c, "S_VOBSUB") ? PICSUB_VOB
         : !strcmp(c, "S_DVBSUB") ? PICSUB_DVB
                                  : PICSUB_NONE;
}

/* ---- a DVD's: a picture of four colours in two fields, and what to do with it and when ---- */
#define SPU_COMMANDS 4096 /* a real one has some ten: more would only keep the reader busy */
typedef struct {
  int x, y, w, h, top, bottom; /* top, bottom: where the two fields' lines begin */
  int colour[4], alpha[4];
  double from, to; /* from the block's time, seconds; to 0: no end is given */
  int shows, forced;
} Spu;
static int spu_read(cu8 *b, long n, Spu *s) {
  *s = (Spu){ .top = -1 };
  if (n < 4)
    return 0;
  long at = be16(b + 2), last = -1;
  int left = SPU_COMMANDS;
  while (at > last && at + 4 <= n) {
    double t = be16(b + at) * 1024 / 90000.0;
    long next = be16(b + at + 2), o = at + 4;
    int done = 0;
    while (o < n && !done) {
      int cmd = b[o++];
      long need = cmd == 3 || cmd == 4 ? 2 : cmd == 5 ? 6 : cmd == 6 ? 4 : cmd == 7 ? 2 : 0;
      if (o + need > n || !left--)
        return 0;
      if (cmd <= 1 && !s->shows) {
        s->shows = 1;
        s->forced = !cmd;
        s->from = t;
      } else if (cmd == 2 && s->shows && s->to <= 0)
        s->to = t;
      else if (cmd == 3 && s->to <= 0)
        for (int i = 0; i < 4; i++)
          s->colour[3 - i] = b[o + i / 2] >> (i & 1 ? 0 : 4) & 15;
      else if (cmd == 4 && s->to <= 0) { /* (a fade's fainter steps must not be what stays) */
        int a[4], now = 0, had = 0;
        for (int i = 0; i < 4; i++) {
          now += a[3 - i] = b[o + i / 2] >> (i & 1 ? 0 : 4) & 15;
          had += s->alpha[i];
        }
        if (now > had)
          memcpy(s->alpha, a, sizeof a);
      } else if (cmd == 5) {
        int x1 = b[o] << 4 | b[o + 1] >> 4, x2 = (b[o + 1] & 15) << 8 | b[o + 2];
        int y1 = b[o + 3] << 4 | b[o + 4] >> 4, y2 = (b[o + 4] & 15) << 8 | b[o + 5];
        s->x = x1;
        s->y = y1;
        s->w = x2 - x1 + 1;
        s->h = y2 - y1 + 1;
      } else if (cmd == 6) {
        s->top = be16(b + o);
        s->bottom = be16(b + o + 2);
      } else if (cmd == 7)
        need = be16(b + o) < 2 ? 2 : be16(b + o);
      else if (cmd > 7)
        done = 1; /* (0xff, or one nobody knows) */
      o += need;
    }
    last = at;
    at = next;
  }
  return s->shows && s->top >= 0 && s->w > 0 && s->h > 0 && s->w <= WIDE && s->h <= HIGH;
}
/* a field's line from nibble *at on: pairs of a run and a colour, 0 the rest of the line */
static void spu_line(cu8 *b, long n, long *at, unsigned char *o, int w) {
  for (int x = 0; x < w;) {
    int v = 0;
    for (int k = 0; k < 4; k++) { /* 4, 8, 12 or 16 bits, as many as it takes */
      if (*at >= 2 * n)
        return;
      v = v << 4 | (b[*at / 2] >> (*at & 1 ? 0 : 4) & 15);
      ++*at;
      if (v >= 4 << (2 * k))
        break;
    }
    int run = v >> 2;
    if (!run || run > w - x)
      run = w - x;
    memset(o + x, v & 3, (size_t)run);
    x += run;
  }
  *at += *at & 1;
}
static int spu_picture(const PicDec *d, PgsPicture *out) {
  Spu s;
  if (!d->spu || !spu_read(d->spu, d->n, &s))
    return 0;
  unsigned char *line = calloc(1, (size_t)s.w);
  uint32_t *px = line ? malloc((size_t)s.w * s.h * 4) : NULL, c[4];
  if (!px) {
    free(line);
    return -1;
  }
  for (int i = 0; i < 4; i++) {
    c[i] = d->colour[s.colour[i]];
    ((unsigned char *)&c[i])[3] = (unsigned char)(s.alpha[i] * 17);
  }
  long at[2] = { 2L * s.top, 2L * s.bottom };
  for (int y = 0; y < s.h; y++) {
    memset(line, 0, (size_t)s.w);
    spu_line(d->spu, d->n, &at[y & 1], line, s.w);
    for (int x = 0; x < s.w; x++)
      px[(long)y * s.w + x] = c[line[x]];
  }
  free(line);
  *out = (PgsPicture){ .fw = d->fw, .fh = d->fh, .n = 1, .part = { { s.x, s.y, s.w, s.h, 0 } }, .w = s.w, .h = s.h };
  out->rgba = (unsigned char *)px;
  return 1;
}
/* the .idx file's lines: "size: 720x576", "palette: 000000, f0f0f0, ..." */
static void vob_private(PicDec *d, cu8 *priv, long n) {
  static const unsigned char GREY[4] = { 0, 255, 64,
                                         160 }; /* (without colours of its own: letters light, edges dark) */
  for (int i = 0; i < 16; i++)
    d->colour[i] = rgba(GREY[i & 3], GREY[i & 3], GREY[i & 3], 255);
  char *t = priv && n > 0 && n < 65536 ? malloc((size_t)n + 1) : NULL;
  if (!t)
    return;
  memcpy(t, priv, (size_t)n);
  t[n] = 0;
  int w, h;
  char *p = strstr(t, "size:");
  if (p && sscanf(p + 5, " %dx%d", &w, &h) == 2 && w > 0 && h > 0 && w <= WIDE && h <= HIGH) {
    d->fw = w;
    d->fh = h;
  }
  if ((p = strstr(t, "palette:")))
    p += 8;
  for (int i = 0; p && i < 16; i++) {
    char *e;
    p += strspn(p, " ,\t");
    unsigned long v = strtoul(p, &e, 16);
    if (e == p)
      break;
    d->colour[i] = rgba(v >> 16 & 255, v >> 8 & 255, v & 255, 255);
    p = e;
  }
  free(t);
}

/* ---- television's: regions of the picture, objects drawn into them, tables of colours ---- */
static void clut_default(Clut *c) {
  for (int i = 0; i < 256; i++) {
    int a = i & 0x88, hi = a == 0x88 ? 0 : 1,
        add = a == 0x88   ? 0
              : a == 0x80 ? 127
                          : 0,
        one = a & 0x80 ? 43 : 85, two = a & 0x80 ? 85 : 170;
    int r = add + (i & 1 ? one : 0) + (i & 0x10 ? two : 0), g = add + (i & 2 ? one : 0) + (i & 0x20 ? two : 0),
        b = add + (i & 4 ? one : 0) + (i & 0x40 ? two : 0);
    c->eight[i] = i < 8 ? rgba(i & 1 ? 255 : 0, i & 2 ? 255 : 0, i & 4 ? 255 : 0, i ? 63 : 0)
                        : rgba(byte((float)r), byte((float)g), byte((float)b), hi && (i & 8) ? 127 : 255);
  }
  for (int i = 0; i < 16; i++) {
    int v = i & 8 ? 127 : 255;
    c->four[i] = i ? rgba(i & 1 ? v : 0, i & 2 ? v : 0, i & 4 ? v : 0, 255) : 0;
  }
  c->two[0] = 0;
  c->two[1] = rgba(255, 255, 255, 255);
  c->two[2] = rgba(0, 0, 0, 255);
  c->two[3] = rgba(127, 127, 127, 255);
}
static Clut *clut_of(PicDec *d, int id) {
  Clut *c = NULL;
  for (int i = 0; i < CLUTS; i++) {
    if (d->c[i].id == id + 1)
      return &d->c[i];
    if (!c && !d->c[i].id)
      c = &d->c[i];
  }
  if (!c)
    c = &d->c[id % CLUTS];
  c->id = id + 1;
  clut_default(c);
  return c;
}
static Region *region_of(PicDec *d, int id, int make) {
  Region *r = NULL;
  for (int i = 0; i < REGIONS; i++) {
    if (d->r[i].on && d->r[i].id == id)
      return &d->r[i];
    if (!r && !d->r[i].on)
      r = &d->r[i];
  }
  return make ? r : NULL;
}
/* a segment of the track's own page, or of the shared one */
static int dvb_ours(cu8 page[4], cu8 *seg, int own) {
  static const unsigned char ANY[4];
  return !memcmp(page, ANY, 4) || !memcmp(page, seg + 2, 2) || (!own && !memcmp(page + 2, seg + 2, 2));
}
static void dvb_clear(PicDec *d) {
  for (int i = 0; i < REGIONS; i++) {
    free(d->r[i].px);
    d->r[i] = (Region){ 0 };
  }
  memset(d->c, 0, sizeof d->c);
  d->nuse = d->nshown = 0;
}
static void dvb_region(PicDec *d, cu8 *b, long n) {
  if (n < 10)
    return;
  int id = b[0], fill = b[1] >> 3 & 1, w = be16(b + 2), h = be16(b + 4), depth = b[6] >> 2 & 7;
  if (w < 1 || h < 1 || w > WIDE || h > HIGH)
    return;
  Region *r = region_of(d, id, 1);
  if (!r)
    return;
  if (!r->px || r->w != w || r->h != h) {
    unsigned char *p = calloc((size_t)w, (size_t)h);
    if (!p)
      return;
    free(r->px);
    r->px = p;
    r->w = w;
    r->h = h;
    fill = 1;
  }
  r->id = id;
  r->on = 1;
  r->clut = b[7] | depth << 8;
  if (fill)
    memset(r->px, depth == 3 ? b[8] : depth == 2 ? b[9] >> 4 : b[9] >> 2 & 3, (size_t)w * h);
  int k = 0; /* what this region used before goes */
  for (int i = 0; i < d->nuse; i++)
    if (d->use[i].region != id)
      d->use[k++] = d->use[i];
  d->nuse = k;
  for (long o = 10; o + 6 <= n;) {
    int type = b[o + 2] >> 6;
    if (d->nuse < OBJECTS)
      d->use[d->nuse++] = (Use){ be16(b + o), id, be16(b + o + 2) & 0xfff, be16(b + o + 4) & 0xfff };
    o += type == 1 || type == 2 ? 8 : 6;
  }
}
static void dvb_clut(PicDec *d, cu8 *b, long n) {
  if (n < 2)
    return;
  Clut *c = clut_of(d, b[0]);
  for (long o = 2; o + 4 <= n;) {
    int id = b[o], f = b[o + 1], y, cr, cb, t;
    if (f & 1) {
      if (o + 6 > n)
        return;
      y = b[o + 2], cr = b[o + 3], cb = b[o + 4], t = b[o + 5];
      o += 6;
    } else {
      int v = be16(b + o + 2);
      y = v >> 8 & 0xfc, cr = v >> 2 & 0xf0, cb = v << 2 & 0xf0, t = v << 6 & 0xc0;
      o += 4;
    }
    float l = 1.164f * (y - 16), u = cb - 128.f, w = cr - 128.f;
    uint32_t q = y ? rgba(byte(l + 1.596f * w), byte(l - 0.813f * w - 0.391f * u), byte(l + 2.018f * u), 255 - t) : 0;
    if (f & 0x80 && id < 4)
      c->two[id] = q;
    if (f & 0x40 && id < 16)
      c->four[id] = q;
    if (f & 0x20)
      c->eight[id] = q;
  }
}
typedef struct {
  cu8 *b;
  long bit, end; /* in bits */
} Bits;
static int bits(Bits *s, int n) {
  int v = 0;
  for (; n > 0; n--, s->bit++)
    v = v << 1 | (s->bit < s->end ? s->b[s->bit / 8] >> (7 - s->bit % 8) & 1 : 0);
  return v;
}
/* one code of a string of pixels: how many, and the colour; 0 the string is over */
static int dvb_run(Bits *s, int depth, int *c) {
  if (s->bit >= s->end)
    return 0;
  if (depth == 1) {
    if ((*c = bits(s, 2)))
      return 1;
    if (bits(s, 1)) {
      int n = 3 + bits(s, 3);
      *c = bits(s, 2);
      return n;
    }
    if (bits(s, 1))
      return 1;
    int k = bits(s, 2), n = k == 1 ? 2 : k == 2 ? 12 + bits(s, 4) : k == 3 ? 29 + bits(s, 8) : 0;
    if (k > 1)
      *c = bits(s, 2);
    return n;
  }
  if (depth == 2) {
    if ((*c = bits(s, 4)))
      return 1;
    if (!bits(s, 1)) {
      int n = bits(s, 3);
      return n ? n + 2 : 0;
    }
    if (!bits(s, 1)) {
      int n = 4 + bits(s, 2);
      *c = bits(s, 4);
      return n;
    }
    int k = bits(s, 2), n = k == 0 ? 1 : k == 1 ? 2 : k == 2 ? 9 + bits(s, 4) : 25 + bits(s, 8);
    if (k > 1)
      *c = bits(s, 4);
    return n;
  }
  if ((*c = bits(s, 8)))
    return 1;
  int more = bits(s, 1), n = bits(s, 7);
  if (more)
    *c = bits(s, 8);
  return n;
}
/* one field of an object into a region, every second line from y on */
static void dvb_field(Region *r, int x0, int y, cu8 *b, long n) {
  int x = x0;
  unsigned char map4[4] = { 0, 7, 8, 15 }, map8[4] = { 0, 0x77, 0x88, 0xff }, map48[16];
  for (int i = 0; i < 16; i++)
    map48[i] = (unsigned char)(i * 17);
  int have = r->clut >> 8;
  for (long o = 0; o < n;) {
    int type = b[o++];
    if (type == 0xf0) {
      x = x0;
      y += 2;
    } else if (type == 0x20 || type == 0x21 || type == 0x22) {
      long k = type == 0x20 ? 2 : type == 0x21 ? 4 : 16;
      if (o + k > n)
        return;
      if (type == 0x20)
        for (int i = 0; i < 4; i++)
          map4[i] = b[o + i / 2] >> (i & 1 ? 0 : 4) & 15;
      else
        memcpy(type == 0x21 ? map8 : map48, b + o, (size_t)k);
      o += k;
    } else if (type >= 0x10 && type <= 0x12) {
      int depth = type - 0x0f, c = 0;
      Bits s = { b + o, 0, (n - o) * 8 };
      for (int k; (k = dvb_run(&s, depth, &c));) {
        int v = depth == 1 && have == 2   ? map4[c]
                : depth == 1 && have == 3 ? map8[c]
                : depth == 2 && have == 3 ? map48[c]
                                          : c;
        for (; k > 0; k--, x++)
          if (x >= 0 && x < r->w && y >= 0 && y < r->h)
            r->px[(long)y * r->w + x] = (unsigned char)v;
        if (x > WIDE)
          break;
      }
      o += (s.bit + 7) / 8;
    } else
      return;
  }
}
static void dvb_object(PicDec *d, cu8 *b, long n) {
  if (n < 7 || (b[2] >> 2 & 3))
    return; /* (letters by their numbers: nobody sends them) */
  int id = be16(b);
  long top = be16(b + 3), bottom = be16(b + 5);
  if (7 + top + bottom > n)
    return;
  for (int i = 0; i < d->nuse; i++) {
    Region *r = d->use[i].id == id ? region_of(d, d->use[i].region, 0) : NULL;
    if (!r)
      continue;
    dvb_field(r, d->use[i].x, d->use[i].y, b + 7, top);
    dvb_field(r, d->use[i].x, d->use[i].y + 1, bottom ? b + 7 + top : b + 7, bottom ? bottom : top);
  }
}
/* the segments of a block: fn for each; in a transport stream two bytes come before them */
static cu8 *dvb_first(cu8 *b, long *n) {
  if (*n >= 2 && b[0] == 0x20 && !b[1]) {
    *n -= 2;
    return b + 2;
  }
  return b;
}
static void dvb_feed(PicDec *d, cu8 *b, long n) {
  b = dvb_first(b, &n);
  for (long o = 0; o + 6 <= n && b[o] == 0x0f;) {
    int type = b[o + 1];
    long len = be16(b + o + 4);
    cu8 *p = b + o + 6;
    if (len > n - o - 6)
      break;
    if (!dvb_ours(d->page, b + o, type == 0x10)) {
      o += 6 + len;
      continue;
    }
    if (type == 0x10 && len >= 2) {
      if (p[1] >> 2 & 3) /* everything anew */
        dvb_clear(d);
      d->nshown = 0;
      for (long k = 2; k + 6 <= len && d->nshown < REGIONS; k += 6)
        d->shown[d->nshown++] = (Shown){ p[k], be16(p + k + 2), be16(p + k + 4) };
    } else if (type == 0x11)
      dvb_region(d, p, len);
    else if (type == 0x12)
      dvb_clut(d, p, len);
    else if (type == 0x13)
      dvb_object(d, p, len);
    else if (type == 0x14 && len >= 5) {
      int w = be16(p + 1) + 1, h = be16(p + 3) + 1;
      if (w <= WIDE && h <= HIGH) {
        d->fw = w;
        d->fh = h;
      }
      d->ox = d->oy = 0;
      if (p[0] & 8 && len >= 13) {
        d->ox = be16(p + 5);
        d->oy = be16(p + 9);
      }
    }
    o += 6 + len;
  }
}
static int dvb_picture(const PicDec *d, PgsPicture *out) {
  int x1 = WIDE, y1 = HIGH, x2 = 0, y2 = 0;
  for (int i = 0; i < d->nshown; i++) {
    const Shown *s = &d->shown[i];
    const Region *r = region_of((PicDec *)d, s->region, 0);
    if (!r)
      continue;
    x1 = s->x < x1 ? s->x : x1;
    y1 = s->y < y1 ? s->y : y1;
    x2 = s->x + r->w > x2 ? s->x + r->w : x2;
    y2 = s->y + r->h > y2 ? s->y + r->h : y2;
  }
  x2 = x2 > WIDE ? WIDE : x2;
  y2 = y2 > HIGH ? HIGH : y2;
  int w = x2 - x1, h = y2 - y1;
  if (w <= 0 || h <= 0)
    return 0;
  uint32_t *px = calloc((size_t)w * h, 4);
  if (!px)
    return -1;
  for (int i = 0; i < d->nshown; i++) {
    const Shown *s = &d->shown[i];
    const Region *r = region_of((PicDec *)d, s->region, 0);
    if (!r)
      continue;
    const Clut *c = clut_of((PicDec *)d, r->clut & 255);
    int depth = r->clut >> 8;
    for (int y = 0; y < r->h && s->y + y < y2; y++)
      for (int x = 0; x < r->w && s->x + x < x2; x++) {
        int v = r->px[(long)y * r->w + x];
        px[(long)(s->y + y - y1) * w + s->x + x - x1] = depth == 3   ? c->eight[v]
                                                        : depth == 2 ? c->four[v & 15]
                                                                     : c->two[v & 3];
      }
  }
  *out =
      (PgsPicture){ .fw = d->fw, .fh = d->fh, .n = 1, .part = { { x1 + d->ox, y1 + d->oy, w, h, 0 } }, .w = w, .h = h };
  out->rgba = (unsigned char *)px;
  return 1;
}

/* ---- all of them ---- */
int picsub_peek(int kind, cu8 *priv, long np, cu8 *b, long n, int *objects, double *hold) {
  *objects = 0;
  *hold = 0;
  if (kind == PICSUB_PGS)
    return pgs_peek(b, n, objects);
  if (kind == PICSUB_VOB) {
    Spu s;
    *objects = spu_read(b, n, &s);
    *hold = s.to > s.from ? s.to : 0;
    return 1;
  }
  unsigned char page[4] = { 0 };
  if (priv && np >= 4)
    memcpy(page, priv, 4);
  b = dvb_first(b, &n);
  for (long o = 0; o + 8 <= n && b[o] == 0x0f; o += 6 + be16(b + o + 4))
    if (b[o + 1] == 0x10 && be16(b + o + 4) >= 2 && dvb_ours(page, b + o, 1)) {
      *hold = b[o + 6];
      *objects = (be16(b + o + 4) - 2) / 6;
      return b[o + 7] >> 2 & 3 ? 1 : 0;
    }
  return -1;
}
PicDec *picdec_new(int kind, cu8 *priv, long n) {
  PicDec *d = calloc(1, sizeof *d);
  if (!d)
    return NULL;
  d->kind = kind;
  d->fw = 720;
  d->fh = 576;
  if (kind == PICSUB_PGS && !(d->pgs = pgs_new())) {
    free(d);
    return NULL;
  }
  if (kind == PICSUB_VOB)
    vob_private(d, priv, n);
  if (kind == PICSUB_DVB && priv && n >= 4)
    memcpy(d->page, priv, 4);
  return d;
}
void picdec_reset(PicDec *d) {
  if (d->pgs)
    pgs_reset(d->pgs);
  if (d->kind == PICSUB_DVB)
    dvb_clear(d);
  free(d->spu);
  d->spu = NULL;
  d->n = 0;
}
void picdec_free(PicDec *d) {
  if (!d)
    return;
  picdec_reset(d);
  pgs_free(d->pgs);
  free(d);
}
void picdec_feed(PicDec *d, cu8 *b, long n) {
  if (d->kind == PICSUB_PGS)
    pgs_feed(d->pgs, b, n);
  else if (d->kind == PICSUB_DVB)
    dvb_feed(d, b, n);
  else {
    free(d->spu);
    d->spu = n > 0 ? malloc((size_t)n) : NULL;
    d->n = d->spu ? n : 0;
    if (d->spu)
      memcpy(d->spu, b, (size_t)n);
  }
}
/* cut to what is not see-through: a DVD's picture may be as large as its frame, a region as wide as television's */
static int cut(PgsPicture *q) {
  int x1 = q->w, x2 = 0, y1 = q->h, y2 = 0;
  for (int y = 0; y < q->h; y++)
    for (int x = 0; x < q->w; x++)
      if (q->rgba[((long)y * q->w + x) * 4 + 3]) {
        x1 = x < x1 ? x : x1;
        x2 = x >= x2 ? x + 1 : x2;
        y1 = y < y1 ? y : y1;
        y2 = y + 1;
      }
  if (!x2) {
    free(q->rgba);
    *q = (PgsPicture){ 0 };
    return 0;
  }
  int w = x2 - x1, h = y2 - y1;
  for (int y = 0; y < h; y++)
    memmove(q->rgba + (long)y * w * 4, q->rgba + ((long)(y + y1) * q->w + x1) * 4, (size_t)w * 4);
  q->part[0] = (PgsPart){ q->part[0].x + x1, q->part[0].y + y1, w, h, 0 };
  q->w = w;
  q->h = h;
  return 1;
}
int picdec_picture(const PicDec *d, PgsPicture *out) {
  *out = (PgsPicture){ 0 };
  if (d->kind == PICSUB_PGS)
    return pgs_picture(d->pgs, 0, out);
  int r = d->kind == PICSUB_DVB ? dvb_picture(d, out) : spu_picture(d, out);
  return r == 1 ? cut(out) : r;
}
