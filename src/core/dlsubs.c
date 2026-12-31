#include "core/dlsubs.h"
#include "core/json.h"
#include "core/store.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define KEEP 3 /* files: the first can be timed for another release */

static struct {
  unsigned tok;
  int busy, result, waits, answered; /* waits: lists still to come */
  int alone; /* the addons' list is the only one asked for */
  char file[512], lang[24];
  SubEntry *all, pick[KEEP];
  int n, npick, at, kept;
  cJSON *list;
  char *files; /* those of the list, one after the other */
  size_t size;
} W;

static const char *want(void) {
  return store_get("subsLang", "eng");
}

int dlsubs_due(const char *file) {
  char head[96], lang[24] = "";
  long long at = 0;
  int n = 0;
  if (!*want())
    return 0;
  FILE *f = fopen(file, "rb");
  if (!f)
    return 1;
  size_t got = fread(head, 1, sizeof head - 1, f);
  fclose(f);
  head[got] = 0;
  if (sscanf(head, "{\"lang\":\"%23[^\"]\",\"at\":%lld,\"n\":%d", lang, &at, &n) != 3 || strcmp(lang, want()))
    return 1;
  long long age = (long long)time(NULL) - at;
  return !n && (age < 0 || age > 24 * 3600);
}

static void clear(void) {
  free(W.all);
  W.all = NULL;
  cJSON_Delete(W.list);
  W.list = NULL;
  free(W.files);
  W.files = NULL;
  W.size = 0;
  W.n = W.npick = W.at = W.kept = 0;
}
void dlsubs_stop(void) {
  W.tok++;
  W.busy = W.result = 0;
  clear();
}
static void end(int result) {
  W.busy = 0;
  W.result = result;
  clear();
}

static void write_file(void) {
  cJSON *root = cJSON_CreateObject();
  /* (dlsubs_due reads these three from the file's first bytes) */
  cJSON_AddStringToObject(root, "lang", W.lang);
  cJSON_AddNumberToObject(root, "at", (double)time(NULL));
  cJSON_AddNumberToObject(root, "n", W.kept);
  cJSON_AddItemToObject(root, "list", W.list ? W.list : cJSON_CreateArray());
  W.list = NULL;
  /* one line of JSON, and the files as they came: which encoding they are in is told when they are read */
  char *json = cJSON_PrintUnformatted(root);
  cJSON_Delete(root);
  size_t head = json ? strlen(json) + 1 : 0;
  char *all = json ? realloc(json, head + W.size + 1) : NULL;
  int ok = 0;
  if (all) {
    all[head - 1] = '\n';
    if (W.size)
      memcpy(all + head, W.files, W.size);
    ok = store_write_atomic(W.file, all, head + W.size);
  }
  free(all ? all : json);
  fprintf(stderr, "[downloads] %d subtitle file(s) kept\n", W.kept);
  end(ok ? 2 : -1);
}

static void keep(const SubEntry *e, const unsigned char *body, size_t len) {
  char *files = realloc(W.files, W.size + len);
  if (!files)
    return;
  memcpy(files + W.size, body, len);
  W.files = files;
  W.size += len;
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "lang", e->lang);
  cJSON_AddStringToObject(o, "name", e->name);
  cJSON_AddStringToObject(o, "addon", e->addon);
  cJSON_AddStringToObject(o, "label", e->label);
  cJSON_AddStringToObject(o, "rel", e->rel);
  cJSON_AddNumberToObject(o, "hm", e->hm);
  cJSON_AddNumberToObject(o, "fps", e->fps);
  cJSON_AddNumberToObject(o, "len", (double)len);
  if (!W.list)
    W.list = cJSON_CreateArray();
  cJSON_AddItemToArray(W.list, o);
  W.kept++;
}

static void on_file(int status, const unsigned char *body, size_t len, void *ud);
static void next_file(void) {
  if (W.at < W.npick)
    subs_load_raw(W.pick[W.at].url, on_file, (void *)(uintptr_t)W.tok);
  else if (W.npick && !W.kept)
    end(-1);
  else
    write_file();
}
static void on_file(int status, const unsigned char *body, size_t len, void *ud) {
  (void)status;
  if ((unsigned)(uintptr_t)ud == W.tok && W.busy) {
    if (len && len < 8 << 20)
      keep(&W.pick[W.at], body, len);
    W.at++;
    next_file();
  }
}

