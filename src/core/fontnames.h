/* Which fonts of a film its subtitles ask for. libass picks a font by its names alone, and a font says them in a small
   table: they are read first, and only a font that is asked for is loaded whole. In a header of its own for
   tests/fontnames. */
#pragma once
#include <stdlib.h>
#include <string.h>

/* the font file's bytes [at, at + n), good until the next call; NULL when they cannot be had */
typedef const unsigned char *(*FontBytes)(void *ud, long at, long n);

#define FONT_FACES 32 /* of a collection */
#define FONT_TABLES 128
#define FONT_NAMES_MAX (256 << 10)
#define FONT_RECORDS 4096
#define FONT_LIST_MAX (16 << 10) /* (a film can be made to break this: real fonts have 2 KB of names at most) */

static inline unsigned long fn_be(const unsigned char *b, int n) {
  unsigned long v = 0;
  for (int i = 0; i < n; i++)
    v = v << 8 | b[i];
  return v;
}
static inline char fn_low(unsigned c) {
  return (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
}
/* whether `name` (n bytes, in small letters) is one of the lines of `list` */
static inline int font_listed(const char *list, const char *name, size_t n) {
  for (const char *l = list; l && *l;) {
    size_t k = strcspn(l, "\n");
    if (k == n && !memcmp(l, name, n))
      return 1;
    l += k + (l[k] == '\n');
  }
  return 0;
}
/* adds a line to a list (malloc'd, NULL when empty) unless it is there or the list is full; 1 added */
static inline int font_list_add(char **list, const char *name, size_t n) {
  size_t have = *list ? strlen(*list) : 0;
  if (!n || have + n + 2 > FONT_LIST_MAX || memchr(name, '\n', n) || font_listed(*list, name, n))
    return 0;
  char *l = realloc(*list, have + n + 2);
  if (!l)
    return 0;
  memcpy(l + have, name, n);
  l[have + n] = '\n';
  l[have + n + 1] = 0;
  *list = l;
  return 1;
}
/* a name as the file has it: UTF-16 (the Windows and Unicode ones), or a byte a letter */
static inline void fn_name(char **list, const unsigned char *b, long n, int wide) {
  char o[1024];
  size_t k = 0;
  for (long i = 0; i + wide < n && k + 4 < sizeof o; i += 1 + wide) {
    unsigned u = wide ? (unsigned)fn_be(b + i, 2) : b[i] < 0x80 ? b[i] : '?';
    if (u >= 0xd800 && u < 0xdc00 && i + 3 < n) {
      unsigned lo = (unsigned)fn_be(b + i + 2, 2);
      if (lo >= 0xdc00 && lo < 0xe000) {
        u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
        i += 2;
      }
    }
    if (u < 0x80)
      o[k++] = fn_low(u);
    else if (u < 0x800) {
      o[k++] = (char)(0xc0 | u >> 6);
      o[k++] = (char)(0x80 | (u & 63));
    } else if (u < 0x10000) {
      o[k++] = (char)(0xe0 | u >> 12);
      o[k++] = (char)(0x80 | (u >> 6 & 63));
      o[k++] = (char)(0x80 | (u & 63));
    } else {
      o[k++] = (char)(0xf0 | u >> 18);
      o[k++] = (char)(0x80 | (u >> 12 & 63));
      o[k++] = (char)(0x80 | (u >> 6 & 63));
      o[k++] = (char)(0x80 | (u & 63));
    }
  }
  font_list_add(list, o, k);
}
/* every name a font of `len` bytes goes by (the family's, its own whole one, the PostScript one), in small letters, a
   line each: malloc'd, empty when it has none. NULL when they cannot be told (another kind of file, a read that
   failed) */
static inline char *font_names(FontBytes get, void *ud, long len) {
  const unsigned char *b = len >= 12 ? get(ud, 0, 12) : NULL;
  unsigned long face[FONT_FACES] = { 0 };
  int faces = 1;
  if (!b)
    return NULL;
  if (!memcmp(b, "ttcf", 4)) {
    unsigned long n = fn_be(b + 8, 4);
    faces = n < FONT_FACES ? (int)n : FONT_FACES;
    if (!faces || !(b = get(ud, 12, 4L * faces)))
      return NULL;
    for (int i = 0; i < faces; i++)
      face[i] = fn_be(b + 4 * i, 4);
  } else if (memcmp(b, "\0\1\0\0", 4) && memcmp(b, "OTTO", 4) && memcmp(b, "true", 4))
    return NULL;
  char *list = NULL;
  for (int f = 0; f < faces; f++) {
    unsigned long at = 0, n = 0;
    if (face[f] > (unsigned long)len || !(b = get(ud, (long)face[f], 12)))
      goto unknown;
    int tables = (int)fn_be(b + 4, 2);
    if (tables > FONT_TABLES)
      tables = FONT_TABLES;
    if (!(b = get(ud, (long)face[f] + 12, 16L * tables)))
      goto unknown;
    for (int i = 0; i < tables; i++)
      if (!memcmp(b + 16 * i, "name", 4)) {
        at = fn_be(b + 16 * i + 8, 4);
        n = fn_be(b + 16 * i + 12, 4);
      }
    if (n > FONT_NAMES_MAX)
      n = FONT_NAMES_MAX;
    if (n < 6)
      continue;
    if (at > (unsigned long)len || !(b = get(ud, (long)at, (long)n)))
      goto unknown;
    unsigned long count = fn_be(b + 2, 2), text = fn_be(b + 4, 2);
    for (unsigned long i = 0; i < count && i < FONT_RECORDS && 6 + 12 * (i + 1) <= n; i++) {
      const unsigned char *r = b + 6 + 12 * i;
      unsigned long kind = fn_be(r, 2), id = fn_be(r + 6, 2), size = fn_be(r + 8, 2), from = text + fn_be(r + 10, 2);
      /* 1 the family, 4 the whole name, 6 PostScript's; 16 and 21 stand in for a family that is missing */
      if ((id == 1 || id == 4 || id == 6 || id == 16 || id == 21) && from + size <= n)
        fn_name(&list, b + from, (long)size, kind != 1);
    }
  }
  return list ? list : calloc(1, 1);
unknown:
  free(list);
  return NULL;
}
/* the font a style or a line names, as font_names has them: without the spaces around it and the @ of vertical text */
static inline int font_ask(char **list, const char *name, size_t n) {
  char o[512];
  while (n && *name == ' ')
    name++, n--;
  while (n && name[n - 1] == ' ')
    n--;
  if (n && *name == '@')
    name++, n--;
  if (!n || n > sizeof o)
    return 0;
  for (size_t i = 0; i < n; i++)
    o[i] = fn_low((unsigned char)name[i]);
  return font_list_add(list, o, n);
}
/* the fonts a line changes to on its way, {\fnName}; how many were new to the list */
static inline int font_ask_line(char **list, const char *text) {
  int added = 0;
  for (const char *t = text; t && (t = strstr(t, "\\fn"));) {
    t += 3;
    t += strspn(t, " (");
    size_t n = strcspn(t, "\\}");
    const char *open = memchr(t, '(', n), *shut = memchr(t, ')', n);
    added += font_ask(list, t, shut && !open ? (size_t)(shut - t) : n); /* (inside \t(...): its end is not the name) */
    t += n;
  }
  return added;
}
