#include "core/file_read.h"
#include "core/colstore.h"
#include "platform/plat.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* a set replaced stays allocated until the next one: rows on screen may still point into it until they rebuild */
static ColSet cur, old;
static int loaded;
static void file_path(char *out, size_t cap) {
  snprintf(out, cap, "%s/collections.json", plat_data_dir());
}
const ColSet *colstore(void) {
  if (!loaded) {
    loaded = 1;
    char p[1200];
    file_path(p, sizeof p);
    char *t = file_read_all(p, COL_MAX_BYTES, NULL);
    if (t) {
      if (col_parse_text(t, &cur) < 0)
        memset(&cur, 0, sizeof cur);
      free(t);
    }
  }
  return &cur;
}
int colstore_import(const char *json) {
  if (!json || strlen(json) > COL_MAX_BYTES)
    return -1;
  ColSet s;
  int n = col_parse_text(json, &s);
  if (n <= 0) {
    col_free(&s);
    return -1;
  }
  char p[1200], tmp[1240];
  file_path(p, sizeof p);
  snprintf(tmp, sizeof tmp, "%s.tmp", p);
  FILE *f = fopen(tmp, "wb");
  size_t len = strlen(json);
  if (!f || fwrite(json, 1, len, f) != len) {
    if (f)
      fclose(f);
    remove(tmp);
    col_free(&s);
    return -1;
  }
  if (fclose(f) || rename(tmp, p)) {
    remove(tmp);
    col_free(&s);
    return -1;
  }
  colstore();
  col_free(&old);
  old = cur;
  cur = s;
  return n;
}
int colstore_clear(void) {
  colstore();
  char p[1200];
  file_path(p, sizeof p);
  if (remove(p) && errno != ENOENT)
    return 0;
  col_free(&old);
  old = cur;
  memset(&cur, 0, sizeof cur);
  return 1;
}
