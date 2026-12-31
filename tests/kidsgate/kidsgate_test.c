/* core/kidsgate.c with TMDB, the disk and the clock played by the test. */
#include "core/kidsgate.h"
#include "core/json.h"
#include "core/rating.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int fails, checks;
#define CHECK(c, what)                               \
  do {                                               \
    checks++;                                        \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)

/* ---- the world around it ---- */
static int kids = 1, limit = 7, live, key = 1, libMoved;
static unsigned serial = 1;
static double now = 100;
int device_kids_active(void) {
  return kids;
}
int device_kids_limit(void) {
  return kids ? limit : -1;
}
int device_kids_live(void) {
  return kids && live;
}
int tmdb_has_key(void) {
  return key;
}
unsigned store_serial(void) {
  return serial;
}
double app_now(void) {
  return now;
}
const char *i18n_lang(void) {
  return "en";
}
void lib_invalidate(void) {
  libMoved++;
}
static char *disk;
static size_t diskN;
static int writes;
unsigned char *cache_read(const char *k, int maxAge, size_t *len) {
  (void)maxAge;
  *len = 0;
  if (!disk || strncmp(k, "kidsratings", 11))
    return NULL;
  unsigned char *p = malloc(diskN);
  if (!p)
    return NULL;
  memcpy(p, disk, diskN);
  *len = diskN;
  return p;
}
void cache_write(const char *k, const unsigned char *data, size_t len) {
  (void)k;
  free(disk);
  disk = malloc(len + 1);
  if (!disk)
    exit(2);
  memcpy(disk, data, len);
  disk[len] = 0;
  diskN = len;
  writes++;
}
/* TMDB: tt1..tt99 rated by the number's last digit (0 to 9), tt1xx 17, tt2xx none, tt3xx no answer */
static struct {
  char type[8], id[16];
  RatingCb cb;
  void *ud;
} q[64];
static int nq, most, asked, hold;
static char lastAsked[16];
void rating_get_local(const char *type, const char *id, RatingCb cb, void *ud) {
  snprintf(q[nq].type, sizeof q[nq].type, "%s", type);
  snprintf(q[nq].id, sizeof q[nq].id, "%s", id);
  snprintf(lastAsked, sizeof lastAsked, "%s", id);
  q[nq].cb = cb;
  q[nq++].ud = ud;
  asked++;
  if (nq > most)
    most = nq;
}
static void reply(int i) {
  int n = atoi(q[i].id + 2);
  Rating r;
  memset(&r, 0, sizeof r);
  r.answered = n < 300;
  if (n < 200) {
    r.certified = 1;
    r.certifiedAge = n < 100 ? n % 10 : 17;
  }
  if (r.answered) {
    snprintf(r.title, sizeof r.title, "TMDB %d", n);
    snprintf(r.poster, sizeof r.poster, "/p%d.jpg", n);
    snprintf(r.backdrop, sizeof r.backdrop, "/b%d.jpg", n);
    snprintf(r.year, sizeof r.year, "1999");
  }
  RatingCb cb = q[i].cb;
  void *ud = q[i].ud;
  memmove(&q[i], &q[i + 1], (size_t)(--nq - i) * sizeof *q);
  cb(&r, ud);
}
static void run(int frames) { /* frames of the app, every question answered in the next one */
  while (frames--) {
    now += 0.02;
    kg_tick();
    while (nq && !hold)
      reply(0);
  }
}

