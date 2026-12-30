/* A DVD's picture and television's (DVB), put together byte by byte for the tests of core/picsub.h */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char u8;
typedef struct {
  u8 *b;
  long n, cap;
} Buf;
static inline void add(Buf *o, const void *b, long n) {
  if (o->n + n > o->cap) {
    o->cap = (o->n + n) * 2 + 1024;
    o->b = realloc(o->b, (size_t)o->cap);
  }
  if (n)
    memcpy(o->b + o->n, b, (size_t)n);
  o->n += n;
}
static inline void num(Buf *o, unsigned long long v, int bytes) {
  for (int i = bytes - 1; i >= 0; i--) {
    u8 c = i < 8 ? (u8)(v >> (8 * i)) : 0;
    add(o, &c, 1);
  }
}
#define BYTES(o, ...) add(o, (const u8[]){ __VA_ARGS__ }, (long)sizeof((const u8[]){ __VA_ARGS__ }))

/* ---- television's pictures: a region of 8x2 in 4 bits, one letter's worth of colour ---- */
static inline void segment(Buf *o, int type, int page, const Buf *b) {
  BYTES(o, 0x0f, (u8)type, 0, (u8)page);
  num(o, (unsigned long long)b->n, 2);
  add(o, b->b, b->n);
}
static inline void dvb_shows(Buf *o, int page,
                             int hold) { /* a block: 8x2 at 100, 400, the left half in colour 1 (red) */
  Buf p = { 0 }, r = { 0 }, c = { 0 }, x = { 0 };
  BYTES(o, 0x20, 0);
  BYTES(&p, (u8)hold, 0x08, 0, 0, 0, 100, 400 >> 8, 400 & 255);
  segment(o, 0x10, page, &p);
  BYTES(&r, 0, 0x08, 0, 8, 0, 2, 2 << 2, 5, 0, 0, 0, 7, 0, 0, 0, 0);
  segment(o, 0x11, page, &r);
  BYTES(&c, 5, 0, 1, 0x41, 81, 240, 90, 0); /* Y Cr Cb: red */
  segment(o, 0x12, page, &c);
  BYTES(&x, 0, 7, 0, 0, 5, 0, 0, 0x11, 0x11, 0x11, 0, 0xf0);
  segment(o, 0x13, page, &x);
  segment(o, 0x80, page, &(Buf){ 0 });
  free(p.b), free(r.b), free(c.b), free(x.b);
}
static inline void dvb_clears(Buf *o, int page) {
  Buf p = { 0 };
  BYTES(o, 0x20, 0);
  BYTES(&p, 10, 0);
  segment(o, 0x10, page, &p);
  segment(o, 0x80, page, &(Buf){ 0 });
  free(p.b);
}

/* ---- a DVD's picture: 8x2 at 40, 50, colour 3 over the first four of each row; gone after `end` hundredths ---- */
static inline void spu(Buf *o, int hundredths) {
  Buf d = { 0 };
  BYTES(&d, 0, 0, 0, 0); /* its size and where the commands are: below */
  BYTES(&d, 0x13, 0x00, 0x00, 0x13, 0x00, 0x00); /* four of colour 3, the rest of the row; twice */
  int cmd = (int)d.n, stop = cmd + 4 + 1 + 3 + 3 + 7 + 5 + 1;
  num(&d, 0, 2);
  num(&d, (unsigned)stop, 2);
  BYTES(&d, 1, 3, 0x32, 0x10, 4, 0xff, 0xf0, 5, 40 >> 4, (40 & 15) << 4 | 47 >> 8, 47, 50 >> 4,
        (50 & 15) << 4 | 51 >> 8, 51);
  BYTES(&d, 6, 0, 4, 0, 7, 0xff);
  num(&d, (unsigned)(hundredths * 900 / 1024), 2);
  num(&d, (unsigned)stop, 2);
  BYTES(&d, 2, 0xff);
  d.b[0] = (u8)(d.n >> 8), d.b[1] = (u8)d.n, d.b[2] = (u8)(cmd >> 8), d.b[3] = (u8)cmd;
  add(o, d.b, d.n);
  free(d.b);
}
