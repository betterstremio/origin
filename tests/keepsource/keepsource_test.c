/* Which stream of an episode goes on with the source the viewer chose for the series, or with the episode before's. */
#include "core/best.h"
#include "core/relname.h"
#include "core/stremio.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static struct {
  const char *type, *id, *vid;
  Stream previousEpisode, standIn;
  StreamTags chosenAs;
  int chosen;
} P = { .id = "tt1" };
static Stream chosen, last, own; /* what is remembered: for the series, for the episode before, for this one */
static int series_type(void) {
  return 1;
}
int sb_resume_stream(const char *id, const char *vid, Stream *out) {
  const Stream *s = !strcmp(vid, SB_SERIES_SOURCE) ? &chosen : !strcmp(vid, P.vid) ? &own : &last;
  (void)id;
  if (s->url[0])
    *out = *s;
  return s->url[0] != 0;
}
/* what best.c takes from the rest of the app */
const char *T(const char *en) {
  return en;
}
const char *T1(const char *en, const char *k, const char *v) {
  (void)k;
  (void)v;
  return en;
}
const TvCaps *best_caps(void) {
  static const TvCaps tv = { .maxRes = 2160 };
  return &tv;
}
double best_net_mbps(void) {
  return 0;
}
static char wants[4], asked[4]; /* the viewer's own language; the one the next choice is asked for */
void audiolang_langs(const char *type, const char *id, BestLangs *out) {
  (void)type;
  (void)id;
  memset(out, 0, sizeof *out);
  snprintf(out->pri, sizeof out->pri, "%s", wants);
}
void best_go_on_in(const char *vid, const char *lang, int multi) {
  (void)vid;
  (void)multi;
  snprintf(asked, sizeof asked, "%s", lang);
}
#include "source.inc"
static int prev_episode(char *out, size_t cap) {
  snprintf(out, cap, "tt1:before");
  return 1;
}

static Stream st(const char *url, const char *addon, const char *title, const char *binge) {
  Stream s;
  memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", url);
  snprintf(s.addon, sizeof s.addon, "%s", addon);
  snprintf(s.title, sizeof s.title, "%s", title);
  snprintf(s.binge, sizeof s.binge, "%s", binge);
  return s;
}
static int fails;
/* the language a series goes on in, after a source with this title was chosen by hand */
static void goes_on_in(const char *title, const char *mine, const char *want) {
  chosen = st("https://d/60", "Torr", title, "");
  snprintf(wants, sizeof wants, "%s", mine);
  asked[0] = 0;
  series_source(NULL);
  int ok = !strcmp(asked, want);
  printf("%s %s, for %s: %s\n", ok ? "ok  " : "FAIL", title, *mine ? mine : "any", *asked ? asked : "none");
  fails += !ok;
}
/* the first of the best ones, as best.c takes it; -1 none */
static void takes(const char *what, const Stream *l, int n, int want, int level) {
  int at = -1, top = 0;
  for (int i = 0; i < n; i++) {
    int m = next_release(&l[i]);
    if (m > top) {
      top = m;
      at = i;
    }
  }
  int ok = at == want && top == level;
  printf("%s %s: stream %d, %d\n", ok ? "ok  " : "FAIL", what, at, top);
  fails += !ok;
}
#define N(l) (int)(sizeof l / sizeof *l)
#define ES "\xf0\x9f\x87\xaa\xf0\x9f\x87\xb8" /* the flag of Spain */

