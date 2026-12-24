/* sysfont.c : see sysfont.h. Reads a font file's table directory, its 'name' table (the family) and the first 64 bytes
   of its 'OS/2' table (weight and style) with stdio: never the glyphs, so a 100 MB collection costs a few reads. */
#include "ui/sysfont.h"
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define NAME_MAX_BYTES (512u << 10) /* a name table larger than this is not read (they are a few KB) */
#define FILES_MAX 3000 /* files looked into in one scan */
#define CAND_MAX 2048 /* families kept while scanning, before the list is cut to SYSFONT_MAX */
#define OFF_NOOUTLINE 5000

static unsigned be16(const unsigned char *p) {
  return (unsigned)p[0] << 8 | p[1];
}
static uint32_t be32(const unsigned char *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static int rd(FILE *f, uint64_t fsize, uint64_t off, void *buf, size_t n) {
  if (off > fsize || n > fsize - off || off > 0x7fffffffu)
    return 0;
  return fseek(f, (long)off, SEEK_SET) == 0 && fread(buf, 1, n, f) == n;
}

static int has_word(const char *s, const char *w) { /* w in s, any case (strcasestr is not on every C library) */
  size_t n = strlen(w);
  for (; *s; s++)
    if (!strncasecmp(s, w, n))
      return 1;
  return 0;
}

/* ---- the name table ---- */
static int utf16be_to_utf8(const unsigned char *s, size_t n, char *out, size_t cap) {
  size_t k = 0;
  for (size_t i = 0; i + 1 < n; i += 2) {
    uint32_t c = be16(s + i);
    if (c >= 0xd800 && c < 0xdc00 && i + 3 < n && be16(s + i + 2) >= 0xdc00 && be16(s + i + 2) < 0xe000) {
      c = 0x10000 + ((c - 0xd800) << 10) + (be16(s + i + 2) - 0xdc00);
      i += 2;
    } else if (c >= 0xd800 && c < 0xe000)
      continue; /* a lone surrogate */
    if (c < 0x20)
      continue;
    if (k + 5 > cap)
      break;
    if (c < 0x80)
      out[k++] = (char)c;
    else if (c < 0x800) {
      out[k++] = (char)(0xc0 | (c >> 6));
      out[k++] = (char)(0x80 | (c & 63));
    } else if (c < 0x10000) {
      out[k++] = (char)(0xe0 | (c >> 12));
      out[k++] = (char)(0x80 | ((c >> 6) & 63));
      out[k++] = (char)(0x80 | (c & 63));
    } else {
      out[k++] = (char)(0xf0 | (c >> 18));
      out[k++] = (char)(0x80 | ((c >> 12) & 63));
      out[k++] = (char)(0x80 | ((c >> 6) & 63));
      out[k++] = (char)(0x80 | (c & 63));
    }
  }
  out[k] = 0;
  while (k && out[k - 1] == ' ')
    out[--k] = 0;
  return k > 0;
}
/* the best record for nameID id: English on Windows, then another English, then English on the Mac, then Unicode, then
   any other Windows language */
static int name_get(const unsigned char *nt, size_t len, unsigned id, char *out, size_t cap) {
  if (len < 6)
    return 0;
  unsigned count = be16(nt + 2), base = be16(nt + 4);
  int best = 0;
  for (unsigned i = 0; i < count && 6 + 12 * (size_t)(i + 1) <= len; i++) {
    const unsigned char *r = nt + 6 + 12 * (size_t)i;
    unsigned pid = be16(r), lid = be16(r + 4), nid = be16(r + 6), l = be16(r + 8), o = be16(r + 10);
    if (nid != id || (size_t)base + o + l > len || l == 0)
      continue;
    int score = 0;
    if (pid == 3)
      score = lid == 0x409 ? 30 : (lid & 0xff) == 9 ? 25 : 5;
    else if (pid == 0)
      score = 10;
    else if (pid == 1 && lid == 0)
      score = 20;
    if (score <= best)
      continue;
    char tmp[72];
    const unsigned char *s = nt + base + o;
    if (pid == 1) { /* Mac Roman: only the ASCII part is trusted */
      size_t k = 0;
      int ok = 1;
      for (unsigned j = 0; j < l && ok; j++) {
        if (s[j] >= 0x80)
          ok = 0;
        else if (s[j] >= 0x20 && k + 1 < sizeof tmp)
          tmp[k++] = (char)s[j];
      }
      while (k && tmp[k - 1] == ' ')
        k--;
      tmp[k] = 0;
      if (!ok || !k)
        continue;
    } else if (!utf16be_to_utf8(s, l, tmp, sizeof tmp))
      continue;
    snprintf(out, cap, "%s", tmp);
    best = score;
  }
  return best > 0;
}

/* ---- one face ---- */
static int valid_tag(uint32_t t) {
  return t == 0x00010000u || t == 0x4f54544fu /* OTTO */ || t == 0x74727565u /* true */;
}
static int face_read(FILE *f, uint64_t fsize, uint64_t off, SysFace *o) {
  unsigned char h[12], dir[128 * 16];
  if (!rd(f, fsize, off, h, 12) || !valid_tag(be32(h)))
    return 0;
  unsigned nt = be16(h + 4);
  if (nt == 0 || nt > 128 || !rd(f, fsize, off + 12, dir, (size_t)nt * 16))
    return 0;
  uint64_t nameAt = 0, nameLen = 0, os2At = 0, os2Len = 0;
  int outline = 0;
  for (unsigned i = 0; i < nt; i++) {
    const unsigned char *r = dir + 16 * (size_t)i;
    uint32_t tag = be32(r), at = be32(r + 8), len = be32(r + 12);
    if ((uint64_t)at + len > fsize)
      continue; /* a table that runs past the file */
    if (tag == 0x6e616d65u) /* name */
      nameAt = at, nameLen = len;
    else if (tag == 0x4f532f32u) /* OS/2 */
      os2At = at, os2Len = len;
    else if (tag == 0x676c7966u || tag == 0x43464620u || tag == 0x43464632u) /* glyf, 'CFF ', CFF2 */
      outline = 1;
  }
  if (!nameLen || nameLen > NAME_MAX_BYTES)
    return 0;
  unsigned char *nm = malloc((size_t)nameLen);
  if (!nm)
    return 0;
  char fam[72] = "", sub[72] = "";
  int ok = rd(f, fsize, nameAt, nm, (size_t)nameLen);
  if (ok) {
    if (!name_get(nm, (size_t)nameLen, 16, fam, sizeof fam))
      ok = name_get(nm, (size_t)nameLen, 1, fam, sizeof fam);
    if (!name_get(nm, (size_t)nameLen, 17, sub, sizeof sub))
      name_get(nm, (size_t)nameLen, 2, sub, sizeof sub);
  }
  free(nm);
  if (!ok || !fam[0])
    return 0;
  memset(o, 0, sizeof *o);
  snprintf(o->family, sizeof o->family, "%s", fam);
  o->weight = 400;
  o->italic = has_word(sub, "italic") || has_word(sub, "oblique");
  unsigned char os2[64];
  if (os2Len >= 64 && rd(f, fsize, os2At, os2, sizeof os2)) {
    unsigned w = be16(os2 + 4), sel = be16(os2 + 62);
    if (w >= 1 && w <= 1000)
      o->weight = (int)w;
    if ((sel & 1u) || (sel & 0x200u))
      o->italic = 1; /* italic, oblique */
  }
  o->outline = outline;
  return 1;
}
int sysfont_faces(const char *path, SysFace *out, int max) {
  FILE *f = path ? fopen(path, "rb") : NULL;
  if (!f)
    return 0;
  int n = 0;
  uint64_t size = 0;
  if (fseek(f, 0, SEEK_END) == 0) {
    long e = ftell(f);
    size = e > 0 ? (uint64_t)e : 0;
  }
  unsigned char h[12];
  if (size >= 12 && size <= SYSFONT_FILE_MAX && rd(f, size, 0, h, 12)) {
    uint32_t offs[SYSFONT_FACES];
    int nf = 1;
    offs[0] = 0;
    if (be32(h) == 0x74746366u) { /* ttcf */
      uint32_t c = be32(h + 8);
      nf = c > SYSFONT_FACES ? SYSFONT_FACES : (int)c;
      for (int i = 0; i < nf; i++) {
        unsigned char b[4];
        if (!rd(f, size, 12 + 4 * (uint64_t)i, b, 4)) {
          nf = i;
          break;
        }
        offs[i] = be32(b);
      }
    }
    for (int i = 0; i < nf && n < max; i++) {
      SysFace sf;
      if (face_read(f, size, offs[i], &sf)) {
        sf.index = i;
        out[n++] = sf;
      }
    }
  }
  fclose(f);
  return n;
}

/* ---- which family, which face ---- */
int sysfont_skip_family(const char *fam) {
  static const char *const words[] = { "emoji", "symbol", "dingbat", "wingding", "webding", "last resort", "lastresort",
                                       "icons", "glyphicon", "awesome", "codicon", NULL };
  if (!fam || !fam[0] || fam[0] == '.')
    return 1;
  for (int i = 0; words[i]; i++)
    if (has_word(fam, words[i]))
      return 1;
  return 0;
}
static int face_off(const SysFace *f) {
  int d = f->weight - 400;
  return (d < 0 ? -d : d) + (f->italic ? 500 : 0) + (f->outline ? 0 : OFF_NOOUTLINE);
}
int sysfont_regular_face(const SysFace *faces, int n) {
  int best = -1, bo = OFF_NOOUTLINE;
  for (int i = 0; i < n; i++) {
    int o = face_off(&faces[i]);
    if (o < bo) {
      bo = o;
      best = i;
    }
  }
  return best;
}

/* ---- scanning folders ---- */
typedef struct {
  SysFont f;
  int off;
} Cand;
typedef struct {
  Cand *c;
  int n, cap, files;
} Acc;
static void acc_add(Acc *a, const char *family, const char *path, int index, int off) {
  for (int i = 0; i < a->n; i++)
    if (!strcasecmp(a->c[i].f.family, family)) {
      if (off < a->c[i].off || (off == a->c[i].off && strcmp(path, a->c[i].f.path) < 0)) {
        snprintf(a->c[i].f.path, sizeof a->c[i].f.path, "%s", path);
        a->c[i].f.index = index;
        a->c[i].off = off;
      }
      return;
    }
  if (a->n >= CAND_MAX)
    return;
  if (a->n == a->cap) {
    int cap = a->cap ? a->cap * 2 : 128;
    Cand *c = realloc(a->c, (size_t)cap * sizeof *c);
    if (!c)
      return;
    a->c = c;
    a->cap = cap;
  }
  Cand *k = &a->c[a->n++];
  snprintf(k->f.family, sizeof k->f.family, "%s", family);
  snprintf(k->f.path, sizeof k->f.path, "%s", path);
  k->f.index = index;
  k->off = off;
}
static void scan_file(Acc *a, const char *path) {
  SysFace faces[SYSFONT_FACES], grp[SYSFONT_FACES];
  int n = sysfont_faces(path, faces, SYSFONT_FACES);
  char done[SYSFONT_FACES] = { 0 };
  for (int i = 0; i < n; i++) {
    if (done[i])
      continue;
    int g = 0;
    for (int j = i; j < n; j++)
      if (!done[j] && !strcasecmp(faces[j].family, faces[i].family)) {
        done[j] = 1;
        grp[g++] = faces[j];
      }
    int b = sysfont_regular_face(grp, g);
    if (b >= 0 && !sysfont_skip_family(grp[b].family))
      acc_add(a, grp[b].family, path, grp[b].index, face_off(&grp[b]));
  }
}
static void walk(Acc *a, const char *dir, int depth) {
  DIR *d = opendir(dir);
  if (!d)
    return;
  struct dirent *e;
  while ((e = readdir(d)) != NULL && a->files < FILES_MAX) {
    if (e->d_name[0] == '.')
      continue;
    char p[400];
    struct stat st;
    if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p || stat(p, &st))
      continue;
    if (S_ISDIR(st.st_mode)) {
      if (depth < 3)
        walk(a, p, depth + 1);
      continue;
    }
    const char *x = strrchr(e->d_name, '.');
    if (!S_ISREG(st.st_mode) || !x ||
        (strcasecmp(x, ".ttf") && strcasecmp(x, ".otf") && strcasecmp(x, ".ttc") && strcasecmp(x, ".otc")) ||
        st.st_size < 12 || (uint64_t)st.st_size > SYSFONT_FILE_MAX)
      continue;
    a->files++;
    scan_file(a, p);
  }
  closedir(d);
}
static int cand_cmp(const void *x, const void *y) {
  const Cand *a = x, *b = y;
  int c = strcasecmp(a->f.family, b->f.family);
  return c ? c : strcmp(a->f.family, b->f.family);
}
int sysfont_scan(const char *const *dirs, int ndirs, SysFont *out, int max) {
  Acc a = { 0 };
  for (int i = 0; i < ndirs; i++)
    if (dirs[i] && dirs[i][0])
      walk(&a, dirs[i], 0);
  if (a.n > 1)
    qsort(a.c, (size_t)a.n, sizeof *a.c, cand_cmp);
  int n = a.n < max ? a.n : max;
  for (int i = 0; i < n; i++)
    out[i] = a.c[i].f;
  free(a.c);
  return n;
}

