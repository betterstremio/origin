/* A short mutation fuzz of the font file reader behind the system font list (ui/sysfont.c): a TTF and a collection with
   name and OS/2 tables, with bytes changed, cut and inserted and offsets, lengths and counts set to edge values, written
   to a file and read back face by face and by a folder scan, must give some faces or none, each family a NUL-ended
   name, never overrun a buffer (run under AddressSanitizer and UBSan by tests/fuzz/run.sh when SB_ASAN is set).
   Deterministic: the same seed, the same files. */
#include "ui/sysfont.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static unsigned long long rs = 1;
static unsigned rnd(void) {
  rs = rs * 6364136223846793005ULL + 1442695040888963407ULL;
  return (unsigned)(rs >> 33);
}
static void p16(unsigned char *p, unsigned v) {
  p[0] = (unsigned char)(v >> 8);
  p[1] = (unsigned char)v;
}
static void p32(unsigned char *p, unsigned v) {
  p16(p, v >> 16);
  p16(p + 2, v & 0xffff);
}
/* one face at `at`: a table directory of name, OS/2 and glyf; the name table has a Windows, a Unicode and a Mac record
   for each of the family ids, one of them with a surrogate pair */
static size_t face(unsigned char *b, size_t at, const char *fam) {
  unsigned char name[600];
  size_t n = strlen(fam), so = 0;
  const unsigned ids[4] = { 1, 2, 16, 17 }, pids[3] = { 3, 0, 1 };
  unsigned count = 12;
  unsigned char *rec = name + 6, *str = name + 6 + 12 * count;
  for (int i = 0; i < 4; i++)
    for (int k = 0; k < 3; k++) {
      int mac = pids[k] == 1;
      p16(rec, pids[k]);
      p16(rec + 2, mac ? 0 : 1);
      p16(rec + 4, mac ? 0 : 0x409);
      p16(rec + 6, ids[i]);
      p16(rec + 10, (unsigned)so);
      if (mac) {
        memcpy(str + so, fam, n);
        p16(rec + 8, (unsigned)n);
        so += n;
      } else {
        for (size_t c = 0; c < n; c++)
          p16(str + so + 2 * c, (unsigned char)fam[c]);
        p16(str + so + 2 * n, 0xd83d), p16(str + so + 2 * n + 2, 0xde00);
        p16(rec + 8, (unsigned)(2 * n + 4));
        so += 2 * n + 4;
      }
      rec += 12;
    }
  p16(name, 0);
  p16(name + 2, count);
  p16(name + 4, 6 + 12 * count);
  size_t nl = 6 + 12 * count + so, data = at + 12 + 16 * 3;
  p32(b + at, 0x00010000u);
  p16(b + at + 4, 3);
  unsigned char *r = b + at + 12;
  memcpy(r, "name", 4), p32(r + 8, (unsigned)data), p32(r + 12, (unsigned)nl);
  memcpy(b + data, name, nl);
  data += nl;
  memcpy(r + 16, "OS/2", 4), p32(r + 24, (unsigned)data), p32(r + 28, 96);
  memset(b + data, 0, 96);
  p16(b + data + 4, 400);
  data += 96;
  memcpy(r + 32, "glyf", 4), p32(r + 40, (unsigned)data), p32(r + 44, 16);
  memset(b + data, 0, 16);
  return data + 16;
}
static size_t seed(unsigned char *b, int ttc) {
  if (!ttc)
    return face(b, 0, "Fuzz Sans");
  memcpy(b, "ttcf", 4);
  p32(b + 4, 0x00010000u);
  p32(b + 8, 3);
  size_t at = 24;
  const char *fams[3] = { "Fuzz Serif", "Fuzz Mono", "Fuzz Serif" };
  for (int i = 0; i < 3; i++) {
    p32(b + 12 + 4 * i, (unsigned)at);
    at = face(b, at, fams[i]);
  }
  return at;
}
static const unsigned edge[] = { 0, 1, 6, 11, 12, 64, 0x7f, 0x80, 0xff, 0xffff, 0x10000, 0x7fffffffu, 0x80000000u,
                                 0xfffffff0u, 0xffffffffu };
int main(int argc, char **argv) {
  long it = argc > 1 ? atol(argv[1]) : 2000;
  rs = argc > 2 ? (unsigned long long)atol(argv[2]) : 1;
  char dir[] = "/tmp/sysfont_fuzz.XXXXXX", path[600];
  if (!mkdtemp(dir))
    return 2;
  snprintf(path, sizeof path, "%s/f.ttc", dir);
  size_t cap = 16384;
  unsigned char *b = malloc(cap);
  static SysFont list[8];
  for (long i = 0; i < it; i++) {
    memset(b, 0, cap);
    size_t n = seed(b, rnd() % 2);
    int k = 1 + rnd() % 8;
    while (k--) {
      unsigned r = rnd() % 5, at = n ? rnd() % (unsigned)n : 0;
      if (r == 0) /* a byte */
        b[at] = (unsigned char)rnd();
      else if (r == 1 && at + 4 <= n) /* an offset, a length or a count at an edge */
        p32(b + at, edge[rnd() % (sizeof edge / sizeof *edge)]);
      else if (r == 2 && at + 2 <= n)
        p16(b + at, edge[rnd() % (sizeof edge / sizeof *edge)]);
      else if (r == 3) /* cut */
        n = at;
      else if (n + 64 <= cap) { /* bytes inserted */
        memmove(b + at + 64, b + at, n - at);
        for (int j = 0; j < 64; j++)
          b[at + j] = (unsigned char)rnd();
        n += 64;
      }
    }
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(b, 1, n, f) != n || fclose(f)) {
      fprintf(stderr, "sysfont fuzz: cannot write %s\n", path);
      return 2;
    }
    SysFace fc[SYSFONT_FACES];
    int nf = sysfont_faces(path, fc, rnd() % 2 ? SYSFONT_FACES : 1 + (int)(rnd() % 3));
    for (int j = 0; j < nf; j++)
      if (!memchr(fc[j].family, 0, sizeof fc[j].family) || fc[j].index < 0 || fc[j].index >= SYSFONT_FACES) {
        fprintf(stderr, "sysfont fuzz: an unsound face at %ld\n", i);
        return 1;
      }
    sysfont_regular_face(fc, nf);
    const char *dirs[1] = { dir };
    int nl = sysfont_scan(dirs, 1, list, 8);
    for (int j = 0; j < nl; j++)
      if (!memchr(list[j].family, 0, sizeof list[j].family) || sysfont_skip_family(list[j].family)) {
        fprintf(stderr, "sysfont fuzz: an unsound entry at %ld\n", i);
        return 1;
      }
  }
  unlink(path);
  rmdir(dir);
  free(b);
  puts("done");
  return 0;
}
