#include "core/iptv_lists.h"
#include "core/iptv.h"
#include "core/app.h"
#include "core/file_read.h"
#include "core/httpd.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/net.h"
#include "core/store.h"
#include "platform/plat.h"
#include <ctype.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define REFRESH_S (12 * 3600) /* a playlist is fetched again after this long */
#define RETRY_S (30 * 60) /* and after this long when the fetch failed */
#define FETCH_MS 90000 /* big Xtream lists are slow to make */
#define MAX_WAITS 48
#define LIST_FILE_LIMIT (4u << 20) /* includes saved positions for up to three large playlists */

typedef struct {
  char id[IPTV_LIST_ID_LEN + 1], name[IPTV_NAME_MAX];
  char url[IPTV_URL_MAX + 1]; /* (the credentials: never logged, never shown) */
  time_t at, nextTry; /* the last good fetch; the next one */
  int n; /* the channels it had then */
  IptvList data;
  cJSON *order;
  int *channels, groups[IPTV_MAX_GROUPS], start[IPTV_MAX_GROUPS], ng;
  int loaded, diskTried, busy, state, force; /* force: fetched again though Live TV is off */
  uint64_t shape; /* a hash of its channels' ids, names and categories (not their addresses) */
} PL;
static PL lists[IPTV_MAX_LISTS];
static int nlists, inited;
static unsigned gen, metaRev = 1;

/* a row (or a page of it) waiting for a playlist that is being fetched */
typedef struct {
  int used, gi, skip, n, first;
  char list[IPTV_LIST_ID_LEN + 1];
  void (*cb)(ItemList *, int, void *);
  void *ud;
} Wait;
static Wait waits[MAX_WAITS];

/* the phone page's Save, from the server thread */
static pthread_mutex_t pmu = PTHREAD_MUTEX_INITIALIZER;
static char *phonePend;
static int phoneRoom = IPTV_MAX_LISTS; /* the playlists there is room for (kept by the main thread) */
static unsigned phoneGen;

static uint64_t fnv(uint64_t h, const void *p, size_t n) {
  const unsigned char *s = p;
  for (size_t i = 0; i < n; i++) {
    h ^= s[i];
    h *= 1099511628211ULL;
  }
  return h;
}
#define FNV0 14695981039346656037ULL

