#include "core/pgs.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MAX_OBJECTS 64 /* an epoch's, as the format has it */
#define MAX_PALETTES 8
#define MAX_KEPT (4L * 1024 * 1024) /* bytes of coded pictures kept for an epoch (the format's own limit) */
#define MAX_W 4096
#define MAX_H 2304
enum { SEG_PALETTE = 0x14, SEG_OBJECT = 0x15, SEG_COMPOSITION = 0x16, SEG_WINDOWS = 0x17, SEG_END = 0x80 };

typedef struct {
  int id, w, h;
  int whole; /* its last fragment came */
  unsigned char *b;
  long n, want;
} Object;
typedef struct {
  int id;
  unsigned char e[256][4]; /* Y, Cr, Cb, alpha; one never set is see-through */
} Palette;
typedef struct {
  int object, x, y, forced, cropped;
  int cx, cy, cw, ch;
} Placed;
struct PgsDec {
  int fw, fh; /* 0: no composition yet */
  int palette;
  int n;
  Placed show[PGS_PARTS];
  Object ob[MAX_OBJECTS];
  int nob;
  int open; /* the object whose fragments are coming, -1 none */
  long kept;
  Palette pal[MAX_PALETTES];
  int npal;
};

static int u16(const unsigned char *b) {
  return b[0] << 8 | b[1];
}
PgsDec *pgs_new(void) {
  PgsDec *d = calloc(1, sizeof *d);
  if (d)
    d->open = -1;
  return d;
}
static void epoch_start(PgsDec *d) {
  for (int i = 0; i < d->nob; i++)
    free(d->ob[i].b);
  d->nob = d->npal = d->n = 0;
  d->kept = 0;
  d->open = -1;
}
void pgs_reset(PgsDec *d) {
  epoch_start(d);
  d->fw = d->fh = 0;
}
void pgs_free(PgsDec *d) {
  if (!d)
    return;
  epoch_start(d);
  free(d);
}

/* ---- segments ---- */
static void composition(PgsDec *d, const unsigned char *b, long n) {
  if (n < 11)
    return;
  if (b[7] >> 6) /* an epoch's start, or a set to begin at: it brings all it needs */
    epoch_start(d);
  d->open = -1;
  d->fw = u16(b);
  d->fh = u16(b + 2);
  d->palette = b[9];
  d->n = 0;
  int count = b[10];
  long o = 11;
  while (count-- > 0 && d->n < PGS_PARTS && n - o >= 8) {
    Placed p = { .object = u16(b + o), .x = u16(b + o + 4), .y = u16(b + o + 6) };
    int flags = b[o + 3];
    o += 8;
    p.forced = (flags & 0x40) != 0;
    if (flags & 0x80) {
      if (n - o < 8)
        break;
      p.cropped = 1;
      p.cx = u16(b + o);
      p.cy = u16(b + o + 2);
      p.cw = u16(b + o + 4);
      p.ch = u16(b + o + 6);
      o += 8;
    }
    d->show[d->n++] = p;
  }
}
static void palette(PgsDec *d, const unsigned char *b, long n) {
  if (n < 2)
    return;
  int i = 0;
  while (i < d->npal && d->pal[i].id != b[0])
    i++;
  if (i == MAX_PALETTES)
    return;
  if (i == d->npal) {
    memset(&d->pal[i], 0, sizeof d->pal[i]);
    d->pal[i].id = b[0];
    d->npal++;
  }
  for (long o = 2; n - o >= 5; o += 5)
    memcpy(d->pal[i].e[b[o]], b + o + 1, 4);
}
static void object(PgsDec *d, const unsigned char *b, long n) {
  if (n < 4)
    return;
  int id = u16(b), first = b[3] & 0x80, last = b[3] & 0x40;
  b += 4;
  n -= 4;
  if (first) {
    d->open = -1;
    if (n < 7)
      return;
    long want = ((long)b[0] << 16 | b[1] << 8 | b[2]) - 4; /* (its size counts the width and the height) */
    int w = u16(b + 3), h = u16(b + 5), i = 0;
    b += 7;
    n -= 7;
    while (i < d->nob && d->ob[i].id != id)
      i++;
    if (want <= 0 || !w || !h || w > MAX_W || h > MAX_H || i == MAX_OBJECTS)
      return;
    if (i == d->nob) {
      d->ob[i] = (Object){ 0 };
      d->nob++;
    }
    Object *q = &d->ob[i];
    d->kept -= q->n;
    free(q->b);
    *q = (Object){ .id = id, .w = w, .h = h, .want = want };
    d->open = i;
  } else if (d->open < 0 || d->ob[d->open].id != id)
    return; /* (the rest of one that was not taken) */
  Object *q = &d->ob[d->open];
  if (n > q->want - q->n)
    n = q->want - q->n;
  if (n > MAX_KEPT - d->kept) {
    d->open = -1;
    return;
  }
  if (n > 0) {
    unsigned char *g = realloc(q->b, (size_t)(q->n + n));
    if (!g) {
      d->open = -1;
      return;
    }
    q->b = g;
    memcpy(q->b + q->n, b, (size_t)n);
    q->n += n;
    d->kept += n;
  }
  if (last || q->n >= q->want) {
    q->whole = 1;
    d->open = -1;
  }
}
void pgs_feed(PgsDec *d, const unsigned char *b, long n) {
  for (long o = 0; n - o >= 3;) {
    long len = u16(b + o + 1);
    if (len > n - o - 3)
      return;
    const unsigned char *body = b + o + 3;
    if (b[o] == SEG_COMPOSITION)
      composition(d, body, len);
    else if (b[o] == SEG_PALETTE)
      palette(d, body, len);
    else if (b[o] == SEG_OBJECT)
      object(d, body, len);
    /* (SEG_WINDOWS says which parts of the screen a player clears: here every set is drawn anew. SEG_END ends the set)
     */
    o += 3 + len;
  }
}

