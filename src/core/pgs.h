/* A Blu-ray disc's subtitles (PGS, "presentation graphics"): pictures, run-length coded with a palette. A display set
   is a row of segments, each a type (1 byte), a length (2) and its body: the composition (what shows, and where), the
   windows, palettes, objects (the pictures, one of them in several segments when it is long) and an end. A set that
   starts an epoch stands on its own; the others change what the epoch has: they may use its pictures again, move them
   or only recolour them (a fade). A set without objects clears the screen.

   This reads such sets from memory and makes one RGBA picture of what shows, cut to what is not see-through. The bytes
   come from a file anybody could have made: every length is checked, and what is kept has a limit. No thread, no
   drawing, no files (tests/pgs). */
#ifndef SB_PGS_H
#define SB_PGS_H
#define PGS_PARTS 2 /* as many objects as the format shows at once */
#define PGS_MAX_PIXELS (1920L * 1088) /* the largest picture made (8 MB) */
typedef struct {
  int x, y, w, h; /* its place in the subtitles' own frame */
  int row; /* where it begins in the picture */
} PgsPart;
typedef struct {
  int fw, fh; /* the frame the places are in, most often 1920x1080 whatever the film's size */
  int n;
  PgsPart part[PGS_PARTS];
  int w, h; /* the picture: the parts one under the other, a see-through row between them */
  unsigned char *rgba; /* w * h * 4, alpha not multiplied in; malloc'd, NULL when nothing shows */
} PgsPicture;
typedef struct PgsDec PgsDec;
PgsDec *pgs_new(void); /* NULL: no memory */
void pgs_free(PgsDec *d);
void pgs_reset(PgsDec *d); /* as new */
void pgs_feed(PgsDec *d, const unsigned char *b,
              long n); /* a block's segments, in the file's order; a broken one ends it */
/* what shows after the sets fed so far. forcedOnly: only the objects marked as forced (they show with subtitles off).
   1: a picture (free out->rgba), 0: nothing shows, -1: no memory for it */
int pgs_picture(const PgsDec *d, int forcedOnly, PgsPicture *out);

/* what a block is, without decoding it: 1 its composition stands on its own (an epoch's start, or a place made to begin
   at), 0 it needs the sets before it, -1 it has no composition. *objects: how many it shows */
static inline int pgs_peek(const unsigned char *b, long n, int *objects) {
  *objects = 0;
  for (long o = 0; n - o >= 3;) {
    long len = b[o + 1] << 8 | b[o + 2];
    if (len > n - o - 3)
      break;
    if (b[o] == 0x16 && len >= 11) {
      *objects = b[o + 13];
      return b[o + 10] >> 6 ? 1 : 0;
    }
    o += 3 + len;
  }
  return -1;
}
/* where the subtitles' frame lies on the screen, for a film shown in the rectangle x, y, w, h: a frame as wide or as
   high as the picture lies over its middle, so the lines of a film cut to 1920x800 keep their size and may stand in the
   black under it. A frame of a DVD's size has pixels that are not square and is as large as the picture; one much wider
   than 16:9 had its black bars cut off, and the frame is 16:9 around it */
static inline void pgs_place(int fw, int fh, float *x, float *y, float *w, float *h) {
  if (fw <= 0 || fh <= 0)
    return;
  if (fh <= 576) {
    if (*w > *h * 1.9f) {
      float full = *w * 9 / 16;
      *y -= (full - *h) / 2;
      *h = full;
    }
    return;
  }
  float kx = *w / fw, ky = *h / fh, k = kx > ky ? kx : ky;
  *x += (*w - fw * k) / 2;
  *y += (*h - fh * k) / 2;
  *w = fw * k;
  *h = fh * k;
}
#endif
