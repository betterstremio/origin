/* Builds a disc's subtitle segments (PGS) for the tests: any segment, right or wrong on purpose. */
#pragma once
#include <stdlib.h>
#include <string.h>
typedef struct {
  unsigned char b[1 << 20];
  long n;
} Seg;
static inline void p8(Seg *s, int v) {
  s->b[s->n++] = (unsigned char)v;
}
static inline void p16(Seg *s, int v) {
  p8(s, v >> 8);
  p8(s, v);
}
static inline long seg_open(Seg *s, int type) {
  p8(s, type);
  p16(s, 0);
  return s->n;
}
static inline void seg_close(Seg *s, long at) {
  s->b[at - 2] = (unsigned char)((s->n - at) >> 8);
  s->b[at - 1] = (unsigned char)(s->n - at);
}
typedef struct {
  int object, x, y, flags; /* 0x80 cropped, 0x40 forced */
  int cx, cy, cw, ch;
} Place;
enum { NORMAL = 0, BEGIN_HERE = 0x40, EPOCH = 0x80 };
static inline void composition(Seg *s, int w, int h, int state, int paletteOnly, int palette, int n, const Place *p) {
  long at = seg_open(s, 0x16);
  p16(s, w);
  p16(s, h);
  p8(s, 0x10);
  p16(s, 1);
  p8(s, state);
  p8(s, paletteOnly ? 0x80 : 0);
  p8(s, palette);
  p8(s, n);
  for (int i = 0; i < n; i++) {
    p16(s, p[i].object);
    p8(s, i);
    p8(s, p[i].flags);
    p16(s, p[i].x);
    p16(s, p[i].y);
    if (p[i].flags & 0x80) {
      p16(s, p[i].cx);
      p16(s, p[i].cy);
      p16(s, p[i].cw);
      p16(s, p[i].ch);
    }
  }
  seg_close(s, at);
}
static inline void window(Seg *s, int x, int y, int w, int h) {
  long at = seg_open(s, 0x17);
  p8(s, 1);
  p8(s, 0);
  p16(s, x);
  p16(s, y);
  p16(s, w);
  p16(s, h);
  seg_close(s, at);
}
/* n entries of 5: colour, Y, Cr, Cb, alpha */
static inline void colours(Seg *s, int id, int n, const unsigned char (*e)[5]) {
  long at = seg_open(s, 0x14);
  p8(s, id);
  p8(s, 0);
  for (int i = 0; i < n; i++)
    for (int k = 0; k < 5; k++)
      p8(s, e[i][k]);
  seg_close(s, at);
}
/* w*h colours as run lengths, in every form the format has */
static inline long runs(const unsigned char *px, int w, int h, unsigned char *o) {
  long n = 0;
  for (int y = 0; y < h; y++, px += w) {
    for (int x = 0; x < w;) {
      int c = px[x], l = 1;
      while (x + l < w && px[x + l] == c && l < 16383)
        l++;
      x += l;
      if (c && l < 3)
        while (l--)
          o[n++] = (unsigned char)c;
      else {
        o[n++] = 0;
        int f = c ? 0x80 : 0;
        if (l < 64)
          o[n++] = (unsigned char)(f | l);
        else {
          o[n++] = (unsigned char)(f | 0x40 | l >> 8);
          o[n++] = (unsigned char)l;
        }
        if (c)
          o[n++] = (unsigned char)c;
      }
    }
    o[n++] = 0;
    o[n++] = 0;
  }
  return n;
}
/* an object in fragments of at most `piece` bytes of its data */
static inline void object(Seg *s, int id, const unsigned char *px, int w, int h, long piece) {
  unsigned char *d = malloc((size_t)w * h * 3 + h * 2 + 16);
  long n = runs(px, w, h, d);
  for (long o = 0; o < n || !o; o += piece) {
    long k = n - o < piece ? n - o : piece, at = seg_open(s, 0x15);
    p16(s, id);
    p8(s, 0);
    p8(s, (o ? 0 : 0x80) | (o + k >= n ? 0x40 : 0));
    if (!o) {
      p8(s, (int)((n + 4) >> 16));
      p16(s, (int)((n + 4) & 0xffff));
      p16(s, w);
      p16(s, h);
    }
    memcpy(s->b + s->n, d + o, (size_t)k);
    s->n += k;
    seg_close(s, at);
  }
  free(d);
}
static inline void end(Seg *s) {
  seg_close(s, seg_open(s, 0x80));
}