/* ---- the file of playlists ---- */
static void file_path(char *out, size_t cap) {
  snprintf(out, cap, "%s/iptv-lists.json", store_data_dir());
}
static void cache_key(const PL *L, char *out, size_t cap) {
  snprintf(out, cap, "iptv:%s", L->id);
}
static int save_lists(void) {
  cJSON *a = cJSON_CreateArray();
  if (!a)
    return 0;
  for (int i = 0; i < nlists; i++) {
    cJSON *o = cJSON_CreateObject();
    if (!o) {
      cJSON_Delete(a);
      return 0;
    }
    cJSON_AddStringToObject(o, "id", lists[i].id);
    cJSON_AddStringToObject(o, "name", lists[i].name);
    cJSON_AddStringToObject(o, "url", lists[i].url);
    cJSON_AddNumberToObject(o, "at", (double)lists[i].at);
    cJSON_AddNumberToObject(o, "n", lists[i].n);
    if (lists[i].order && !cJSON_AddItemReferenceToObject(o, "order", lists[i].order)) {
      cJSON_Delete(o);
      cJSON_Delete(a);
      return 0;
    }
    cJSON_AddItemToArray(a, o);
  }
  char *t = cJSON_PrintUnformatted(a);
  cJSON_Delete(a);
  if (!t)
    return 0;
  char p[1200];
  file_path(p, sizeof p);
  size_t len = strlen(t);
  int ok = len < LIST_FILE_LIMIT && store_write_atomic(p, t, len);
  free(t);
  pthread_mutex_lock(&pmu);
  phoneRoom = IPTV_MAX_LISTS - nlists;
  pthread_mutex_unlock(&pmu);
  return ok;
}
static void init(void) {
  if (inited)
    return;
  inited = 1;
  char p[1200];
  file_path(p, sizeof p);
  size_t len;
  char *t = file_read_all(p, LIST_FILE_LIMIT, &len);
  cJSON *a = t ? cJSON_Parse(t) : NULL;
  free(t);
  const cJSON *o;
  cJSON_ArrayForEach(o, a) {
    const char *id = js_str(o, "id", ""), *url = js_str(o, "url", "");
    if (nlists >= IPTV_MAX_LISTS || strlen(id) != IPTV_LIST_ID_LEN || !iptv_url_ok(url))
      continue;
    PL *L = &lists[nlists++];
    memset(L, 0, sizeof *L);
    snprintf(L->id, sizeof L->id, "%s", id);
    snprintf(L->name, sizeof L->name, "%s", js_str(o, "name", ""));
    snprintf(L->url, sizeof L->url, "%s", url);
    cJSON *order = cJSON_GetObjectItemCaseSensitive(o, "order");
    if (cJSON_IsObject(order))
      L->order = cJSON_Duplicate(order, 1);
    L->at = (time_t)js_num(o, "at", 0);
    L->n = (int)js_num(o, "n", 0);
    L->nextTry = L->at ? L->at + REFRESH_S : 0;
    L->state = L->at ? IPTV_OK : IPTV_NEW;
  }
  cJSON_Delete(a);
  pthread_mutex_lock(&pmu);
  phoneRoom = IPTV_MAX_LISTS - nlists;
  pthread_mutex_unlock(&pmu);
}
static PL *find(const char *id) {
  init();
  for (int i = 0; i < nlists; i++)
    if (!strcmp(lists[i].id, id))
      return &lists[i];
  return NULL;
}

/* ---- the channels of a playlist: its kept copy, read once when they are first wanted ---- */
static uint64_t shape_of(const IptvList *d) {
  uint64_t h = FNV0;
  for (int i = 0; i < d->n; i++) {
    h = fnv(h, d->ch[i].id, strlen(d->ch[i].id));
    h = fnv(h, iptv_name(d, i), strlen(iptv_name(d, i)));
    h = fnv(h, iptv_group(d, i), strlen(iptv_group(d, i)));
    h = fnv(h, iptv_logo(d, i), strlen(iptv_logo(d, i)));
  }
  return h;
}
/* Each row stores the stable keys in display order. Keep the parsed playlist in provider order
   so resetting a row is immediate and changing the view never changes playback or metadata. */
