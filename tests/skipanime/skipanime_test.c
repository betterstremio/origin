/* The player's own functions (cut out of player.c by run.sh) with made-up answers of the services */
#include "core/json.h"
#include "core/postcredits.h"
#include <assert.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { SK_TIDB, SK_IDB, SK_KITSU, SK_ANI };
static struct {
  char id[80], vid[80];
  const char *type;
  cJSON *meta;
  const cJSON *videos;
  int season, episode;
  struct {
    int pending, sent, nsrc, isEp, se, en, aniEn;
    double quickAt, d;
    struct {
      char url[440];
      int kind, tries;
    } job[3];
    struct {
      int rank;
      struct {
        int has;
        double s, e;
      } g[3];
      PcScenes sc;
    } src[4];
  } sk;
} P;
static int asked;
static int episodic(void) {
  return !strcmp(P.type, "series");
}
static double now_(void) {
  return 100;
}
static void sk_done(void) {}
static void sk_ask(int i) {
  asked = i + 1;
}
#include "player_skipanime.inc"

static void open_(const char *type, const char *id, const char *vid, int se, int ep, const char *meta) {
  cJSON_Delete(P.meta);
  memset(&P, 0, sizeof P);
  P.type = type;
  snprintf(P.id, sizeof P.id, "%s", id);
  snprintf(P.vid, sizeof P.vid, "%s", vid);
  P.season = se;
  P.episode = ep;
  P.meta = cJSON_Parse(meta);
  P.videos = js_arr(P.meta, "videos");
}
static void place(const char *want) {
  char im[24] = "", got[64] = "none";
  int se, ep;
  if (imdb_place(im, &se, &ep))
    snprintf(got, sizeof got, "%s %d %d", im, se, ep);
  if (strcmp(got, want)) {
    printf("FAILED: %s: %s, not %s\n", P.vid, got, want);
    assert(0);
  }
}
/* the opening and the ending taken from AniSkip's answer for a file of d seconds */
static void ani(double d, double s0, double e0, double s2) {
  static const char *J =
      "{\"found\":true,\"results\":["
      "{\"interval\":{\"startTime\":47,\"endTime\":137},\"skipType\":\"op\",\"episodeLength\":1420},"
      "{\"interval\":{\"startTime\":128,\"endTime\":218},\"skipType\":\"op\",\"episodeLength\":1440.2},"
      "{\"interval\":{\"startTime\":200,\"endTime\":290},\"skipType\":\"mixed-op\",\"episodeLength\":1540},"
      "{\"interval\":{\"startTime\":1300,\"endTime\":1390},\"skipType\":\"ed\",\"episodeLength\":1420},"
      "{\"interval\":{\"startTime\":1330,\"endTime\":1420},\"skipType\":\"ed\",\"episodeLength\":1438},"
      "{\"interval\":{\"startTime\":1400,\"endTime\":1500},\"skipType\":\"mixed-ed\",\"episodeLength\":1540}]}";
  cJSON *j = cJSON_Parse(J);
  assert(j);
  P.sk.nsrc = 0;
  P.sk.d = d;
  P.sk.job[0].kind = SK_ANI;
  sk_answer(0, j);
  cJSON_Delete(j);
  assert(P.sk.nsrc == 1);
  double a = P.sk.src[0].g[0].has ? P.sk.src[0].g[0].s : -1, b = P.sk.src[0].g[0].has ? P.sk.src[0].g[0].e : -1,
         c = P.sk.src[0].g[2].has ? P.sk.src[0].g[2].s : -1;
  if (a != s0 || b != e0 || c != s2) {
    printf("FAILED: a file of %.0f s: opening %.0f-%.0f, ending %.0f\n", d, a, b, c);
    assert(0);
  }
}
int main(void) {
  /* an IMDb title, with the numbers of the video's own id */
  open_("series", "tt12", "tt12:2:5", 2, 5, "{}");
  place("tt12 2 5");
  open_("movie", "tt12", "tt12", 0, 0, "{}");
  place("tt12 0 0");
  open_("series", "show:9", "tt12:3:4", 1, 40, "{}");
  place("tt12 3 4");
  /* Kitsu's: what its details say, and nothing when they do not */
  const char *K = "{\"imdb_id\":\"tt2560140\",\"videos\":[{\"id\":\"kitsu:8671:1\",\"season\":1,\"episode\":1,"
                  "\"imdbSeason\":2,\"imdbEpisode\":1},{\"id\":\"kitsu:8671:2\",\"season\":1,\"episode\":2}]}";
  open_("series", "kitsu:8671", "kitsu:8671:1", 1, 1, K);
  place("tt2560140 2 1");
  open_("series", "kitsu:8671", "kitsu:8671:2", 1, 2, K);
  place("none");
  open_("series", "kitsu:1", "kitsu:1:1", 1, 1,
        "{\"videos\":[{\"id\":\"kitsu:1:1\",\"imdbSeason\":1,\"imdbEpisode\":1}]}");
  place("none");
  open_("movie", "kitsu:7", "kitsu:7", 0, 0, "{\"imdb_id\":\"tt77\"}");
  place("tt77 0 0");
  open_("movie", "kitsu:7", "kitsu:7", 0, 0, "{\"imdb_id\":\"ttx\"}");
  place("none");
  /* the times of the file nearest in length, none of another cut's */
  ani(1440, 128, 218, 1330);
  ani(1421, 47, 137, 1300);
  ani(1600, -1, -1, -1);
  ani(0, 47, 137, 1300); /* (its length not known: the first) */
  /* an opening with story under it is for the button alone; such credits are none */
  ani(1540, 200, 290, -1);
  assert(P.sk.src[0].g[0].has == SKIP_BY_HAND);
  ani(1440, 128, 218, 1330);
  assert(P.sk.src[0].g[0].has == 1);
  /* Kitsu's number goes to AniSkip, whatever IMDb calls the episode */
  cJSON *m = cJSON_Parse("{\"data\":[{\"attributes\":{\"externalId\":\"20958\"}}]}");
  P.sk.aniEn = 7;
  P.sk.en = 32;
  P.sk.job[1].kind = SK_KITSU;
  sk_answer(1, m);
  cJSON_Delete(m);
  assert(asked == 2 && P.sk.job[1].kind == SK_ANI && strstr(P.sk.job[1].url, "/skip-times/20958/7?"));
  cJSON_Delete(P.meta);
  puts("anime ids and skip times passed");
  return 0;
}