/* ---- the picture ---- */
typedef struct {
  const Object *ob;
  long o;
  int x, y;
} Runs;
/* the next run of one colour: *x, r->y its place, *len, *c. 0 at the end. A line longer than the picture is cut, one
   that ends early leaves its rest see-through */
static int run(Runs *r, int *x, int *len, int *c) {
  const Object *q = r->ob;
  while (r->o < q->n && r->y < q->h) {
    int l = 1, col = q->b[r->o++];
    if (!col) {
      if (r->o >= q->n)
        return 0;
      int f = q->b[r->o++];
      if (!f) {
        r->x = 0;
        r->y++;
        continue;
      }
      l = f & 0x3f;
      if (q->n - r->o < !!(f & 0x40) + !!(f & 0x80))
        return 0;
      if (f & 0x40)
        l = l << 8 | q->b[r->o++];
      if (f & 0x80)
        col = q->b[r->o++];
    }
    if (l > q->w - r->x)
      l = q->w - r->x;
    if (l <= 0)
      continue;
    *x = r->x;
    *len = l;
    *c = col;
    r->x += l;
    return 1;
  }
  return 0;
}
static unsigned char clamp8(int v) {
  return v < 0 ? 0 : v > 255 ? 255 : (unsigned char)v;
}
/* the palette as RGBA: the video's own range (16 to 235), in HD's colours (BT.709), or SD's (BT.601) */
static void colours(const Palette *p, int hd, unsigned char out[256][4]) {
  static const int K[2][4] = { { 1634, 401, 833, 2066 }, { 1836, 218, 546, 2163 } }; /* x 1024 */
  const int *k = K[hd];
  for (int i = 0; i < 256; i++) {
    int y = (p->e[i][0] - 16) * 1192 + 512, cr = p->e[i][1] - 128, cb = p->e[i][2] - 128;
    out[i][0] = clamp8((y + k[0] * cr) / 1024);
    out[i][1] = clamp8((y - k[1] * cb - k[2] * cr) / 1024);
    out[i][2] = clamp8((y + k[3] * cb) / 1024);
    out[i][3] = p->e[i][3];
  }
}
typedef struct {
  const Object *ob;
  int x0, y0, x1, y1; /* the part of the object that shows */
  int dx, dy; /* from there to the frame */
} View;
/* cuts v to the pixels that are not see-through; 0 when there are none */
static int tighten(View *v, unsigned char pal[256][4]) {
  int x0 = v->x1, y0 = v->y1, x1 = v->x0, y1 = v->y0, x, len, c;
  Runs r = { v->ob, 0, 0, 0 };
  while (run(&r, &x, &len, &c)) {
    if (!pal[c][3] || r.y < v->y0 || r.y >= v->y1)
      continue;
    int a = x > v->x0 ? x : v->x0, z = x + len < v->x1 ? x + len : v->x1;
    if (a >= z)
      continue;
    x0 = a < x0 ? a : x0;
    x1 = z > x1 ? z : x1;
    y0 = r.y < y0 ? r.y : y0;
    y1 = r.y + 1 > y1 ? r.y + 1 : y1;
  }
  v->x0 = x0;
  v->y0 = y0;
  v->x1 = x1;
  v->y1 = y1;
  return x1 > x0 && y1 > y0;
}
static void paint(const View *v, unsigned char pal[256][4], unsigned char *to, int stride) {
  int x, len, c;
  Runs r = { v->ob, 0, 0, 0 };
  while (run(&r, &x, &len, &c)) {
    if (!pal[c][3] || r.y < v->y0 || r.y >= v->y1)
      continue;
    int a = x > v->x0 ? x : v->x0, z = x + len < v->x1 ? x + len : v->x1;
    unsigned char *p = to + ((size_t)(r.y - v->y0) * (size_t)stride + (size_t)(a - v->x0)) * 4;
    for (; a < z; a++, p += 4)
      memcpy(p, pal[c], 4);
  }
}
int pgs_picture(const PgsDec *d, int forcedOnly, PgsPicture *out) {
  memset(out, 0, sizeof *out);
  out->fw = d->fw;
  out->fh = d->fh;
  const Palette *p = NULL;
  for (int i = 0; i < d->npal; i++)
    if (d->pal[i].id == d->palette)
      p = &d->pal[i];
  if (!p || !d->n || d->fw < 1 || d->fh < 1 || d->fw > MAX_W || d->fh > MAX_H)
    return 0;
  unsigned char pal[256][4];
  colours(p, d->fh > 576, pal);
  View v[PGS_PARTS];
  for (int i = 0; i < d->n; i++) {
    const Placed *s = &d->show[i];
    const Object *q = NULL;
    for (int k = 0; k < d->nob; k++)
      if (d->ob[k].id == s->object && d->ob[k].whole)
        q = &d->ob[k];
    if (!q || (forcedOnly && !s->forced))
      continue;
    View *w = &v[out->n];
    *w = (View){ q, 0, 0, q->w, q->h, s->x, s->y };
    if (s->cropped) {
      w->x0 = s->cx;
      w->y0 = s->cy;
      w->x1 = s->cx + s->cw < q->w ? s->cx + s->cw : q->w;
      w->y1 = s->cy + s->ch < q->h ? s->cy + s->ch : q->h;
      w->dx -= s->cx;
      w->dy -= s->cy;
    }
    if (w->x1 + w->dx > d->fw)
      w->x1 = d->fw - w->dx;
    if (w->y1 + w->dy > d->fh)
      w->y1 = d->fh - w->dy;
    if (w->x1 <= w->x0 || w->y1 <= w->y0 || !tighten(w, pal))
      continue;
    int pw = w->x1 - w->x0, ph = w->y1 - w->y0, row = out->n ? out->h + 1 : 0, wide = pw > out->w ? pw : out->w;
    if ((long)wide * (row + ph) > PGS_MAX_PIXELS)
      continue; /* (never a disc's: its windows do not overlap, so two objects are at most the frame) */
    out->part[out->n++] = (PgsPart){ w->x0 + w->dx, w->y0 + w->dy, pw, ph, row };
    out->w = wide;
    out->h = row + ph;
  }
  if (!out->n)
    return 0;
  out->rgba = calloc((size_t)out->w * (size_t)out->h, 4);
  if (!out->rgba) {
    out->n = 0;
    return -1;
  }
  for (int i = 0; i < out->n; i++)
    paint(&v[i], pal, out->rgba + (size_t)out->part[i].row * (size_t)out->w * 4, out->w);
  return 1;
}