static void order_key(const IptvList *d, int groups, int i, char key[17]) {
  if (groups) {
    const char *name = iptv_group_name(d, i);
    snprintf(key, 17, "%016llx", (unsigned long long)fnv(FNV0, name, strlen(name)));
  } else
    snprintf(key, 17, "%s", strrchr(d->ch[i].id, ':') + 1);
}
typedef struct {
  char key[17];
  int index;
} OrderKey;
static int compare_keys(const void *a, const void *b) {
  return strcmp(((const OrderKey *)a)->key, ((const OrderKey *)b)->key);
}
static void apply_row(const PL *L, int groups, int *row, int n, const char *saved) {
  int width = groups ? 16 : 12;
  if (!saved || !*saved || n < 2)
    return;
  OrderKey *keys = calloc(n, sizeof *keys);
  int *sorted = malloc(n * sizeof *sorted);
  if (!keys || !sorted)
    goto done;
  for (int i = 0; i < n; i++) {
    order_key(&L->data, groups, row[i], keys[i].key);
    keys[i].index = i;
  }
  qsort(keys, n, sizeof *keys, compare_keys);
  int used = 0;
  size_t len = strlen(saved);
  for (size_t j = 0; j + width <= len; j += width) {
    OrderKey k = {0};
    memcpy(k.key, saved + j, width);
    OrderKey *hit = bsearch(&k, keys, n, sizeof *keys, compare_keys);
    if (hit && row[hit->index] >= 0) {
      sorted[used++] = row[hit->index];
      row[hit->index] = -1;
    }
  }
  for (int i = 0; i < n; i++)
    if (row[i] >= 0)
      sorted[used++] = row[i]; /* new channels follow the saved ones */
  memcpy(row, sorted, n * sizeof *row);
done:
  free(keys);
  free(sorted);
}
static void rebuild_order(PL *L) {
  const IptvList *d = &L->data;
  free(L->channels);
  L->channels = malloc(d->n * sizeof(int));
  int pos[IPTV_MAX_GROUPS];
  L->ng = 0;
  int off = 0;
  for (int g = 0; g < d->ngroups; g++) {
    if (d->groupCount[g])
      L->groups[L->ng++] = g;
    L->start[g] = pos[g] = off;
    off += d->groupCount[g];
  }
  apply_row(L, 1, L->groups, L->ng, js_str(L->order, "groups", ""));
  if (!L->channels)
    return;
  for (int i = 0; i < d->n; i++)
    L->channels[pos[d->ch[i].group]++] = i;
  for (int g = 0; g < d->ngroups; g++) {
    char key[17];
    order_key(d, 1, g, key);
    apply_row(L, 0, L->channels + L->start[g], d->groupCount[g], js_str(L->order, key, ""));
  }
}
static int load(PL *L) {
  if (L->loaded || L->diskTried)
    return L->loaded;
  L->diskTried = 1;
  char key[24];
  cache_key(L, key, sizeof key);
  size_t len = 0;
  unsigned char *t = cache_read(key, 0, &len);
  if (t && iptv_parse((const char *)t, len, L->id, &L->data) > 0) {
    L->loaded = 1;
    L->shape = shape_of(&L->data);
    rebuild_order(L);
  }
  free(t);
  if (!L->loaded && !L->busy)
    L->nextTry = 0; /* (its kept copy is gone, the cache emptied: fetched again now, not 12 hours after the last time) */
  return L->loaded;
}

static int *order_row(PL *L, int group, int *n) {
  *n = 0;
  if (!L || !load(L) || !L->channels || group < -1 || group >= L->ng)
    return NULL;
  if (group < 0) {
    *n = L->ng;
    return L->groups;
  }
  int g = L->groups[group];
  *n = L->data.groupCount[g];
  return L->channels + L->start[g];
}
int iptv_order_count(const char *id, int group) {
  int n;
  order_row(find(id), group, &n);
  return n;
}
const char *iptv_order_label(const char *id, int group, int index) {
  PL *L = find(id);
  int n;
  int *row = order_row(L, group, &n);
  if (index < 0 || index >= n)
    return "";
  return group < 0 ? iptv_group_name(&L->data, row[index]) : iptv_name(&L->data, row[index]);
}
int iptv_order_move(const char *id, int group, int from, int to) {
  PL *L = find(id);
  int n;
  int *row = order_row(L, group, &n);
  int reset = from == -1 && to == -1;
  if (!row || (!reset && (from < 0 || from >= n || to < 0 || to >= n)))
    return 0;
  char key[17] = "groups";
  if (group >= 0)
    order_key(&L->data, 1, L->groups[group], key);
  cJSON *next = L->order ? cJSON_Duplicate(L->order, 1) : cJSON_CreateObject();
  if (!next)
    return 0;
  cJSON_DeleteItemFromObjectCaseSensitive(next, key);
  if (!reset) {
    int width = group < 0 ? 16 : 12;
    char *s = malloc((size_t)n * width + 1);
    if (!s)
      goto fail;
    for (int i = 0; i < n; i++) {
      int j = i;
      if (i == to)
        j = from;
      else if (i >= from && i < to)
        j++;
      else if (i > to && i <= from)
        j--;
      char part[17];
      order_key(&L->data, group < 0, row[j], part);
      memcpy(s + i * width, part, width);
    }
    s[n * width] = 0;
    int ok = cJSON_AddStringToObject(next, key, s) != NULL;
    free(s);
    if (!ok)
      goto fail;
  }
  cJSON *old = L->order;
  L->order = next;
  if (!save_lists()) {
    L->order = old;
    goto fail;
  }
  cJSON_Delete(old);
  rebuild_order(L);
  gen++;
  return 1;
fail:
  cJSON_Delete(next);
  return 0;
}

