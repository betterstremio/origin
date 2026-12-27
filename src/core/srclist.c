/* One addon's streams in the streams lists: see srclist.h */
#include "core/srclist.h"
#include <stdlib.h>
#include <string.h>

static signed char res_class(const Stream *s) {
  char t[2048];
  best_stream_info(s, t, sizeof t);
  const char *r = best_res_of(t);
  return (signed char)(!strcmp(r, "4K")                             ? SRC_RES_4K
                       : !strcmp(r, "1080p") || !strcmp(r, "1440p") ? SRC_RES_1080
                       : !strcmp(r, "720p")                         ? SRC_RES_720
                       : !strcmp(r, "SD")                           ? SRC_RES_SD
                                                                    : SRC_RES_UNKNOWN);
}
static signed char tier_of(const Stream *s, const BestLangs *langs, int showAll, int asSent) {
  int t = best_src_tier(s, langs, showAll);
  return (signed char)(asSent && t != BEST_TIER_HIDDEN ? 0 : t);
}
void srclist_keep(const signed char *tier, const signed char *res, int n, int room, int must, unsigned char *keep) {
  memset(keep, 0, (size_t)n);
  if (must >= 0 && must < n && room > 0) {
    keep[must] = 1;
    room--;
  }
  for (int t = 0; t <= BEST_TIER_HIDDEN && room > 0; t++) {
    int have[SRC_RES_N] = { 0 }, take[SRC_RES_N] = { 0 }, sum = 0;
    for (int i = 0; i < n; i++)
      if (tier[i] == t && !keep[i])
        have[res[i]]++, sum++;
    for (int left = sum < room ? sum : room; left > 0;)
      for (int r = SRC_RES_N - 1; r >= 0 && left > 0; r--)
        if (take[r] < have[r])
          take[r]++, left--, room--;
    for (int i = 0; i < n; i++)
      if (tier[i] == t && !keep[i] && take[res[i]] > 0)
        take[res[i]]--, keep[i] = 1;
  }
}
/* the place of the best stream for this device among those listed, -1 for none */
static int best_at(const Stream *items, const signed char *tier, int n, int dur, const BestLangs *langs) {
  const Stream **all = malloc((size_t)n * sizeof *all);
  int k = 0;
  for (int i = 0; all && i < n; i++)
    if (tier[i] != BEST_TIER_HIDDEN)
      all[k++] = &items[i];
  const Stream *b = k ? best_pick_l(all, k, dur, NULL, -1, NULL, langs) : NULL;
  free(all);
  return b ? (int)(b - items) : -1;
}
int srclist_cut(Stream **list, int n, int room, int dur, const BestLangs *langs, int showAll, int asSent, int *hidden) {
  if (hidden)
    *hidden = 0;
  if (n <= room)
    return n;
  Stream *items = *list;
  signed char *tier = malloc(3 * (size_t)n), *res = tier ? tier + n : NULL;
  unsigned char *keep = tier ? (unsigned char *)tier + 2 * (size_t)n : NULL;
  int k = 0;
  for (int i = 0; tier && i < n; i++) {
    tier[i] = tier_of(&items[i], langs, showAll, asSent);
    res[i] = res_class(&items[i]);
  }
  if (tier)
    srclist_keep(tier, res, n, room, best_at(items, tier, n, dur, langs), keep);
  for (int i = 0; i < n; i++)
    if (tier ? keep[i] : i < room) {
      if (k != i)
        items[k] = items[i];
      k++;
    } else if (hidden && tier && tier[i] == BEST_TIER_HIDDEN)
      ++*hidden;
  free(tier);
  Stream *less = realloc(items, (size_t)k * sizeof *less);
  if (less)
    *list = less;
  return k;
}
void srclist_take(SrcList *l, Stream *items, int n, int room, int dur, const BestLangs *langs, int showAll,
                  int asSent) {
  srclist_free(l);
  int all = n;
  n = srclist_cut(&items, n,
                  room > SRCLIST_MAX ? SRCLIST_MAX
                  : room < 1         ? 1
                                     : room,
                  dur, langs, showAll, asSent, &l->cutHidden);
  l->cut = all - n - l->cutHidden;
  l->src = items;
  l->nsrc = n;
  for (int i = 0; i < n; i++)
    l->res[i] = res_class(&items[i]);
  srclist_rows(l, langs, showAll, asSent);
}
void srclist_rows(SrcList *l, const BestLangs *langs, int showAll, int asSent) {
  for (int i = 0; i < l->nsrc; i++)
    l->tier[i] = tier_of(&l->src[i], langs, showAll, asSent);
  l->n = 0;
  for (int t = 0; t < BEST_TIER_HIDDEN; t++)
    for (int i = 0; i < l->nsrc; i++)
      if (l->tier[i] == t)
        l->row[l->n++] = (unsigned char)i;
}
void srclist_share(const SrcList *l, int room, int must, unsigned char *keep) {
  signed char tier[SRCLIST_MAX], res[SRCLIST_MAX];
  for (int i = 0; i < l->n; i++) {
    tier[i] = l->tier[l->row[i]];
    res[i] = l->res[l->row[i]];
  }
  srclist_keep(tier, res, l->n, room, must, keep);
}
void srclist_free(SrcList *l) {
  free(l->src);
  memset(l, 0, sizeof *l);
}
int srclist_pass(const SrcList *l, int g, int i, int filter) {
  int r = src_filter_res(filter);
  return r ? l->res[l->row[i]] == r : filter < 0 || g == filter;
}
int srclist_passing(const SrcList *l, int g, int filter) {
  int n = 0;
  for (int i = 0; i < l->n; i++)
    n += srclist_pass(l, g, i, filter);
  return n;
}
const char *src_res_name(int res) {
  return res == SRC_RES_4K ? "4K" : res == SRC_RES_1080 ? "1080p" : res == SRC_RES_720 ? "720p" : "SD";
}
int src_res_filters(const int found[SRC_RES_N], int filter, int out[SRC_RES_N]) {
  int kinds = 0, n = 0;
  for (int r = SRC_RES_UNKNOWN; r < SRC_RES_N; r++)
    kinds += found[r] > 0;
  for (int r = SRC_RES_4K; r > SRC_RES_UNKNOWN; r--)
    if ((kinds > 1 && found[r]) || src_filter_res(filter) == r)
      out[n++] = SRC_BY_RES + r;
  return n;
}