/* ---- the device's own folders ---- */
int sysfont_supported(void) {
#ifdef SB_NO_SYSFONTS
  return 0; /* iOS and tvOS: the system's fonts are reached through Core Text only, not as files */
#else
  return 1;
#endif
}
static int platform_dirs(char dirs[][400], int max) {
  int n = 0;
  if (!sysfont_supported())
    return 0;
  const char *env = getenv("SB_SYSFONTDIR"); /* development: one folder instead of the device's */
  if (env && *env) {
    snprintf(dirs[n++], 400, "%s", env);
    return n;
  }
#if defined(_WIN32)
#ifdef SB_FONT_DIR
  snprintf(dirs[n++], 400, "%s", SB_FONT_DIR);
#else
  snprintf(dirs[n++], 400, "C:/Windows/Fonts");
#endif
  const char *la = getenv("LOCALAPPDATA");
  if (la && n < max)
    snprintf(dirs[n++], 400, "%s/Microsoft/Windows/Fonts", la);
#elif defined(__APPLE__)
  const char *home = getenv("HOME");
  snprintf(dirs[n++], 400, "/System/Library/Fonts"); /* (its Supplemental folder comes with it) */
  snprintf(dirs[n++], 400, "/Library/Fonts");
  if (home && n < max)
    snprintf(dirs[n++], 400, "%s/Library/Fonts", home);
#elif defined(__ANDROID__)
  snprintf(dirs[n++], 400, "/system/fonts");
  snprintf(dirs[n++], 400, "/system/product/fonts");
  snprintf(dirs[n++], 400, "/product/fonts");
#else /* Linux, webOS, Tizen */
  const char *home = getenv("HOME");
  snprintf(dirs[n++], 400, "/usr/share/fonts");
  snprintf(dirs[n++], 400, "/usr/local/share/fonts");
  if (home && n + 1 < max) {
    snprintf(dirs[n++], 400, "%s/.fonts", home);
    snprintf(dirs[n++], 400, "%s/.local/share/fonts", home);
  }
#endif
  return n;
}
static SysFont *list;
static int nlist;
const SysFont *sysfont_list(int *n) {
  if (!list && sysfont_supported()) {
    char dirs[6][400];
    const char *dp[6];
    int nd = platform_dirs(dirs, 6);
    for (int i = 0; i < nd; i++)
      dp[i] = dirs[i];
    SysFont *l = malloc(SYSFONT_MAX * sizeof *l);
    if (l) {
      nlist = sysfont_scan(dp, nd, l, SYSFONT_MAX);
      list = l;
    }
  }
  *n = list ? nlist : 0;
  return list;
}
void sysfont_reset(void) {
  free(list);
  list = NULL;
  nlist = 0;
}
int sysfont_resolve(const char *family, const char *path, SysFont *out) {
  if (!family || !family[0] || !sysfont_supported())
    return 0;
  if (path && path[0]) {
    SysFace faces[SYSFONT_FACES], grp[SYSFONT_FACES];
    int n = sysfont_faces(path, faces, SYSFONT_FACES), g = 0;
    for (int i = 0; i < n; i++)
      if (!strcasecmp(faces[i].family, family))
        grp[g++] = faces[i];
    int b = sysfont_regular_face(grp, g);
    if (b >= 0) {
      snprintf(out->family, sizeof out->family, "%s", grp[b].family);
      snprintf(out->path, sizeof out->path, "%s", path);
      out->index = grp[b].index;
      return 1;
    }
  }
  int n;
  const SysFont *l = sysfont_list(&n);
  for (int i = 0; i < n; i++)
    if (!strcasecmp(l[i].family, family)) {
      *out = l[i];
      return 1;
    }
  return 0;
}