/* ---- answering the rows ---- */
typedef struct {
  ItemList *list;
  int more;
  void (*cb)(ItemList *, int, void *);
  void *ud;
} Deliver;
static void on_deliver(int st, const unsigned char *b, size_t n, void *ud) {
  (void)st;
  (void)b;
  (void)n;
  Deliver *d = ud;
  d->cb(d->list, d->more, d->ud);
  free(d);
}
/* on the next frame, as a network answer would come (a row is asked while the screen is being made) */
static void deliver(ItemList *l, int more, void (*cb)(ItemList *, int, void *), void *ud) {
  Deliver *d = malloc(sizeof *d);
  if (!d) {
    cb(l, more, ud);
    return;
  }
  d->list = l;
  d->more = more;
  d->cb = cb;
  d->ud = ud;
  if (!net_file("", on_deliver, d)) {
    cb(l, more, ud);
    free(d);
  }
}
static void fill_item(Item *it, const IptvList *d, int i) {
  memset(it, 0, sizeof *it);
  snprintf(it->id, sizeof it->id, "%s", d->ch[i].id);
  snprintf(it->type, sizeof it->type, "tv");
  snprintf(it->name, sizeof it->name, "%s", iptv_name(d, i));
  snprintf(it->poster, sizeof it->poster, "%s", iptv_logo(d, i));
  snprintf(it->logo, sizeof it->logo, "%s", iptv_logo(d, i));
  snprintf(it->description, sizeof it->description, "%s", iptv_group(d, i));
  snprintf(it->metaLine, sizeof it->metaLine, "%s", iptv_group(d, i));
}
/* the channels of group gi (-1: all of them) from item skip on, up to n */
static ItemList *page_of(const PL *L, int gi, int skip, int n, int *more) {
  ItemList *l = calloc(1, sizeof *l);
  if (!l)
    return NULL;
  l->items = calloc((size_t)(n > 0 ? n : 1), sizeof(Item));
  if (!l->items) {
    free(l);
    return NULL;
  }
  int seen = 0;
  *more = 0;
  if (L && L->loaded && L->channels && (gi >= 0 || L->ng == 1)) {
    int g = gi < 0 ? L->groups[0] : gi;
    if (g < L->data.ngroups) {
      int count = L->data.groupCount[g];
      int i = skip > 0 ? skip : 0;
      for (; i < count && l->n < n; i++)
        fill_item(&l->items[l->n++], &L->data, L->channels[L->start[g] + i]);
      *more = i < count;
    }
  } else if (L && L->loaded)
    for (int i = 0; i < L->data.n; i++) {
      if (gi >= 0 && L->data.ch[i].group != gi)
        continue;
      if (seen++ < skip)
        continue;
      if (l->n >= n) {
        *more = 1;
        break;
      }
      fill_item(&l->items[l->n++], &L->data, i);
    }
  l->total = l->n;
  return l;
}
static void answer(const PL *L, int gi, int skip, int n, int first, void (*cb)(ItemList *, int, void *), void *ud,
                   int now) {
  int more = 0;
  ItemList *l = page_of(L, gi, skip, n, &more);
  if (l && !(L && L->loaded))
    l->total = -1; /* (a playlist that could not be read: no answer, as a failed request) */
  int arg = first ? 0 : more;
  if (now)
    cb(l, arg, ud);
  else
    deliver(l, arg, cb, ud);
}
static void flush_waits(const PL *L) {
  for (int i = 0; i < MAX_WAITS; i++) {
    Wait *w = &waits[i];
    if (!w->used || strcmp(w->list, L->id))
      continue;
    Wait c = *w;
    w->used = 0;
    answer(L, c.gi, c.skip, c.n, c.first, c.cb, c.ud, 1);
  }
}

