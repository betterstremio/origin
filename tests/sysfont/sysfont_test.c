/* tests/sysfont/sysfont_test.c : the system font list (src/ui/sysfont.c): the family and weight read from a font's
   tables, a collection's face index, what the picker leaves out, one entry per family sorted by name, and the choice
   found again when its file is gone. The fonts are made here: a table directory with a name table, an OS/2 table and a
   stub outline table, nothing more. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "ui/sysfont.h"

static int fails;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                    \
    }                                             \
  } while (0)

static void p16(unsigned char *p, unsigned v) {
  p[0] = (unsigned char)(v >> 8);
  p[1] = (unsigned char)v;
}
static void p32(unsigned char *p, unsigned v) {
  p16(p, v >> 16);
  p16(p + 2, v & 0xffff);
}
typedef struct {
  const char *typo, *legacy; /* nameID 16 and 1 (either may be NULL) */
  const char *sub; /* nameID 2 */
  int weight, italicBit, outline; /* outline: 0 = no glyf/CFF table (a colour-bitmap font) */
} Spec;

/* a name table with Windows (UTF-16BE) records for the given ids, plus an English Mac record for id 1 */
static size_t make_name(unsigned char *t, const Spec *s) {
  struct {
    unsigned id;
    const char *v;
  } r[3] = { { 16, s->typo }, { 1, s->legacy }, { 2, s->sub } };
  unsigned count = 0;
  unsigned char *rec = t + 6, *str;
  size_t so = 0;
  for (int i = 0; i < 3; i++)
    if (r[i].v)
      count++;
  str = t + 6 + 12 * count;
  for (int i = 0; i < 3; i++) {
    if (!r[i].v)
      continue;
    size_t n = strlen(r[i].v);
    p16(rec, 3);
    p16(rec + 2, 1);
    p16(rec + 4, 0x409);
    p16(rec + 6, r[i].id);
    p16(rec + 8, (unsigned)(2 * n));
    p16(rec + 10, (unsigned)so);
    for (size_t k = 0; k < n; k++)
      p16(str + so + 2 * k, (unsigned char)r[i].v[k]);
    so += 2 * n;
    rec += 12;
  }
  p16(t, 0);
  p16(t + 2, count);
  p16(t + 4, 6 + 12 * count);
  return 6 + 12 * count + so;
}
/* one face's tables laid out from `at` in buf (its directory first); returns the end */
static size_t make_face(unsigned char *buf, size_t at, const Spec *s) {
  unsigned char name[512], os2[96];
  size_t nl = make_name(name, s);
  memset(os2, 0, sizeof os2);
  p16(os2 + 4, (unsigned)s->weight);
  p16(os2 + 62, (unsigned)s->italicBit);
  unsigned nt = s->outline ? 3 : 2;
  size_t dir = at, data = at + 12 + 16 * nt;
  p32(buf + dir, 0x00010000u);
  p16(buf + dir + 4, nt);
  unsigned char *r = buf + dir + 12;
  /* name */
  memcpy(r, "name", 4), p32(r + 8, (unsigned)data), p32(r + 12, (unsigned)nl);
  memcpy(buf + data, name, nl);
  data += nl;
  r += 16;
  memcpy(r, "OS/2", 4), p32(r + 8, (unsigned)data), p32(r + 12, 96);
  memcpy(buf + data, os2, 96);
  data += 96;
  r += 16;
  if (s->outline) {
    memcpy(r, "glyf", 4), p32(r + 8, (unsigned)data), p32(r + 12, 16);
    memset(buf + data, 0, 16);
    data += 16;
  }
  return data;
}
static void write_file(const char *dir, const char *name, const unsigned char *b, size_t n) {
  char p[512];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  FILE *f = fopen(p, "wb");
  if (!f) {
    printf("cannot write %s\n", p);
    exit(2);
  }
  fwrite(b, 1, n, f);
  fclose(f);
}
static void make_ttf(const char *dir, const char *file, const Spec *s) {
  static unsigned char buf[4096];
  memset(buf, 0, sizeof buf);
  write_file(dir, file, buf, make_face(buf, 0, s));
}
/* a collection of n faces; face i's tables follow the header and the faces before it */
static void make_ttc(const char *dir, const char *file, const Spec *s, int n) {
  static unsigned char buf[16384];
  memset(buf, 0, sizeof buf);
  memcpy(buf, "ttcf", 4);
  p32(buf + 4, 0x00010000u);
  p32(buf + 8, (unsigned)n);
  size_t at = 12 + 4 * (size_t)n;
  for (int i = 0; i < n; i++) {
    p32(buf + 12 + 4 * i, (unsigned)at);
    at = make_face(buf, at, &s[i]);
  }
  write_file(dir, file, buf, at);
}

