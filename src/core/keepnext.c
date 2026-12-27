#include "core/keepnext.h"
#include "core/json.h"
#include "core/upnext.h"
#include <stdlib.h>
#include <string.h>

static int seen(const cJSON *videos, const int *flags, const char *vid) {
  const cJSON *v;
  int k = 0;
  cJSON_ArrayForEach(v, videos) {
    if (!strcmp(js_str(v, "id", ""), vid))
      return flags[k];
    k++;
  }
  return 0;
}
static int before(const KeepFile *a, const KeepFile *b) {
  return a->season != b->season ? a->season < b->season : a->episode < b->episode;
}
/* The library has no place in the show: from the first downloaded episode not seen, else after the last one seen */
static int place_of_files(const cJSON *videos, const int *flags, const KeepFile *files, int n, double *se, double *ep) {
  const KeepFile *next = NULL, *last = NULL;
  for (int i = 0; i < n; i++) {
    const KeepFile *f = &files[i];
    if (f->season <= 0)
      continue;
    if (seen(videos, flags, f->vid))
      last = !last || before(last, f) ? f : last;
    else
      next = !next || before(f, next) ? f : next;
  }
  if (!next && !last)
    return 0;
  *se = next ? next->season : last->season;
  *ep = next ? next->episode - 1 : last->episode;
  return 1;
}
static const KeepFile *file_of(const KeepFile *files, int n, const char *vid) {
  for (int i = 0; i < n; i++)
    if (!strcmp(files[i].vid, vid))
      return &files[i];
  return NULL;
}
/* watched once and being watched again: both the file and the library are part of the way through it */
static int seen_again(const cJSON *lit, const KeepFile *f) {
  const cJSON *st = js_obj(lit, "state");
  double to = js_num(st, "timeOffset", 0);
  return f->position > 0 && !strcmp(js_str(st, "video_id", ""), f->vid) && to > 0 &&
         to <= js_num(st, "duration", 0) * 0.95;
}

int keep_plan(const cJSON *lit, const cJSON *videos, const KeepRule *rule, const KeepFile *files, int nfiles,
              const cJSON *add[KEEP_MAX], int *drop) {
  int nv = cJSON_GetArraySize(videos), n = 0, nadd = 0, done = 0;
  int *flags = calloc(nv ? (size_t)nv : 1, sizeof *flags);
  memset(drop, 0, sizeof *drop * (size_t)nfiles);
  if (!flags)
    return 0;
  sb_watched_map(lit, videos, flags);
  const cJSON *want[KEEP_MAX], *cur = sb_next_place(lit, videos, flags, &done), *v = NULL;
  double se = 0, ep = 0;
  if (cur) {
    se = js_num(cur, "season", 0);
    ep = js_num(cur, "episode", js_num(cur, "number", 0));
    v = done ? NULL : cur; /* (begun and not finished: it is the first of them) */
  }
  if (cur || place_of_files(videos, flags, files, nfiles, &se, &ep))
    while (n < rule->keep && n < KEEP_MAX && (v || (v = sb_next_after(videos, flags, se, ep, rule->now)))) {
      se = js_num(v, "season", 0);
      ep = js_num(v, "episode", js_num(v, "number", 0));
      want[n++] = v;
      v = NULL;
    }
  /* a show that is being streamed is left alone until the player is: its next episode may be streamed too */
  int hold = rule->playing && !(cur && file_of(files, nfiles, js_str(cur, "id", "")));
  for (int i = 0; i < n && !hold; i++) {
    const char *vid = js_str(want[i], "id", "");
    int refused = 0;
    for (int k = 0; k < rule->nrefused; k++)
      refused |= !strcmp(rule->refused[k], vid);
    if (!refused && !file_of(files, nfiles, vid))
      add[nadd++] = want[i];
  }
  for (int i = 0; i < nfiles && !rule->playing; i++) {
    const KeepFile *f = &files[i];
    if (!f->automatic || f->paused)
      continue;
    int watched = seen(videos, flags, f->vid), wanted = 0;
    for (int k = 0; k < n; k++)
      wanted |= !strcmp(js_str(want[k], "id", ""), f->vid);
    /* (not whole yet: of no use once watched, or when the viewer has gone elsewhere in the show or keeps fewer) */
    drop[i] = f->ready ? rule->deleteWatched && watched && !seen_again(lit, f) : watched || (cur && !wanted);
  }
  free(flags);
  return nadd;
}

int keep_try_again(int tries, time_t at, time_t now) {
  static const int hours[] = { 1, 6, 24 };
  if (tries < 1 || tries > (int)(sizeof hours / sizeof *hours))
    return 0;
  return now < at || now - at >= hours[tries - 1] * 3600; /* (a clock set back does not hold it up) */
}
long long keep_spare(long long total) {
  const long long gb = 1000000000, s = total / 20;
  return s < 2 * gb ? 2 * gb : s > 8 * gb ? 8 * gb : s;
}