/* ---- fetching ---- */
static void on_fetch(int status, const unsigned char *body, size_t len, void *ud) {
  char *id = ud;
  PL *L = find(id);
  free(id);
  if (!L)
    return;
  L->busy = 0;
  time_t now = time(NULL);
  int st = IPTV_NO_ANSWER;
  if (status == 200 && len) {
    IptvList nl;
    int n = iptv_parse((const char *)body, len, L->id, &nl);
    if (n > 0) {
      uint64_t shape = shape_of(&nl);
      int changed = !L->loaded || shape != L->shape;
      if (L->loaded)
        iptv_free(&L->data);
      L->data = nl;
      L->loaded = L->diskTried = 1;
      L->shape = shape;
      rebuild_order(L);
      char key[24];
      cache_key(L, key, sizeof key);
      cache_write(key, body, len); /* the copy that stands in while the playlist can't be reached */
      L->at = now;
      L->n = n;
      L->nextTry = now + REFRESH_S;
      L->state = IPTV_OK;
      metaRev++; /* (the addresses may have changed) */
      if (changed)
        gen++;
      save_lists();
      fprintf(stderr, "[iptv] a playlist read: %d channels%s%s\n", n,
              nl.truncated ? " (the start of a larger one)" : "", changed ? "" : ", no change");
      flush_waits(L);
      return;
    }
    iptv_free(&nl);
    st = n < 0 ? IPTV_NO_ANSWER : IPTV_NOT_A_LIST;
  }
  L->state = st;
  L->nextTry = now + RETRY_S;
  fprintf(stderr, "[iptv] a playlist could not be read (%s%s)\n", status == 200 ? "not a playlist" : "no answer",
          L->loaded ? ", the kept copy stays" : "");
  flush_waits(L);
}
static int fetching(void) {
  for (int i = 0; i < nlists; i++)
    if (lists[i].busy)
      return 1;
  return 0;
}
static void start_fetch(PL *L) {
  if (L->busy)
    return;
  char *id = strdup(L->id);
  if (!id)
    return;
  L->busy = 1;
  L->force = 0;
  if (!net_get_bg_max(L->url, FETCH_MS, IPTV_MAX_BYTES, on_fetch, id)) {
    free(id);
    L->busy = 0;
    L->state = IPTV_NO_ANSWER;
    L->nextTry = time(NULL) + RETRY_S;
    flush_waits(L);
  }
}
void iptv_refresh_now(void) {
  init();
  for (int i = 0; i < nlists; i++) {
    lists[i].nextTry = 0;
    lists[i].force = 1;
  }
}