static void expect_family(const SysFont *l, int n, int i, const char *fam) {
  if (i >= n || strcmp(l[i].family, fam)) {
    printf("FAIL: entry %d is \"%s\", wanted \"%s\"\n", i, i < n ? l[i].family : "(none)", fam);
    fails++;
  }
}

int main(void) {
  char dir[] = "/tmp/sysfont_test.XXXXXX", sub[600], f[700];
  if (!mkdtemp(dir))
    return 2;
  snprintf(sub, sizeof sub, "%s/truetype", dir);
  mkdir(sub, 0700);

  /* a plain face: the legacy family, weight, no style */
  Spec reg = { NULL, "Test Sans", "Regular", 400, 0, 1 };
  make_ttf(dir, "TestSans-Regular.ttf", &reg);
  SysFace fc[SYSFONT_FACES];
  snprintf(f, sizeof f, "%s/TestSans-Regular.ttf", dir);
  int n = sysfont_faces(f, fc, SYSFONT_FACES);
  CHECK(n == 1);
  CHECK(!strcmp(fc[0].family, "Test Sans") && fc[0].weight == 400 && !fc[0].italic && fc[0].outline);

  /* the typographic family wins over the legacy one ("Test Sans Light" belongs to the family "Test Sans") */
  Spec light = { "Test Sans", "Test Sans Light", "Light", 300, 0, 1 };
  make_ttf(dir, "TestSans-Light.ttf", &light);
  snprintf(f, sizeof f, "%s/TestSans-Light.ttf", dir);
  CHECK(sysfont_faces(f, fc, SYSFONT_FACES) == 1 && !strcmp(fc[0].family, "Test Sans") && fc[0].weight == 300);

  /* bold and italic of the same family: not listed beside the regular one */
  Spec bold = { NULL, "Test Sans", "Bold", 700, 32, 1 }, ital = { NULL, "Test Sans", "Italic", 400, 1, 1 };
  make_ttf(dir, "TestSans-Bold.ttf", &bold);
  make_ttf(dir, "TestSans-Italic.ttf", &ital);
  snprintf(f, sizeof f, "%s/TestSans-Italic.ttf", dir);
  CHECK(sysfont_faces(f, fc, SYSFONT_FACES) == 1 && fc[0].italic);
  CHECK(sysfont_regular_face(fc, 1) == 0);

  /* the italic bit and the weight pick the regular face among several */
  SysFace m[3] = { { "F", 700, 0, 1, 0 }, { "F", 400, 1, 1, 1 }, { "F", 400, 0, 1, 2 } };
  CHECK(sysfont_regular_face(m, 3) == 2);
  SysFace only[2] = { { "F", 700, 0, 1, 0 }, { "F", 300, 0, 1, 1 } };
  CHECK(sysfont_regular_face(only, 2) == 1); /* 300 is 100 from 400, 700 is 300 */
  SysFace bmp[1] = { { "Apple Color Emoji", 400, 0, 0, 0 } };
  CHECK(sysfont_regular_face(bmp, 1) == -1 && sysfont_regular_face(m, 0) == -1);

  /* a collection: each face its own index; the regular one of a family is found by its position, not the first */
  Spec col[4] = { { NULL, "Coll Serif", "Bold", 700, 32, 1 },
                  { NULL, "Coll Serif", "Regular", 400, 0, 1 },
                  { NULL, "Coll Mono", "Regular", 400, 0, 1 },
                  { NULL, "Coll Serif", "Italic", 400, 1, 1 } };
  make_ttc(sub, "Coll.ttc", col, 4);
  snprintf(f, sizeof f, "%s/Coll.ttc", sub);
  n = sysfont_faces(f, fc, SYSFONT_FACES);
  CHECK(n == 4 && fc[1].index == 1 && fc[2].index == 2 && !strcmp(fc[2].family, "Coll Mono"));

  /* faces that must not be offered */
  Spec emoji = { NULL, "Test Color Emoji", "Regular", 400, 0, 1 }, sym = { NULL, "Test Symbols", "Regular", 400, 0, 1 },
       hidden = { NULL, ".Test System", "Regular", 400, 0, 1 }, bm = { NULL, "Test Bitmap", "Regular", 400, 0, 0 };
  make_ttf(dir, "TestEmoji.ttf", &emoji);
  make_ttf(dir, "TestSymbols.otf", &sym);
  make_ttf(dir, "TestHidden.ttf", &hidden);
  make_ttf(dir, "TestBitmap.ttf", &bm);
  Spec zed = { "Zed Display", "Zed Display Black", "Black", 900, 0, 1 },
       alpha = { NULL, "alpha Text", "Regular", 400, 0, 1 };
  make_ttf(sub, "Zed.ttf", &zed);
  make_ttf(sub, "alpha.ttf", &alpha);
  write_file(dir, "readme.txt", (const unsigned char *)"not a font", 10);
  write_file(dir, "Broken.ttf", (const unsigned char *)"\x00\x01\x00\x00\xff\xff\xff\xff\xff\xff\xff\xff", 12);
  write_file(dir, "Empty.ttf", (const unsigned char *)"", 0);
  { /* a table directory that claims more tables than the file holds, and one whose name table runs past the end */
    unsigned char b[64];
    memset(b, 0, sizeof b);
    p32(b, 0x00010000u);
    p16(b + 4, 100);
    write_file(dir, "Short.ttf", b, sizeof b);
    unsigned char c[64];
    memset(c, 0, sizeof c);
    p32(c, 0x00010000u);
    p16(c + 4, 1);
    memcpy(c + 12, "name", 4);
    p32(c + 20, 12 + 16);
    p32(c + 24, 100000);
    write_file(dir, "Past.ttf", c, sizeof c);
  }
  snprintf(f, sizeof f, "%s/Broken.ttf", dir);
  CHECK(sysfont_faces(f, fc, SYSFONT_FACES) == 0);
  snprintf(f, sizeof f, "%s/Short.ttf", dir);
  CHECK(sysfont_faces(f, fc, SYSFONT_FACES) == 0);
  snprintf(f, sizeof f, "%s/Past.ttf", dir);
  CHECK(sysfont_faces(f, fc, SYSFONT_FACES) == 0);
  CHECK(sysfont_faces("/nonexistent/none.ttf", fc, SYSFONT_FACES) == 0);
  CHECK(sysfont_skip_family("Noto Color Emoji") && sysfont_skip_family("Wingdings 2") &&
        sysfont_skip_family("Apple Symbols") && sysfont_skip_family(".SF NS") && sysfont_skip_family("") &&
        !sysfont_skip_family("Helvetica Neue") && !sysfont_skip_family("Onest"));

  /* the scan: one entry per family, sorted by name without regard to case, collections by their regular face */
  const char *dirs[2] = { dir, "/nonexistent" };
  static SysFont list[SYSFONT_MAX];
  n = sysfont_scan(dirs, 2, list, SYSFONT_MAX);
  expect_family(list, n, 0, "alpha Text");
  expect_family(list, n, 1, "Coll Mono");
  expect_family(list, n, 2, "Coll Serif");
  expect_family(list, n, 3, "Test Sans");
  expect_family(list, n, 4, "Zed Display");
  CHECK(n == 5);
  CHECK(list[1].index == 2 && list[2].index == 1 && strstr(list[2].path, "Coll.ttc"));
  CHECK(strstr(list[3].path, "TestSans-Regular.ttf") != NULL && list[3].index == 0);
  CHECK(sysfont_scan(dirs, 2, list, 3) == 3); /* the cap */
  CHECK(sysfont_scan(dirs, 0, list, 3) == 0);

  /* the choice kept as family + file, found again */
  SysFont r;
  snprintf(f, sizeof f, "%s/truetype/Coll.ttc", dir);
  CHECK(sysfont_resolve("Coll Serif", f, &r) && r.index == 1 && !strcmp(r.path, f)); /* the file still holds it */
  CHECK(sysfont_resolve("coll mono", f, &r) && r.index == 2); /* (name case does not matter) */
  setenv("SB_SYSFONTDIR", dir, 1);
  sysfont_reset();
  snprintf(f, sizeof f, "%s/gone/Test.ttf", dir);
  CHECK(sysfont_resolve("Test Sans", f, &r) && strstr(r.path, "TestSans-Regular.ttf")); /* file gone: family stays */
  CHECK(sysfont_resolve("Coll Serif", NULL, &r) && r.index == 1);
  snprintf(f, sizeof f, "%s/TestSans-Regular.ttf", dir);
  CHECK(!sysfont_resolve("Coll Serif", f, &r) || r.index == 1); /* (a file without the family: found elsewhere) */
  CHECK(!sysfont_resolve("No Such Family", f, &r)); /* gone everywhere: the caller falls back to Onest */
  CHECK(!sysfont_resolve("", f, &r) && !sysfont_resolve(NULL, f, &r));
  int nl;
  const SysFont *dl = sysfont_list(&nl);
  CHECK(dl && nl == 5);

  snprintf(f, sizeof f, "rm -rf %s", dir);
  if (system(f))
    printf("(could not remove %s)\n", dir);
  if (fails) {
    printf("%d failed\n", fails);
    return 1;
  }
  return 0;
}