/* the provider the viewer prefers, then those found by the file's own hash, then the lists in the player's order */
static int rank(const SubEntry *e) {
  return e->preferred ? 0 : e->hm ? 1 : e->from == SUB_STREAM ? 2 : e->from == SUB_FALLBACK ? 3 : 4;
}
static int picked(const char *url) { /* (OpenSubtitles can be there twice: built in, and as an addon) */
  for (int i = 0; i < W.npick; i++)
    if (!strcmp(W.pick[i].url, url))
      return 1;
  return 0;
}
static void lists_done(void) {
  if (!W.answered && !W.n) {
    end(-1);
    return;
  }
  for (const char *l = W.lang; l && !W.npick; l = l == W.lang ? subs_lang_fallback(W.lang) : NULL)
    for (int r = 0; r < 5; r++)
      for (int i = 0; i < W.n && W.npick < KEEP; i++)
        if (rank(&W.all[i]) == r && subs_lang_match(W.all[i].lang, l) && !picked(W.all[i].url))
          W.pick[W.npick++] = W.all[i];
  next_file();
}
static void add(SubEntry *l, int n) {
  SubEntry *all = n > 0 ? realloc(W.all, (size_t)(W.n + n) * sizeof *all) : NULL;
  if (all) {
    memcpy(all + W.n, l, (size_t)n * sizeof *l);
    W.all = all;
    W.n += n;
  }
}
static void on_list(SubEntry *l, int n, int ok, void *ud) {
  if ((unsigned)(uintptr_t)ud == W.tok && W.busy) {
    add(l, n);
    W.answered += ok;
    if (!--W.waits)
      lists_done();
  }
  free(l);
}
static void on_find(SubEntry *l, int n, int final, int ok, int preferredPending, const SubFindSource *sources, int nsrc,
                    void *ud) {
  (void)preferredPending;
  (void)sources;
  if ((unsigned)(uintptr_t)ud == W.tok && W.busy && final) {
    add(l, n);
    W.answered += ok || (!nsrc && W.alone); /* (no addon to ask says nothing of OpenSubtitles, which may have failed) */
    if (!--W.waits)
      lists_done();
  }
  free(l);
}

void dlsubs_start(const SubQuery *q, const SubEntry *own, int nown, const char *file) {
  dlsubs_stop();
  snprintf(W.file, sizeof W.file, "%s", file);
  snprintf(W.lang, sizeof W.lang, "%s", want());
  W.busy = 1;
  W.answered = 0;
  W.alone = q->skipOpenSubtitles;
  W.waits = W.alone ? 1 : 2; /* (set first: the addons' list can be over at once) */
  void *ud = (void *)(uintptr_t)W.tok;
  if (!q->skipOpenSubtitles)
    subs_list(q->type, q->vid, on_list, ud);
  subs_find(q, own, nown, store_get("subsProvider", ""), on_find, ud);
}

int dlsubs_pump(void) {
  if (W.busy)
    subs_pump(); /* (the player's too, when it is open: each answer knows whose it is) */
  int r = W.busy ? 1 : W.result;
  W.result = 0;
  return r;
}

static char *read_file(const char *file, size_t *len) {
  FILE *f = fopen(file, "rb");
  if (!f)
    return NULL;
  long size = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
  char *b = size > 0 && size < 32 << 20 && !fseek(f, 0, SEEK_SET) ? malloc((size_t)size) : NULL;
  if (b && fread(b, 1, (size_t)size, f) != (size_t)size) {
    free(b);
    b = NULL;
  }
  *len = b ? (size_t)size : 0;
  fclose(f);
  return b;
}
int dlsubs_list(const char *file, SubEntry **out) {
  size_t size = 0;
  char *b = read_file(file, &size), *end = b ? memchr(b, '\n', size) : NULL;
  if (end)
    *end = 0;
  cJSON *root = end ? cJSON_Parse(b) : NULL;
  long from = end ? (long)(end - b) + 1 : 0;
  free(b);
  const cJSON *list = js_arr(root, "list"), *o;
  int n = 0, max = cJSON_GetArraySize(list);
  SubEntry *l = max > 0 ? calloc((size_t)max, sizeof *l) : NULL;
  if (l)
    cJSON_ArrayForEach(o, list) {
      SubEntry *e = &l[n];
      long len = (long)js_num(o, "len", 0);
      if (len <= 0 || len > (long)size - from ||
          (size_t)snprintf(e->url, sizeof e->url, SUBS_KEPT, from, len, file) >= sizeof e->url)
        break;
      from += len;
      snprintf(e->lang, sizeof e->lang, "%s", js_str(o, "lang", ""));
      snprintf(e->name, sizeof e->name, "%s", js_str(o, "name", ""));
      snprintf(e->addon, sizeof e->addon, "%s", js_str(o, "addon", ""));
      snprintf(e->label, sizeof e->label, "%s", js_str(o, "label", ""));
      snprintf(e->rel, sizeof e->rel, "%s", js_str(o, "rel", ""));
      e->hm = (int)js_num(o, "hm", 0);
      e->fps = js_num(o, "fps", 0);
      e->from = SUB_STREAM; /* (listed first, as the source's own are) */
      e->n = ++n;
    }
  cJSON_Delete(root);
  if (!n) {
    free(l);
    l = NULL;
  }
  *out = l;
  return n;
}