/* ---- adding and removing ---- */
static void clean_name(const char *in, char *out, size_t cap) {
  size_t o = 0;
  while (*in == ' ')
    in++;
  for (; *in && o + 1 < cap; in++)
    if ((unsigned char)*in >= 32 && *in != 127)
      out[o++] = *in;
  while (o && out[o - 1] == ' ')
    o--;
  out[o] = 0;
}
static void new_id(char *out) {
  for (;;) {
    unsigned char b[4] = { 0 };
    if (!plat_random(b, 4)) {
      uint64_t h = fnv(FNV0, &gen, sizeof gen);
      time_t t = time(NULL);
      h = fnv(h, &t, sizeof t);
      h = fnv(h, &nlists, sizeof nlists);
      for (int i = 0; i < 4; i++)
        b[i] = (unsigned char)(h >> (8 * i));
    }
    snprintf(out, IPTV_LIST_ID_LEN + 1, "%02x%02x%02x%02x", b[0], b[1], b[2], b[3]);
    if (!find(out))
      return;
  }
}
int iptv_add_url(const char *name, const char *url) {
  init();
  if (!url || !iptv_url_ok(url))
    return 0;
  for (int i = 0; i < nlists; i++)
    if (!strcmp(lists[i].url, url)) {
      lists[i].nextTry = 0; /* already there: fetched again */
      lists[i].force = 1;
      return 1;
    }
  if (nlists >= IPTV_MAX_LISTS)
    return -1;
  PL *L = &lists[nlists];
  memset(L, 0, sizeof *L);
  new_id(L->id);
  snprintf(L->url, sizeof L->url, "%s", url);
  clean_name(name ? name : "", L->name, sizeof L->name);
  if (!L->name[0]) {
    iptv_url_label(url, L->name, sizeof L->name);
    if (!L->name[0])
      snprintf(L->name, sizeof L->name, "%s", T("Playlist"));
  }
  L->state = IPTV_NEW;
  nlists++;
  if (!save_lists()) {
    nlists--;
    memset(L, 0, sizeof *L);
    return -2;
  }
  gen++;
  if (!fetching())
    start_fetch(L);
  else
    L->nextTry = 0;
  return 1;
}
int iptv_add_xtream(const char *name, const char *server, const char *user, const char *pass) {
  char url[IPTV_URL_MAX + 1];
  if (!iptv_xtream_url(server, user, pass, url, sizeof url))
    return 0;
  char label[IPTV_NAME_MAX];
  iptv_url_label(url, label, sizeof label);
  return iptv_add_url(name && *name ? name : label, url);
}
void iptv_remove(const char *id) {
  init();
  for (int i = 0; i < nlists; i++) {
    if (strcmp(lists[i].id, id))
      continue;
    PL *L = &lists[i];
    char key[24];
    cache_key(L, key, sizeof key);
    cache_write(key, (const unsigned char *)"", 0); /* (its kept copy holds the addresses of the channels: emptied) */
    for (int k = 0; k < MAX_WAITS; k++)
      if (waits[k].used && !strcmp(waits[k].list, L->id)) {
        Wait c = waits[k];
        waits[k].used = 0;
        answer(NULL, c.gi, c.skip, c.n, c.first, c.cb, c.ud, 1);
      }
    if (L->loaded)
      iptv_free(&L->data);
    free(L->channels);
    cJSON_Delete(L->order);
    memmove(L, L + 1, (size_t)(nlists - i - 1) * sizeof *L);
    nlists--;
    memset(&lists[nlists], 0, sizeof lists[nlists]);
    save_lists();
    gen++;
    metaRev++;
    return;
  }
}
int iptv_count(void) {
  init();
  return nlists;
}
int iptv_info(int i, IptvInfo *out) {
  init();
  if (i < 0 || i >= nlists)
    return 0;
  const PL *L = &lists[i];
  memset(out, 0, sizeof *out);
  snprintf(out->id, sizeof out->id, "%s", L->id);
  snprintf(out->name, sizeof out->name, "%s", L->name);
  out->channels = L->loaded ? L->data.n : L->n;
  out->refreshing = L->busy;
  out->state = L->state;
  out->truncated = L->loaded && L->data.truncated;
  return 1;
}