/* ---- lists ---- */
static ItemList *list(const char *ids) { /* "1 12 s5 c1": films, s a series, c a channel, x another kind */
  ItemList *l = calloc(1, sizeof *l);
  l->items = calloc(64, sizeof *l->items);
  char b[400], *save = NULL;
  snprintf(b, sizeof b, "%s", ids);
  for (char *t = strtok_r(b, " ", &save); t; t = strtok_r(NULL, " ", &save)) {
    Item *it = &l->items[l->n++];
    int k = *t == 's' || *t == 'c' || *t == 'x';
    snprintf(it->type, sizeof it->type, "%s", *t == 's' ? "series" : *t == 'c' ? "tv" : *t == 'x' ? "other" : "movie");
    snprintf(it->id, sizeof it->id, *t == 'c' ? "chan:%s" : "tt%s", t + k);
    snprintf(it->name, sizeof it->name, "Addon name");
    snprintf(it->poster, sizeof it->poster, "http://addon/x.jpg");
    snprintf(it->description, sizeof it->description, "Addon words");
  }
  l->total = l->n;
  return l;
}
static void drop(ItemList *l) {
  if (l)
    free(l->items);
  free(l);
}
static char got[400], order[64];
static int calls;
static int looked;
static void took(ItemList *l, void *ud) {
  calls++;
  looked = l ? l->total : -1;
  got[0] = 0;
  if (ud)
    strncat(order, (const char *)ud, sizeof order - strlen(order) - 1);
  for (int i = 0; l && i < l->n; i++)
    snprintf(got + strlen(got), sizeof got - strlen(got), "%s%s", i ? " " : "", l->items[i].id);
  if (l && l->n && !strncmp(l->items[0].id, "tt", 2))
    CHECK(!strncmp(l->items[0].name, "TMDB ", 5) && strstr(l->items[0].poster, "image.tmdb.org") &&
              !l->items[0].description[0],
          "the name and the picture are TMDB's");
  drop(l);
}
static void took_quiet(ItemList *l, void *ud) {
  (void)ud;
  took(l, NULL);
}
static int place(void *ud) {
  return *(int *)ud;
}
static void profile(int on) {
  kids = on;
  serial++;
  kg_tick();
}

