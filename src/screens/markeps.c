/* The questions before many episodes are marked at once (see markeps.h). */
#include "screens/markeps.h"
#include "screens/board.h"
#include "screens/confirmcard.h"
#include "screens/detail.h"
#include "core/app.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/upnext.h"
#include "ui/sound.h"
#include "ui/widgets.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static struct {
  Item it; /* the series; videoId: the episode, for what comes before it */
  int season;
} Q;

/* the episodes the question is about, read again for the answer: *ids is the caller's to free, its strings the list's.
 *on: they become watched */
static int find(const cJSON *videos, const char ***ids, int *on) {
  int nv = cJSON_GetArraySize(videos), n = 0;
  int *flags = calloc(nv ? (size_t)nv : 1, sizeof *flags);
  *ids = malloc((nv ? (size_t)nv : 1) * sizeof **ids);
  *on = 1;
  if (flags && *ids) {
    const cJSON *l = lib_get(Q.it.id);
    if (l)
      lib_ep_watched_map(l, videos, flags);
    n = Q.it.videoId[0] ? sb_eps_before(videos, flags, Q.it.videoId, time(NULL), *ids)
                        : sb_eps_season(videos, flags, Q.season, time(NULL), *ids, on);
  }
  free(flags);
  if (!n) {
    free(*ids);
    *ids = NULL;
  }
  return n;
}
static const cJSON *list(void) {
  return js_arr(sb_meta_cached(Q.it.type, Q.it.id), "videos");
}
static void answer(int yes, void *ud) {
  (void)ud;
  const char **ids;
  int on, n = yes ? find(list(), &ids, &on) : 0;
  if (!n)
    return;
  sound_play(SND_TOGGLE);
  lib_mark_eps(&Q.it, list(), ids, n, on);
  free(ids);
  app_refresh_boards();
  if (SCR == SCR_DETAIL)
    detail_refresh_watched();
  toast(T(on ? "Marked as watched" : "Marked as unwatched"), 1800, NULL);
}
void markeps_earlier(const Item *ep) {
  if (!ep->videoId[0] || !lib_item_is_ep(ep) || !lib_is_marked_watched(ep))
    return;
  Q.it = *ep;
  const char **ids;
  int on, n = find(list(), &ids, &on);
  if (!n)
    return;
  free(ids);
  char num[16], body[400];
  snprintf(num, sizeof num, "%d", n);
  snprintf(body, sizeof body, "%s", T1("Earlier episodes not marked as watched: {n}", "n", num));
  confirm_show(T("Mark the earlier episodes too?"), body, T("Mark them too"), T("Only this one"), answer, NULL);
}
void markeps_season(const Item *it, int season) {
  Q.it = *it;
  Q.it.videoId[0] = 0;
  Q.season = season;
  const char **ids;
  int on, n = find(list(), &ids, &on);
  if (!n) /* nothing of it has aired */
    return;
  free(ids);
  char num[16], title[120];
  snprintf(num, sizeof num, "%d", season);
  snprintf(title, sizeof title, "%s", season > 0 ? T1("Season {n}", "n", num) : T("Specials"));
  confirm_show(title,
               T(on ? "Mark all the aired episodes of this season as watched?"
                    : "Mark all the episodes of this season as unwatched?"),
               T(on ? "Mark as watched" : "Mark as unwatched"), T("Cancel"), answer, NULL);
}