/* ---- the phone page ---- */
static char *line_at(char **p) { /* the next line of a text, cut off in place, its CR dropped */
  char *s = *p, *e = strchr(s, '\n');
  if (e)
    *e = 0;
  *p = e ? e + 1 : s + strlen(s);
  size_t n = strlen(s);
  if (n && s[n - 1] == '\r')
    s[n - 1] = 0;
  return s;
}
/* what the phone sent, checked: 1 for a playlist address, 2 for an Xtream login (both usable), 0 otherwise */
static int phone_check(char *body, char **name, char **a, char **b, char **c) {
  char *p = body, *kind = line_at(&p);
  *name = line_at(&p);
  if (!strcmp(kind, "m3u")) {
    *a = line_at(&p);
    return iptv_url_ok(*a) ? 1 : 0;
  }
  if (!strcmp(kind, "xtream")) {
    *a = line_at(&p);
    *b = line_at(&p);
    *c = line_at(&p);
    char url[IPTV_URL_MAX + 1];
    return iptv_xtream_url(*a, *b, *c, url, sizeof url) ? 2 : 0;
  }
  return 0;
}
int iptv_from_phone(const char *body) {
  char *copy = body ? strdup(body) : NULL;
  if (!copy)
    return 0;
  char *name, *a = NULL, *b = NULL, *c = NULL;
  int kind = phone_check(copy, &name, &a, &b, &c);
  free(copy);
  if (!kind)
    return 0;
  pthread_mutex_lock(&pmu);
  int room = phoneRoom > 0;
  if (room) {
    free(phonePend);
    phonePend = strdup(body);
    room = phonePend != NULL;
  }
  pthread_mutex_unlock(&pmu);
  return room ? 1 : -2;
}
void iptv_phone_ready(void) {
  init();
  httpd_set_iptv_handler(iptv_from_phone);
}
unsigned iptv_phone_generation(void) {
  return phoneGen;
}
static void take_phone(void) {
  pthread_mutex_lock(&pmu);
  char *t = phonePend;
  phonePend = NULL;
  pthread_mutex_unlock(&pmu);
  if (!t)
    return;
  char *name, *a = NULL, *b = NULL, *c = NULL;
  int kind = phone_check(t, &name, &a, &b, &c);
  int r = kind == 1 ? iptv_add_url(name, a) : kind == 2 ? iptv_add_xtream(name, a, b, c) : 0;
  free(t);
  if (r > 0)
    phoneGen++;
}

/* ---- every frame ---- */
unsigned iptv_tick(int busy) {
  init();
  take_phone();
  if (!busy && nlists && app_now() > 15 && !fetching()) {
    time_t now = time(NULL);
    int liveOn = !strcmp(store_get("liveTab", "false"), "true");
    for (int i = 0; i < nlists; i++)
      if (now >= lists[i].nextTry && (!lists[i].at || liveOn || lists[i].force)) {
        start_fetch(&lists[i]);
        break; /* one at a time: the text and its channels are big */
      }
  }
  return gen;
}
unsigned iptv_generation(void) {
  return gen;
}