int main(void) {
  P.vid = "tt1:2:1";
  /* the next season is a torrent of its own */
  chosen = st("https://d/1", "Torr", "Show S01 1080p WEB-DL DDP5.1 GRP " ES, "torr|a");
  Stream s2[] = {
    st("https://d/20", "Torr", "Show S02 2160p WEB-DL Other", "torr|b"),
    st("https://d/21", "Torr", "Show S02 1080p WEB-DL Third", "torr|c"),
    st("https://d/22", "Else", "Show S02 1080p WEB-DL Fourth " ES, "else|d"),
    st("https://d/23", "Torr", "Show S02 1080p BluRay Fifth " ES, "torr|e"),
    st("p2p://24", "Torr", "Show S02 1080p WEB-DL Sixth " ES "\n\xf0\x9f\x91\xa4 2", "torr|f"),
    st("https://d/25", "Torr", "Show S02 1080p WEB-DL Seventh " ES, "torr|g"),
    st("https://d/26", "Torr", "Show S02 1080p WEB-DL Eighth " ES, "torr|h"),
  };
  s2[4].p2p = 1;
  Stream before = chosen;
  series_source(&before);
  takes("another season: the same addon, resolution, kind and language", s2, N(s2), 5, 2);
  /* the episode after goes on with that one, not with the first that is as good */
  before = st("https://d/16", "Torr", "Show S02 1080p WEB-DL Eighth " ES, "torr|h");
  series_source(&before);
  takes("then its stand-in's release before others as good", s2, N(s2), 6, 3);
  last = before;
  series_source(NULL);
  takes("also from the title's page", s2, N(s2), 6, 3);
  /* the chosen release is there again */
  Stream back[] = { s2[6], st("https://d/3", "Torr", "Show S01 1080p WEB-DL DDP5.1 GRP " ES, "torr|a") };
  takes("the chosen one comes back before the stand-in", back, N(back), 1, 4);
  /* a stand-in that is not as good, nothing like the chosen one there */
  before = st("https://d/4", "Else", "Show S01 720p WEB-DL Fill", "else|x");
  series_source(&before);
  Stream left[] = { s2[0], st("https://d/5", "Else", "Show S01 720p WEB-DL Fill", "else|x") };
  takes("a stand-in's group, when nothing goes on with the chosen", left, N(left), 1, 1);
  takes("one as good as the chosen before that stand-in", (Stream[]){ left[1], s2[5] }, 2, 1, 2);
  /* its release is there, but the debrid service has still to fetch it: a ready one may go first */
  Stream wait = back[1];
  wait.cache = STREAM_CACHE_PENDING;
  takes("the chosen release, not ready yet", &wait, 1, 0, 1);
  /* few seeds count for P2P alone: a debrid link names them too */
  memset(&last, 0, sizeof last);
  before = chosen;
  series_source(&before);
  Stream few = st("https://d/40", "Torr", "Show S02 1080p WEB-DL Sixth " ES "\n\xf0\x9f\x91\xa4 3", "torr|f");
  takes("a debrid link with few seeds in its name", &few, 1, 0, 2);
  few.p2p = 1;
  takes("a P2P one with as few", &few, 1, -1, 0);
  /* the addon's group is not enough for a stream in other languages only */
  Stream en = st("https://d/50", "Torr", "Show S01 1080p WEB-DL Dub \xf0\x9f\x87\xac\xf0\x9f\x87\xa7", "torr|a");
  Stream both = st("https://d/51", "Torr", "Show S01 1080p WEB-DL Dub \xf0\x9f\x87\xac\xf0\x9f\x87\xa7 " ES, "torr|a");
  Stream none = st("https://d/52", "Torr", "Show S01 1080p WEB-DL Dub", "torr|a");
  takes("the group, in another language", &en, 1, -1, 0);
  takes("the group, in the chosen language and another", (Stream[]){ en, both }, 2, 1, 1);
  takes("the group, with no language said", (Stream[]){ en, none }, 2, 1, 1);
  takes("the group, in the chosen language", (Stream[]){ en, both, none, back[1] }, 4, 3, 4);
  before = en;
  series_source(&before);
  takes("not after an episode that played in it either", &en, 1, -1, 0);
  /* played here before: that very stream */
  own = chosen;
  takes("the episode it was chosen in", &chosen, 1, 0, 6);
  goes_on_in("Show S01E01 720p HDTV Castellano", "eng", "spa");
  goes_on_in("Show S01E01 720p HDTV " ES, "spa", "spa");
  goes_on_in("Show S01E01 720p HDTV " ES, "", "spa");
  goes_on_in("Show S01E01 720p English Castellano", "spa", "spa");
  goes_on_in("Show S01E01 720p French Castellano", "eng", ""); /* (which of the two is not known) */
  goes_on_in("Show S01E01 720p MULTI Castellano", "eng", "");
  goes_on_in("Show S01E01 720p WEB-DL", "spa", "");
  /* nothing chosen: as ever */
  memset(&chosen, 0, sizeof chosen);
  P.chosen = 0;
  before = st("https://d/6", "Torr", "Show S01 1080p WEB-DL GRP " ES, "torr|a");
  series_source(&before);
  takes("nothing chosen: one as good is no reason", s2, N(s2), -1, 0);
  takes("nothing chosen: the same group, likely", back, N(back), 1, 1);
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