int main(void) {
  /* the check */
  CHECK(kg_on() && kg_state("movie", "tt5") == -1, "a title nobody asked about is not known");
  CHECK(kg_state("other", "tt5") == 0 && kg_state("movie", "kitsu:5") == 0 && kg_state("movie", "tt5x") == 0 &&
            kg_state("tv", "chan:1") == 0 && kg_state("movie", "") == 0 && kg_state(NULL, "tt5") == 0,
        "what cannot be rated is never shown");
  kg_list(list("1 12 s5 108 201 7 x3 c1 9 301"), 0, took, NULL);
  CHECK(!calls, "it waits for the certificates");
  run(8);
  CHECK(calls == 1 && !strcmp(got, "tt1 tt12 tt5 tt7"), "only what the age allows, in its order");
  CHECK(most <= 4, "no more than four questions at once");
  CHECK(kg_state("movie", "tt9") == 0 && kg_state("movie", "tt201") == 0 && kg_state("movie", "tt301") == -1,
        "over it, without a certificate, without an answer");
  CHECK(kg_state("movie", "tt5") == -1 && kg_state("series", "tt5") == 1,
        "a film is not the series of the same number");
  int before = asked;
  kg_list(list("1 12 s5 108 201 7"), 0, took, NULL);
  CHECK(calls == 2 && asked == before && !strcmp(got, "tt1 tt12 tt5 tt7"), "known titles: at once, nothing asked");
  kg_list(NULL, 0, took, NULL);
  CHECK(calls == 3, "a source that did not answer is passed on");

  /* enough of a long list */
  before = asked;
  kg_list(list("21 22 23 24 25 26 27 31 32 33 34 35 36 37 41 42 43 44"), 3, took, NULL);
  run(8);
  CHECK(calls == 4 && !strcmp(got, "tt21 tt22 tt23"), "it stops when there is enough");
  CHECK(looked == 3, "and says how far it went: the rest can still be given");
  CHECK(asked - before <= 8, "and does not ask about all of it");

  /* a video */
  CHECK(kg_video("movie", "tt1", "tt1") && kg_video("series", "tt5", "tt5:1:2"), "a title that may be shown plays");
  CHECK(!kg_video("movie", "tt1", "tt9") && !kg_video("series", "tt5", "tt9:1:2") && !kg_video("movie", "tt9", "tt9") &&
            !kg_video("movie", "tt77777", "tt77777") && !kg_video("tv", "chan:1", "chan:1") &&
            !kg_video("movie", "tt1", NULL),
        "another title's video, one over the age, one nobody rated, a channel: they do not");

  /* the ceiling moves */
  unsigned v = kg_version();
  limit = 0;
  serial++;
  CHECK(kg_state("movie", "tt1") == 0 && kg_version() != v,
        "a lower ceiling holds at once, and the lists are made again");
  limit = 7;
  live = 1;
  serial++;
  CHECK(kg_state("tv", "chan:1") == 1 && kg_video("tv", "chan:1", "chan:1"), "Live TV when the parent allows it");
  CHECK(!kg_state("tv", "yt_id:UC1") && !kg_video("tv", "yt_id:UC1", "yt_id:UC1") && !kg_state("tv", "yt:abc") &&
            !kg_state("channel", "yt_id:UC1") && !kg_video("channel", "yt_id:UC1", "abc") &&
            !kg_state("YouTube", "yt:abc") && !kg_state("movie", "yt:abc") && !kg_video("movie", "yt:abc", "yt:abc"),
        "but no video site's channel or video, whatever type it is given");
  live = 0;
  serial++;
  CHECK(kg_state("tv", "chan:1") == 0, "and not when it is taken back");

  /* the lists made on the device */
  ItemList *l = list("1 51 59 7");
  int moved = libMoved;
  kg_now(l);
  CHECK(l->n == 2 && !strcmp(l->items[1].id, "tt7"), "what is known goes at once, the rest is absent");
  drop(l);
  run(6);
  CHECK(libMoved > moved, "whoever drew it is told");
  l = list("1 51 59 7");
  moved = libMoved;
  kg_now(l);
  CHECK(l->n == 3 && !strcmp(l->items[1].id, "tt51"), "and finds the title that may be shown");
  drop(l);
  run(6);
  CHECK(libMoved == moved, "it comes to rest");

  /* no answer: absent, asked again after a while */
  l = list("302");
  before = asked;
  kg_now(l);
  drop(l);
  run(10);
  CHECK(asked == before + 1 && kg_state("movie", "tt302") == -1, "no answer: not shown, and not asked again at once");
  moved = libMoved;
  now += 61;
  run(2);
  CHECK(libMoved > moved, "a minute later the lists are made again");
  l = list("303"); /* (and nobody answers about the next one either) */
  kg_now(l);
  drop(l);
  run(2);
  moved = libMoved;
  now += 61;
  run(2);
  CHECK(libMoved == moved, "still nobody: not again after a minute");
  now += 61;
  run(2);
  CHECK(libMoved > moved, "but after two");
  hold = 1;
  kg_list(list("1 61 62 63 64 65"), 0, took, NULL);
  before = calls;
  run(3);
  CHECK(calls == before, "slow answers");
  now += 21;
  run(2);
  CHECK(calls == before + 1 && !strcmp(got, "tt1"), "a list does not wait for ever: it goes with what is known");
  hold = 0;
  while (nq)
    reply(0);
  CHECK(kg_state("movie", "tt61") == -1, "an answer that comes too late is not taken for another question's");

  /* first come, first served; what the child typed goes first */
  hold = 1;
  order[0] = 0;
  kg_list(list("71"), 0, took, "a");
  kg_list(list("72"), 0, took, "b");
  kg_list_first(list("73"), 0, took, "c");
  run(1);
  hold = 0;
  run(5);
  CHECK(!strcmp(order, "cab"), "a search goes ahead of the rows");
  /* the page on screen before one that was left, and nothing for one that is made again */
  hold = 1;
  static int far = 9, near = 2, gone = 3;
  kg_list_by(list("13 14 15 16"), 0, took_quiet, &far, place);
  kg_list_by(list("45 46"), 0, took_quiet, &gone, place);
  kg_list_by(list("52 53"), 0, took_quiet, &near, place);
  run(1);
  CHECK(nq == 4 && !strcmp(q[0].id, "tt52") && !strcmp(q[1].id, "tt53") && !strcmp(q[2].id, "tt45") &&
            !strcmp(q[3].id, "tt46"),
        "the nearest row's titles first, then the next's");
  gone = -1;
  before = calls;
  run(1);
  CHECK(calls == before + 1 && !got[0], "a row nobody waits for is given back empty, and nothing is asked for it");
  hold = 0;
  run(8);
  CHECK(calls == before + 3, "the others have their answer");
  /* a long My List leaves room for the rows, but not for the title just opened */
  l = list("83 84 85 86 87");
  hold = 1;
  kg_now(l);
  drop(l);
  kg_list(list("91 92 93"), 0, took, NULL);
  run(1);
  CHECK(nq == 4 && !strcmp(q[0].id, "tt83") && !strcmp(q[1].id, "tt84") && !strcmp(q[2].id, "tt91") &&
            !strcmp(q[3].id, "tt92"),
        "half of the questions are the rows'");
  kg_want("movie", "tt95");
  reply(3);
  run(1);
  CHECK(!strcmp(lastAsked, "tt95"), "the title just opened goes ahead of both");
  hold = 0;
  run(10);
  hold = 1;
  kg_list_first(list("74 1"), 0, took, NULL);
  run(1);
  kg_search_new();
  run(2);
  CHECK(!got[0], "the last search is given back empty");
  hold = 0;
  run(4);

  /* a title's details */
  cJSON *m =
      cJSON_Parse("{\"name\":\"Addon\",\"poster\":\"http://addon/p\",\"logo\":\"http://addon/l\",\"trailers\":[1],"
                  "\"links\":[{\"url\":\"http://x\"}],\"website\":\"http://x\",\"videos\":[{\"id\":\"tt5:1:1\","
                  "\"streams\":[{\"url\":\"http://x\"}]},{\"id\":\"tt9:1:1\"}]}");
  CHECK(kg_meta(m, "series", "tt5") && !strcmp(js_str(m, "name", ""), "TMDB 5") &&
            strstr(js_str(m, "poster", ""), "image.tmdb.org") && !cJSON_GetObjectItem(m, "logo") &&
            !cJSON_GetObjectItem(m, "trailers") && !cJSON_GetObjectItem(m, "links") &&
            !cJSON_GetObjectItem(m, "website"),
        "TMDB's name and pictures, no trailers, no links");
  CHECK(cJSON_GetArraySize(js_arr(m, "videos")) == 1 &&
            !cJSON_GetObjectItem(cJSON_GetArrayItem(js_arr(m, "videos"), 0), "streams"),
        "its own episodes only, without the streams an addon put in them");
  CHECK(!kg_meta(m, "movie", "tt9") && !kg_meta(m, "movie", "tt88888"), "a title that may not be shown has none");
  cJSON_Delete(m);
  CHECK(kg_known_name("TMDB 5") && !kg_known_name("TMDB 9") && !kg_known_name("Addon name"), "the names it may say");

  /* the profile ends with a list under way */
  hold = 1;
  kg_list(list("1 81 82"), 0, took, NULL);
  run(1);
  before = calls;
  profile(0);
  CHECK(calls == before + 1 && !got[0], "a list from before is given back empty, not unfiltered");
  hold = 0;
  while (nq)
    reply(0);
  CHECK(!kg_on() && kg_state("movie", "tt9") == 1 && kg_video("other", "x", "y") && kg_version(),
        "no Kids profile: no gate");
  l = list("9 201 x1");
  l->items[0].name[0] = 'Z';
  kg_now(l);
  CHECK(l->n == 3 && l->items[0].name[0] == 'Z', "nor is a list touched");
  drop(l);
  CHECK(writes > 0 && disk, "what was learned is on disk");

  /* another start: from disk, nothing asked */
  before = asked;
  profile(1);
  kg_list(list("1 12 s5 108 201 7 9"), 0, took, NULL);
  CHECK(asked == before && !strcmp(got, "tt1 tt12 tt5 tt7"), "the next start fills its rows from disk");
  CHECK(!strstr(disk, "tt302"), "what nobody answered is not kept");
  profile(0);

  /* certificates that are due, and nobody to ask: they hold, and are asked for again a minute later */
  char due[200];
  long month = (long)time(NULL) - 31L * 86400;
  int dn = snprintf(due, sizeof due,
                    "m tt310 5 %ld 1999\t/p.jpg\t\tTMDB 310\nm tt311 17 %ld 1999\t/p.jpg\t\tTMDB 311\n", month, month);
  cache_write("kidsratings1:en", (unsigned char *)due, (size_t)dn);
  profile(1);
  before = asked;
  l = list("310 311 312");
  kg_now(l);
  drop(l);
  run(10);
  CHECK(asked == before + 3 && kg_state("movie", "tt310") == 1 && kg_state("movie", "tt311") == 0 &&
            kg_state("movie", "tt312") == -1,
        "an old certificate holds while nobody can be asked");
  run(10);
  CHECK(asked == before + 3, "and is not asked for at once again");
  kg_flush();
  CHECK(strstr(disk, "tt310 5") && strstr(disk, "tt311 17"), "it stays on disk");
  profile(0);

  /* a file from elsewhere: ages, ids and dates that are none are not taken */
  char f[600];
  long t = (long)time(NULL);
  int n =
      snprintf(f, sizeof f,
               "m tt901 5 %ld 1999\t/p.jpg\t\tTMDB 901\nm tt902 5 %ld 1999\t/p.jpg\t\tOld\nm tt903 -9 %ld -\t\t\tOdd\n"
               "m kitsu:1 5 %ld -\t\t\tId\nm tt904 5\nm tt905 99 %ld -\t\t\tAge\nm tt906 5 %ld -\t\t\tAhead\n"
               "z tt907 5 %ld -\t\t\tKind\nm tt908 5 %ld -\t\t\t",
               t, t - 40L * 86400, t, t, t, t + 10L * 86400, t, t);
  cache_write("kidsratings1:en", (unsigned char *)f, (size_t)n);
  profile(1);
  CHECK(kg_state("movie", "tt901") == 1, "a fresh certificate");
  CHECK(kg_state("movie", "tt902") == -1 && kg_state("movie", "tt906") == -1,
        "an old one, or one from the future, is asked again");
  CHECK(kg_state("movie", "tt903") == -1 && kg_state("movie", "tt904") == -1 && kg_state("movie", "tt905") == -1 &&
            kg_state("movie", "tt907") == -1,
        "lines that say nothing readable");
  CHECK(kg_state("movie", "tt908") != 1, "one without a name is not shown");

  /* TMDB answers nothing: said, and Try again asks at once */
  CHECK(!kg_down(), "titles were answered");
  kg_list(list("311 312 313 314 315"), 0, took, NULL);
  run(10);
  CHECK(kg_down() && !*got, "none answered: said");
  before = asked;
  kg_list(list("311 312"), 0, took, NULL);
  run(5);
  CHECK(asked == before, "not asked again by itself so soon");
  kg_again();
  CHECK(!kg_down(), "tried again: not said until it fails again");
  kg_list(list("311 312"), 0, took, NULL);
  run(5);
  CHECK(asked == before + 2 && kg_down(), "asked again at once");
  kg_list(list("316 5"), 0, took, NULL);
  run(5);
  CHECK(!kg_down() && !strcmp(got, "tt5"), "one is answered: no longer said");

  /* no key */
  key = 0;
  before = asked;
  CHECK(kg_no_key(), "no key: said");
  kg_list(list("3000001 901"), 0, took, NULL);
  run(3);
  CHECK(asked == before && !strcmp(got, "tt901"), "only what is known already, and nothing waits");
  key = 1;

  /* a very long list of titles: never more than are remembered, and it comes to rest */
  for (int k = 0; k < 40; k++) {
    l = list("1");
    l->n = 0;
    for (int i = 0; i < 60; i++) {
      snprintf(l->items[i].type, sizeof l->items[i].type, "movie");
      snprintf(l->items[i].id, sizeof l->items[i].id, "tt%d", 100000 + k * 60 + i);
      l->n++;
    }
    kg_now(l);
    drop(l);
    run(20);
  }
  kg_flush();
  int lines = 0;
  for (size_t i = 0; i < diskN; i++)
    lines += disk[i] == '\n';
  CHECK(lines <= 2048 && diskN < 1024 * 1024, "the file is bounded");
  before = asked;
  run(200);
  CHECK(asked == before, "nothing is asked for ever");
  free(disk);
  printf("kidsgate: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}