/* ---- Live TV ---- */
int iptv_is_def(const char *url) {
  return url && !strncmp(url, "iptv:", 5) && strlen(url) > 5 + IPTV_LIST_ID_LEN && url[5 + IPTV_LIST_ID_LEN] == '/';
}
static int parse_def(const char *url, char id[IPTV_LIST_ID_LEN + 1], int *gi) {
  if (!iptv_is_def(url))
    return 0;
  memcpy(id, url + 5, IPTV_LIST_ID_LEN);
  id[IPTV_LIST_ID_LEN] = 0;
  *gi = atoi(url + 5 + IPTV_LIST_ID_LEN + 1);
  return 1;
}
static void make_def(CatalogDef *d, const PL *L, int gi, const char *title) {
  memset(d, 0, sizeof *d);
  snprintf(d->title, sizeof d->title, "%s", title);
  snprintf(d->type, sizeof d->type, "tv");
  snprintf(d->url, sizeof d->url, "iptv:%s/%d", L->id, gi);
  snprintf(d->path, sizeof d->path, "%s", d->url);
  snprintf(d->key, sizeof d->key, "iptv_%s_%d", L->id, gi);
  d->skip = 1;
}
int iptv_live_defs(CatalogDef *out, int max, const char *want) {
  init();
  int only = -1;
  if (!want)
    want = "";
  if (!strncmp(want, "iptv:", 5)) {
    for (int i = 0; i < nlists; i++)
      if (!strcmp(lists[i].id, want + 5))
        only = i;
    if (only < 0)
      return 0;
  } else if (*want)
    return 0;
  int n = 0, left = only >= 0 ? 1 : nlists;
  for (int i = 0; i < nlists && n < max; i++, left--) {
    if (only >= 0 && i != only)
      continue;
    PL *L = &lists[i];
    load(L);
    int room = (max - n) / (left > 0 ? left : 1);
    room = room < 1 ? 1 : room > LIVE_GENRES ? LIVE_GENRES : room;
    char title[96];
    if (!L->loaded || L->data.ngroups <= 1) { /* no categories (or none known yet): one row of its channels */
      make_def(&out[n++], L, -1, L->name);
      continue;
    }
    for (int k = 0; k < L->ng && k < room && n < max; k++) {
      int g = L->groups[k];
      const char *gn = iptv_group_name(&L->data, g);
      snprintf(title, sizeof title, "%s \xc2\xb7 %s", *gn ? gn : T("Channels"), L->name);
      make_def(&out[n++], L, g, title);
    }
  }
  return n;
}
void iptv_catalog(const char *url, int skip, int n, int first, void (*cb)(ItemList *, int, void *), void *ud) {
  char id[IPTV_LIST_ID_LEN + 1];
  int gi;
  PL *L = parse_def(url, id, &gi) ? find(id) : NULL;
  if (L)
    load(L);
  if (L && !L->loaded && L->busy) { /* the first read of a new playlist is under way: answered when it ends */
    for (int i = 0; i < MAX_WAITS; i++)
      if (!waits[i].used) {
        waits[i] = (Wait){ .used = 1, .gi = gi, .skip = skip, .n = n, .first = first, .cb = cb, .ud = ud };
        snprintf(waits[i].list, sizeof waits[i].list, "%s", id);
        return;
      }
  }
  answer(L, gi, skip, n, first, cb, ud, 0);
}
cJSON *iptv_meta(const char *id) {
  char lid[IPTV_LIST_ID_LEN + 1];
  if (!iptv_id_list(id, lid))
    return NULL;
  PL *L = find(lid);
  if (!L || !load(L))
    return NULL;
  int i = iptv_find(&L->data, id);
  if (i < 0)
    return NULL;
  cJSON *m = cJSON_CreateObject(), *vids = cJSON_CreateArray(), *v = cJSON_CreateObject(), *ss = cJSON_CreateArray(),
        *s = cJSON_CreateObject();
  if (!m || !vids || !v || !ss || !s) {
    cJSON_Delete(m);
    cJSON_Delete(vids);
    cJSON_Delete(v);
    cJSON_Delete(ss);
    cJSON_Delete(s);
    return NULL;
  }
  const IptvList *d = &L->data;
  cJSON_AddStringToObject(m, "id", id);
  cJSON_AddStringToObject(m, "type", "tv");
  cJSON_AddStringToObject(m, "name", iptv_name(d, i));
  cJSON_AddStringToObject(m, "poster", iptv_logo(d, i));
  cJSON_AddStringToObject(m, "logo", iptv_logo(d, i));
  cJSON_AddStringToObject(m, "description", iptv_group(d, i));
  cJSON_AddNumberToObject(m, "_iptvRev", metaRev);
  cJSON_AddStringToObject(s, "url", iptv_url(d, i));
  cJSON_AddStringToObject(s, "name", L->name);
  cJSON_AddStringToObject(s, "title", iptv_name(d, i));
  cJSON_AddItemToArray(ss, s);
  cJSON_AddStringToObject(v, "id", id);
  cJSON_AddStringToObject(v, "title", iptv_name(d, i));
  cJSON_AddItemToObject(v, "streams", ss);
  cJSON_AddItemToArray(vids, v);
  cJSON_AddItemToObject(m, "videos", vids);
  return m;
}
unsigned iptv_meta_rev(void) {
  return metaRev;
}
