/* The phone's download queue over a made-up server: a film saved whole, resumed after a stop, a list that cannot be
   read left alone, each profile's downloads kept to itself and gone with it, the source picked for an episode, what
   fails tried again by itself, and what an account leaves behind. */
#include "core/downloads.h"
#include "core/app.h"
#include "core/audiolang.h"
#include "core/best.h"
#include "core/json.h"
#include "core/net.h"
#include "core/prof.h"
#include "core/stprof.h"
#include "core/store.h"
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static int fails;
#define CHECK(c, what)                               \
  do {                                               \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)

/* ---- what the queue stands on ---- */
static const char *dir;
static int profile, profiles[8], nprofiles, away, status, statusAsks, titleAsked, sourceAsks;
static long long made = 100;
static Stream offered[60];
static int noffered, noNetwork, leaves, jobRuns;
static StreamsMissed missed;
static double freeGb = 50;
int statvfs(const char *path, struct statvfs *fs) { /* (named made_up_disk: run.sh) */
  memset(fs, 0, sizeof *fs);
  fs->f_frsize = 1000;
  fs->f_bavail = freeGb * 1e6;
  return 0;
}
int form_touch(void) {
  return 1;
}
const char *store_data_dir(void) {
  return dir;
}
const char *store_get(const char *k, const char *d) {
  return d;
}
void store_set(const char *k, const char *v) {}
int sb_signed_in(void) {
  return 1;
}
int acct_is_nuvio(void) {
  return 0;
}
static const char *user = "u1";
const char *sb_user_id(void) {
  return user;
}
const char *sb_user_email(void) {
  return "";
}
int sp_current(void) {
  return profile;
}
int sp_local_only(void) {
  return profile > SP_MAIN;
}
long long sp_made(int id) {
  return made;
}
int prof_count(void) {
  return nprofiles;
}
int prof_get(int i, NvProfile *o) {
  if (i >= nprofiles)
    return 0;
  memset(o, 0, sizeof *o);
  o->index = profiles[i];
  return 1;
}
int app_away(void) {
  return away;
}
int plat_download_network(int wifi) {
  return !noNetwork;
}
int plat_download_leave(void) {
  leaves++;
  return 1;
}
const StreamsMissed *sb_streams_missed(void) {
  return &missed;
}
int plat_download_status(int progress, int visible) {
  statusAsks++;
  status = progress;
  return jobRuns;
}
int sb_stream_is_limit(const Stream *s) {
  return !strcmp(s->name, "limit");
}
void audiolang_langs(const char *type, const char *id, BestLangs *l) {
  memset(l, 0, sizeof *l);
}
int best_src_tier(const Stream *s, const BestLangs *l, int x) {
  return 0;
}
enum { DL_IDLE = -2, DL_NO_NETWORK = -3 }; /* (plat.h has them for Android only) */
static int linkDown; /* 1: the internet is gone, 2: and no host is known that could tell */
int net_link_ask(const char *but, NetCb cb, void *ud) {
  if (linkDown < 2)
    cb(linkDown ? 0 : 200, NULL, 0, ud);
  return linkDown < 2;
}
int best_dur(const cJSON *m, const char *type) {
  return 45;
}
void best_stream_info(const Stream *s, char *out, size_t cap) {
  snprintf(out, cap, "%s", s->name);
}
const char *best_res_of(const char *l) {
  return strstr(l, "4K") ? "4K" : strstr(l, "1080p") ? "1080p" : "";
}
/* this device plays 1080p at most, and no AV1; a later one wins */
const Stream *best_pick_l(const Stream *const *list, int n, double dur, const TvCaps *c, double mbps, BestRate *out,
                          const BestLangs *langs) {
  const Stream *pick = NULL;
  for (int i = 0; i < n; i++)
    if (!strstr(list[i]->name, "4K"))
      pick = list[i];
  if (pick)
    out->noPicture = strstr(pick->name, "AV1") != NULL, out->sized = strstr(pick->name, "PB") != NULL,
    out->need = 1e15 * 8 / 1e6 / (dur * 60); /* (as its text says) */
  return pick;
}
/* a title's own links are only known once its details are in memory */
void sb_meta(const char *type, const char *id, void (*cb)(cJSON *, void *), void *ud) {
  titleAsked = 1;
  cb(NULL, ud);
}
unsigned sb_streams_ex(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, StreamAnsCb ans,
                       void *ud) {
  StreamGroup g = { 0 };
  sourceAsks++;
  g.n = !titleAsked ? 0 : !ans && noffered > 40 ? 40 : noffered;
  g.items = calloc(60, sizeof(Stream));
  memcpy(g.items, offered, sizeof offered);
  part(&g, 0, ud);
  done(1, ud);
  return 1;
}
unsigned sb_streams(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, void *ud) {
  return sb_streams_ex(type, vid, part, done, NULL, ud);
}

/* ---- the server: a Matroska file of SIZE bytes, with ranges and an ETag; it stops after "cut" bytes when set, once
   when "cutOnce" is. A link with "dead" in it is gone, one with "expired" refused ---- */
enum { SIZE = 200000 };
static int slow; /* milliseconds for each 1000 bytes */
static int cut, cutOnce, lastFrom, busy, hits, begins;
static const char *etag = "\"v1\"", *modified = "", *magicBytes;
static int magicAt188;
static char lastUrl[64];
static unsigned char byte_at(int i) {
  static const unsigned char magic[] = { 0x1a, 0x45, 0xdf, 0xa3 };
  return i < 4 ? magic[i] : (unsigned char)(i * 7 + i / 251);
}
int net_pipe_sync(const char *url, const char *headers, int head, NetHdrSink hs, NetSink sink, void *ud, int stall) {
  char line[128];
  const char *r = strstr(headers, "Range: bytes=");
  const char *ir = strstr(headers, "If-Range: "), *version = etag[0] == '"' ? etag : modified;
  int from = r && ir && !strcmp(ir + 10, version) ? atoi(r + 13) : 0, sent = 0;
  lastFrom = from;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  hits++;
  begins += !from;
  if (strstr(url, "dead") || strstr(url, "expired")) {
    hs(strstr(url, "dead") ? "HTTP/1.1 404 Not Found\r\n" : "HTTP/1.1 403 Forbidden\r\n", ud);
    sink((const unsigned char *)"gone", 4, ud);
    return strstr(url, "dead") ? 404 : 403;
  }
  if (linkDown)
    return 0;
  if (busy) {
    hs("HTTP/1.1 503 Service Unavailable\r\n", ud);
    hs("Content-Type: text/html\r\n", ud);
    sink((const unsigned char *)"<html>busy</html>", 17, ud);
    return 503;
  }
  hs(from ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n", ud);
  hs("Content-Type: video/x-matroska\r\n", ud);
  hs("Date: Mon, 01 Jan 2024 00:10:00 GMT\r\n", ud);
  if (etag[0]) {
    snprintf(line, sizeof line, "ETag: %s\r\n", etag);
    hs(line, ud);
  }
  if (modified[0]) {
    snprintf(line, sizeof line, "Last-Modified: %s\r\n", modified);
    hs(line, ud);
  }
  snprintf(line, sizeof line, "Content-Length: %d\r\n", SIZE - from);
  hs(line, ud);
  if (from) {
    snprintf(line, sizeof line, "Content-Range: bytes %d-%d/%d\r\n", from, SIZE - 1, SIZE);
    hs(line, ud);
  }
  while (from < SIZE) {
    unsigned char b[1000];
    if (slow)
      SDL_Delay(slow);
    if (cut && sent >= cut) {
      cut = cutOnce ? 0 : cut;
      return 0;
    }
    for (int i = 0; i < 1000; i++)
      b[i] = byte_at(from + i);
    if (!from && magicBytes) {
      memcpy(b, magicBytes, 12);
      b[188] = magicAt188;
    }
    if (!sink(b, 1000, ud))
      return 0;
    from += 1000;
    sent += 1000;
  }
  return r && lastFrom ? 206 : 200;
}

/* ---- helpers ---- */
static Stream src(const char *name, const char *url) {
  Stream s = { 0 };
  snprintf(s.name, sizeof s.name, "%s", name);
  snprintf(s.url, sizeof s.url, "%s", url);
  s.addonKey = 7;
  return s;
}
static Download item(const char *id, const char *vid, const char *title, int season, int episode) {
  Download d = { .season = season, .episode = episode };
  snprintf(d.type, sizeof d.type, season < 0 ? "movie" : "series");
  snprintf(d.id, sizeof d.id, "%s", id);
  snprintf(d.vid, sizeof d.vid, "%s", vid);
  snprintf(d.title, sizeof d.title, "%s", title);
  return d;
}
static DownloadState settle(int i) {
  for (int k = 0; k < 400; k++) {
    downloads_pump();
    const Download *d = downloads_at(i);
    if (d && d->state > DL_RUNNING && !downloads_busy())
      return d->state;
    SDL_Delay(10);
  }
  return DL_RUNNING;
}
static DownloadState settle_key(int key) {
  for (int i = 0; i < downloads_count(); i++)
    if (downloads_at(i)->key == key)
      return settle(i);
  return DL_REMOVING;
}
static int add(const char *id, const char *vid, int season, int episode, const Stream *s) { /* its key */
  Download d = item(id, vid, id, season, episode);
  return downloads_add(&d, s, 0) == DL_ADD_OK ? downloads_at(downloads_count() - 1)->key : 0;
}
static void spin(int ms) {
  for (int k = 0; k < ms / 10; k++) {
    downloads_pump();
    SDL_Delay(10);
  }
}
static int whole(int key) {
  char p[600];
  if (!downloads_path(key, p, sizeof p))
    return 0;
  FILE *f = fopen(p, "rb");
  int n = 0, c, ok = f != NULL;
  while (f && (c = fgetc(f)) != EOF)
    ok &= c == byte_at(n++);
  if (f)
    fclose(f);
  return ok && n == SIZE;
}
static void write_index(const char *text) {
  char p[600];
  snprintf(p, sizeof p, "%s/downloads/index.json", dir);
  FILE *f = fopen(p, "wb");
  fputs(text, f);
  fclose(f);
}
static char *read_index(void) {
  static char b[8192];
  char p[600];
  snprintf(p, sizeof p, "%s/downloads/index.json", dir);
  FILE *f = fopen(p, "rb");
  size_t n = f ? fread(b, 1, sizeof b - 1, f) : 0;
  if (f)
    fclose(f);
  b[n] = 0;
  return b;
}

int main(int argc, char **argv) {
  dir = argv[1];
  Stream s = src("A 1080p", "https://x/film.mkv");

  /* a film, cut off half way, then gone on with from where it was */
  Download film = item("tt1", "tt1", "Film", -1, 0);
  SDL_GetTicks();
  SDL_Delay(20); /* (past the clock's zero) */
  downloads_pump();
  int asks = statusAsks;
  cut = 90000;
  CHECK(downloads_add(&film, &s, 0) == DL_ADD_OK, "a film is added");
  downloads_pump(); /* (saved first) */
  CHECK(statusAsks > asks && status == -1, "Android is asked for background time at once");
  CHECK(settle(0) == DL_READY && hits == 3 && whole(downloads_at(0)->key),
        "a cut transfer goes on by itself, each time");
  downloads_remove(downloads_at(0)->key);
  cut = 90000, cutOnce = 1;
  int key = add("tt1", "tt1", -1, 0, &s);
  while (cut)
    spin(10);
  busy = 1, hits = 0;
  CHECK(settle(0) == DL_FAILED && downloads_at(0)->bytes == 90000, "an error page takes nothing of it away");
  CHECK(hits == 5, "it fails after five attempts that brought nothing");
  busy = 0, cutOnce = 0;
  downloads_retry(key);
  CHECK(settle(0) == DL_READY && lastFrom == 90000 && whole(key), "it goes on from its last byte and is whole");
  CHECK(downloads_add(&film, &s, 0) == DL_ADD_EXISTS, "the same film is not added twice");
  CHECK(!downloads_leave() && !leaves, "nothing is left to do: the app may end");
  downloads_save_position(key, 42);
  downloads_shutdown();
  CHECK(downloads_count() == 1 && downloads_get(key)->position == 42 && whole(key), "it is there after a restart");

  /* a list that cannot be read is left as it is, and so are the files */
  downloads_shutdown();
  char *good = strdup(read_index());
  write_index("{\"items\":[{\"key\":1,");
  CHECK(downloads_count() == 0 && downloads_add(&film, &s, 0) == DL_ADD_FAILED, "a damaged list takes nothing new");
  downloads_pump();
  downloads_shutdown();
  CHECK(!strcmp(read_index(), "{\"items\":[{\"key\":1,"), "a damaged list is not written over");
  SDL_Delay(5100); /* (it is tried again after 5 seconds) */
  char odd[] = "{\"items\":[{\"key\":1,\"id\":\"tt1\",\"vid\":\"tt1\"}],\"next\":2}";
  write_index(odd);
  CHECK(downloads_count() == 0, "one with an entry that is nobody's is not read either");
  downloads_shutdown();
  CHECK(!strcmp(read_index(), odd), "nor written over");
  write_index(good);
  free(good);
  SDL_Delay(5100);
  CHECK(downloads_count() == 1 && whole(key), "the list is back once it can be read");

  /* profiles: each sees its own, and a removed one's go with it */
  profile = 1, nprofiles = 2, profiles[0] = 1, profiles[1] = 2;
  CHECK(downloads_count() == 1, "the account's own profile keeps what was there before profiles");
  profile = 2;
  CHECK(downloads_count() == 0 && !downloads_get(key), "another profile does not see it");
  downloads_pause(key);
  downloads_remove(key);
  Download kept = item("tt2", "tt2", "Other", -1, 0);
  CHECK(downloads_add(&kept, &s, 0) == DL_ADD_OK && settle(0) == DL_READY, "it has its own");
  Download same = item("tt1", "tt1", "Le film", -1, 0);
  downloads_add(&same, &s, 0);
  CHECK(downloads_count() == 2 && !strcmp(downloads_at(1)->title, "Le film"), "named as it named it");
  downloads_remove(downloads_at(1)->key);
  int other = downloads_at(0)->key;
  char p[600];
  CHECK(downloads_path(other, p, sizeof p) && !access(p, F_OK), "its file is there");
  profile = 1;
  CHECK(downloads_count() == 1 && downloads_at(0)->key == key && whole(key), "the first one's is untouched");
  long long ofIt = 0;
  CHECK(downloads_of_profile(2, &ofIt) == 1 && ofIt == SIZE, "the question before it is removed names them");
  CHECK(!downloads_of_profile(3, &ofIt) && !ofIt, "one without any has none");
  nprofiles = 0, profile = 0;
  SDL_Delay(1000);
  downloads_pump();
  CHECK(access(p, F_OK), "a removed profile's file is deleted");
  CHECK(whole(key), "and only that");
  nprofiles = 2, profile = 2;
  CHECK(downloads_count() == 0, "a new profile with the same number starts empty");
  CHECK(downloads_add(&kept, &s, 0) == DL_ADD_OK && settle(0) == DL_READY && downloads_count() == 1, "it saves one");
  made = 200; /* (that one removed and another made while the queue was not looking) */
  CHECK(downloads_count() == 0, "a later one with its number does not see it");
  nprofiles = 0, profile = 0;
  SDL_Delay(1000);
  downloads_pump();

  /* an episode's source: what this device cannot play is never taken, and the whole list is read */
  for (int i = 0; i < 50; i++)
    offered[i] = src("E 4K", "https://x/4k.mkv");
  noffered = 50;
  Download ep = item("tt3", "tt3:1:1", "Show", 1, 1);
  CHECK(downloads_add(&ep, NULL, 0) == DL_ADD_OK && settle(1) == DL_UNAVAILABLE, "only unplayable sources: none");
  offered[49] = src("E AV1 1080p", "https://x/av1.mkv");
  downloads_retry(downloads_at(1)->key);
  CHECK(settle(1) == DL_UNAVAILABLE, "nor one whose picture cannot be shown");
  offered[49] = src("E 1080p", "https://x/ep.mkv");
  offered[48] = src("E AV1 1080p", "https://x/av1.mkv");
  downloads_retry(downloads_at(1)->key);
  CHECK(settle(1) == DL_READY && !strcmp(lastUrl, "https://x/ep.mkv"), "the last source of a long list is found");
  Download large = item("tt3", "tt3:1:9", "Show", 1, 9);
  noffered = 2;
  offered[0] = src("E 1080p", "https://x/fits.mkv"), offered[1] = src("E 1080p 1 PB", "https://x/remux.mkv");
  CHECK(downloads_add(&large, NULL, 0) == DL_ADD_OK && settle(downloads_count() - 1) == DL_READY &&
            !strcmp(lastUrl, "https://x/fits.mkv"),
        "a file there is no room for is left for one that fits");
  downloads_remove(downloads_at(downloads_count() - 1)->key);
  offered[0] = offered[1], offered[1] = src("E AV1 1080p", "https://x/av1.mkv");
  downloads_pump();
  CHECK(downloads_add(&large, NULL, 0) == DL_ADD_OK && settle(downloads_count() - 1) == DL_READY &&
            !strcmp(lastUrl, "https://x/remux.mkv"),
        "but not for one that cannot be shown here");
  downloads_remove(downloads_at(downloads_count() - 1)->key);
  offered[1] = offered[0];
  offered[0] = offered[1];
  downloads_pump();
  CHECK(downloads_add(&large, NULL, 0) == DL_ADD_OK && settle(downloads_count() - 1) == DL_READY,
        "with no other it is tried: only its server knows its size");
  downloads_remove(downloads_at(downloads_count() - 1)->key);
  noffered = 50;
  for (int i = 0; i < 2; i++)
    offered[i] = src("E 4K", "https://x/4k.mkv");
  Download ep2 = item("tt3", "tt3:1:2", "La serie", 1, 2);
  CHECK(downloads_add(&ep2, NULL, 0) == DL_ADD_OK && !strcmp(downloads_at(2)->title, "Show"), "one title per show");
  downloads_remove(downloads_at(2)->key);

  /* a source the user chose is found again after a restart: by its link, never by words two of them share */
  for (int i = 0; i < 50; i++)
    offered[i] = src("Same words", i == 30 ? "https://x/chosen.mkv" : "https://x/other.mkv");
  Stream chosen = src("Same words", "https://x/chosen.mkv"), gone = src("Same words", "https://x/gone.mkv");
  Download a = item("tt4", "tt4", "A", -1, 0), b = item("tt5", "tt5", "B", -1, 0);
  downloads_add(&a, &chosen, 0);
  downloads_add(&b, &gone, 0);
  downloads_pause(downloads_at(2)->key);
  downloads_pause(downloads_at(3)->key);
  downloads_shutdown();
  downloads_count();
  CHECK(!strstr(read_index(), "https://"), "no link is written to disk");
  titleAsked = 0; /* (nothing in memory after a restart) */
  downloads_retry(downloads_at(2)->key);
  CHECK(settle(2) == DL_READY && !strcmp(lastUrl, "https://x/chosen.mkv"), "the chosen link is found again");
  downloads_retry(downloads_at(3)->key);
  CHECK(settle(3) == DL_UNAVAILABLE, "one of many alike is not guessed");

  /* an expired link's short clip is no film: the source is asked for once more, then it is told */
  Stream old = src("Old", "https://x/old.mkv");
  old.size = 4e9;
  offered[0] = old;
  Download clip = item("tt7", "tt7", "D", -1, 0);
  int before = sourceAsks;
  downloads_add(&clip, &old, 0);
  CHECK(settle(4) == DL_UNAVAILABLE && sourceAsks == before + 1, "a clip is not saved as the film");
  downloads_remove(downloads_at(4)->key);

  /* the next best source takes over from a dead one, and one bad link is not asked for twice */
  offered[0] = src("B 1080p", "https://x/good.mkv");
  offered[1] = src("A 1080p", "https://x/dead.mkv");
  noffered = 2, titleAsked = 1, hits = 0;
  int k1 = add("tt8", "tt8:1:1", 1, 1, NULL);
  CHECK(settle_key(k1) == DL_READY && !strcmp(lastUrl, "https://x/good.mkv") && hits == 2, "the next best source");
  downloads_remove(k1);
  offered[0] = src("B 1080p", "https://x/dead2.mkv");
  hits = 0;
  k1 = add("tt8", "tt8:1:1", 1, 1, NULL);
  CHECK(settle_key(k1) == DL_FAILED && hits == 2, "each dead link once, then it is told");
  offered[0] = src("B 1080p", "https://x/good.mkv");
  downloads_retry(k1);
  CHECK(settle_key(k1) == DL_READY, "asked again by hand, everything is tried again");
  downloads_remove(k1);
  /* a link that has run out: the same file's new link is taken, once */
  Stream signedOne = src("A 1080p", "https://x/expired.mkv?1");
  snprintf(signedOne.filename, sizeof signedOne.filename, "a.mkv");
  signedOne.size = SIZE;
  offered[1] = signedOne;
  hits = 0;
  k1 = add("tt8", "tt8:1:1", 1, 1, NULL);
  while (!hits)
    spin(10);
  snprintf(offered[1].url, sizeof offered[1].url, "https://x/expired.mkv?2");
  CHECK(settle_key(k1) == DL_READY && hits == 3 && !strcmp(lastUrl, "https://x/good.mkv"),
        "a file's links are not tried for ever");
  downloads_remove(k1);
  /* the viewer's own choice is never changed for another */
  Stream mine = src("A 1080p", "https://x/dead.mkv");
  offered[1] = mine;
  k1 = add("tt8", "tt8", -1, 0, &mine);
  CHECK(settle_key(k1) == DL_FAILED && !strcmp(lastUrl, "https://x/dead.mkv"), "a chosen source stays the chosen one");
  downloads_remove(k1);

  /* the source of what is there already is gone on with, though another is the best now */
  offered[0] = src("B 1080p", "https://x/first.mkv");
  noffered = 1, cut = 90000, cutOnce = 1;
  k1 = add("tt8", "tt8:1:1", 1, 1, NULL);
  while (cut)
    spin(10);
  downloads_pause(k1);
  downloads_shutdown();
  downloads_count();
  offered[0] = offered[1] = src("A 1080p", "https://x/second.mkv");
  noffered = 2, titleAsked = 1, missed.n = 1, sourceAsks = 0;
  downloads_retry(k1);
  while (sourceAsks < 2)
    spin(10);
  CHECK(downloads_get(k1)->bytes == 90000, "it is waited for while its addon does not answer");
  offered[0] = src("B 1080p", "https://x/first.mkv");
  missed.n = 0;
  CHECK(settle_key(k1) == DL_READY && !strcmp(lastUrl, "https://x/first.mkv") && lastFrom == 90000 && whole(k1),
        "after a restart the same source goes on");
  downloads_remove(k1);

  /* addons that do not answer: asked again later, and the rest of the queue goes on meanwhile */
  noffered = 0, missed.n = missed.all = 1, sourceAsks = 0;
  k1 = add("tt8", "tt8:1:1", 1, 1, NULL);
  int k2 = add("tt8", "tt8:1:2", 1, 2, NULL);
  int k3 = add("tt9", "tt9", -1, 0, &s);
  while (downloads_get(k3)->state != DL_READY && downloads_get(k3)->state <= DL_READY)
    spin(10);
  CHECK(downloads_get(k3)->state == DL_READY && downloads_get(k1)->state <= DL_RUNNING, "one that waits blocks nobody");
  CHECK(downloads_leave() && leaves == 1, "with work left the app goes to the back");
  CHECK(settle_key(k1) == DL_NO_ANSWER && settle_key(k2) == DL_NO_ANSWER, "then it is told what it was");
  CHECK(sourceAsks == 8, "each is asked for four times");
  spin(100);
  CHECK(strstr(read_index(), "\"state\":5,\"noAnswer\":true") && !strstr(read_index(), "\"state\":9"),
        "an older version reads it as failed");
  downloads_retry(k2);
  linkDown = 1, sourceAsks = 0;
  while (sourceAsks < 9 && downloads_get(k2)->state <= DL_RUNNING)
    spin(10);
  CHECK(downloads_get(k2)->state <= DL_RUNNING, "without internet it waits for as long as that takes");
  linkDown = 0;
  CHECK(settle_key(k2) == DL_NO_ANSWER, "and only what fails with it counts");
  downloads_retry(k2);
  linkDown = 2;
  for (int i = 0; i < 1500 && downloads_get(k2)->state <= DL_RUNNING; i++)
    spin(10);
  CHECK(settle_key(k2) == DL_NO_ANSWER, "where nothing tells whether there is internet it ends some time");
  linkDown = 0;
  /* the line goes while a film comes down: nothing else asks for anything */
  noffered = 1, offered[0] = src("B 1080p", "https://x/good.mkv"), missed.n = missed.all = 0;
  for (int own = 0; own < 2; own++) {
    cut = 90000, cutOnce = 1;
    int k = add("tt8", own ? "tt8" : "tt8:1:3", own ? -1 : 1, own ? 0 : 3, own ? &offered[0] : NULL);
    while (cut)
      SDL_Delay(1), downloads_pump();
    linkDown = 1, hits = 0;
    while (hits < 9 && downloads_get(k)->state <= DL_RUNNING)
      spin(10);
    CHECK(downloads_get(k)->state <= DL_RUNNING && downloads_get(k)->bytes == 90000, "a film waits for the internet");
    linkDown = 0;
    CHECK(settle_key(k) == DL_READY && lastFrom == 90000 && whole(k), "and goes on where it was");
    downloads_remove(k);
  }
  /* away from the screen Android is not kept awake for it for ever */
  linkDown = away = jobRuns = 1;
  int last = add("tt8", "tt8", -1, 0, &offered[0]);
  for (int i = 0; i < 200 && status != DL_NO_NETWORK; i++)
    spin(10);
  CHECK(status == DL_NO_NETWORK, "it says that there is no internet");
  for (int i = 0; i < 400 && status != DL_IDLE; i++)
    spin(10);
  CHECK(status == DL_IDLE && downloads_get(last)->state == DL_QUEUED, "after a while it waits for the app");
  linkDown = away = jobRuns = 0;
  CHECK(settle_key(last) == DL_READY, "which goes on with it");
  downloads_remove(last);
  noffered = 0, missed.n = missed.all = 1;
  downloads_shutdown();
  CHECK(downloads_get(k1) == NULL && downloads_count() && downloads_get(k1)->state == DL_NO_ANSWER, "it is kept");
  downloads_retry(k1);
  while (!sourceAsks || downloads_get(k1)->state == DL_FINDING)
    spin(10);
  missed.n = missed.all = 0, noffered = 1, offered[0] = src("B 1080p", "https://x/good.mkv");
  CHECK(settle_key(k1) == DL_READY, "and found once they answer");
  offered[0] = src("limit", "https://x/limit.mkv");
  downloads_retry(k2);
  CHECK(settle_key(k2) == DL_NO_ANSWER, "an addon over its limit is no empty list");
  offered[0] = src("B 4K", "https://x/4k.mkv");
  missed.n = 1; /* (one of two) */
  downloads_retry(k2);
  CHECK(settle_key(k2) == DL_UNAVAILABLE, "others did answer: they have nothing");
  missed.n = 0;
  downloads_remove(k1), downloads_remove(k2), downloads_remove(k3);

  /* going on from the last byte: only what the server says is the same file */
  struct {
    const char *what, *etag, *modified, *etag2, *modified2, *url2;
    double size2;
    int from;
  } go[] = {
    { "strong ETag", "\"v1\"", "", NULL, NULL, NULL, 0, 90000 },
    { "another ETag", "\"v1\"", "", "\"v2\"", NULL, NULL, 0, 0 },
    { "weak ETag", "W/\"v1\"", "", NULL, NULL, NULL, 0, 0 },
    { "a date", "", "Mon, 01 Jan 2024 00:00:00 GMT", NULL, NULL, NULL, 0, 90000 },
    { "weak ETag and a date", "W/\"v1\"", "Mon, 01 Jan 2024 00:00:00 GMT", NULL, NULL, NULL, 0, 90000 },
    { "another date", "", "Mon, 01 Jan 2024 00:00:00 GMT", NULL, "Mon, 01 Jan 2024 00:05:00 GMT", NULL, 0, 0 },
    { "a date of this minute", "", "Mon, 01 Jan 2024 00:09:59 GMT", NULL, NULL, NULL, 0, 0 },
    { "nothing", "", "", NULL, NULL, NULL, 0, 0 },
    { "a new link, strong ETag", "\"v1\"", "", NULL, NULL, "https://x/a.mkv?2", 0, 90000 },
    { "a new link, a date", "", "Mon, 01 Jan 2024 00:00:00 GMT", NULL, NULL, "https://x/a.mkv?2", 0, 0 },
    { "a new link, another ETag", "\"v1\"", "", "\"v2\"", NULL, "https://x/a.mkv?2", 0, 0 },
  };
  for (size_t i = 0; i < sizeof go / sizeof *go; i++) {
    Stream f = src("A 1080p", "https://x/a.mkv");
    snprintf(f.filename, sizeof f.filename, "a.mkv");
    f.size = SIZE;
    etag = go[i].etag, modified = go[i].modified, cut = 90000, cutOnce = 1;
    k1 = add("ttr", "ttr", -1, 0, &f);
    while (cut)
      spin(10);
    downloads_pause(k1);
    downloads_shutdown();
    downloads_count();
    if (go[i].etag2)
      etag = go[i].etag2;
    if (go[i].modified2)
      modified = go[i].modified2;
    offered[0] = f;
    if (go[i].url2)
      snprintf(offered[0].url, sizeof offered[0].url, "%s", go[i].url2);
    noffered = 1, titleAsked = 1, lastFrom = -1;
    downloads_retry(k1);
    CHECK(settle_key(k1) == DL_READY && lastFrom == go[i].from && whole(k1), go[i].what);
    downloads_remove(k1);
  }
  etag = "\"v1\"", modified = "";
  /* another file under the same ETag (some servers only count): never joined, whoever chose it */
  offered[0] = src("A 1080p", "https://x/a.mkv");
  cut = 90000;
  k1 = add("tt8", "tt8:1:1", 1, 1, NULL);
  while (cut)
    spin(10);
  downloads_pause(k1);
  downloads_shutdown();
  downloads_count();
  offered[0] = src("A 1080p", "https://x/b.mkv");
  titleAsked = 1;
  downloads_retry(k1);
  CHECK(settle_key(k1) == DL_READY && lastFrom == 0 && whole(k1), "another link that may be another file starts over");
  downloads_remove(k1);
  /* a server that cannot go on: not fetched over and over */
  etag = "", cut = 90000, cutOnce = 0, begins = 0;
  k1 = add("ttr", "ttr", -1, 0, &s);
  CHECK(settle_key(k1) == DL_FAILED && begins == 3, "from the start three times at most");
  cut = 0, etag = "\"v1\"";
  downloads_remove(k1);

  /* what is a video: AVI and MPEG-TS too, and archives are not offered */
  magicBytes = "RIFF\0\0\0\0AVI ";
  k1 = add("ttr", "ttr", -1, 0, &s);
  CHECK(settle_key(k1) == DL_READY, "an AVI file is taken");
  downloads_remove(k1);
  magicBytes = "\x47\x40\0\x10xxxxxxxx", magicAt188 = 0x47;
  k1 = add("ttr", "ttr", -1, 0, &s);
  CHECK(settle_key(k1) == DL_READY, "a TS file is taken");
  downloads_remove(k1);
  magicBytes = "GIF89axxxxxx", magicAt188 = 0;
  k1 = add("ttr", "ttr", -1, 0, &s);
  CHECK(settle_key(k1) == DL_UNAVAILABLE, "something else is not");
  downloads_remove(k1);
  magicBytes = NULL;
  Stream iso = src("Disc", "https://x/1");
  snprintf(iso.filename, sizeof iso.filename, "Film.ISO");
  CHECK(!downloads_eligible(&iso) && downloads_eligible(&s), "a disc image is not offered");

  /* without a network: Android is told so, and only for so long */
  noNetwork = 1;
  k1 = add("ttr", "ttr", -1, 0, &s);
  spin(20);
  CHECK(status == -3, "it waits for a network");
  jobRuns = 1;
  spin(4000);
  CHECK(status == -2 && downloads_get(k1)->state == DL_QUEUED, "Android is not kept awake for ever");
  noNetwork = jobRuns = 0;
  CHECK(settle_key(k1) == DL_READY, "it goes on when there is one");
  downloads_remove(k1);

  /* signing out: what the account has, with all its profiles, and nothing of another's */
  long long bytes;
  int here = downloads_count();
  nprofiles = 1, profiles[0] = 2, profile = 2;
  add("ttr", "ttr", -1, 0, &s);
  settle(0);
  CHECK(downloads_count() == 1 && downloads_of_account(&bytes) == here + 1 && bytes >= SIZE, "all of the account's");
  user = "u2", profile = 0;
  CHECK(downloads_of_account(&bytes) == 0 && !bytes, "another account has none");
  downloads_remove_account();
  user = "u1";
  CHECK(downloads_of_account(&bytes) == here + 1, "and deletes none of them");
  downloads_path(key, p, sizeof p);
  /* the profiles made here end with the sign-in: what they had is the account's own at the next one */
  downloads_keep_account();
  profile = nprofiles = 0;
  downloads_pump();
  CHECK(downloads_count() == here + 1 && downloads_of_account(&bytes) == here + 1, "another profile's stay too");
  nprofiles = 1, profiles[0] = profile = 2;
  add("ttr", "ttr", -1, 0, &s);
  settle(0);
  CHECK(downloads_of_account(&bytes) == here + 2, "(the same film in both profiles)");
  downloads_keep_account();
  profile = nprofiles = 0;
  downloads_pump();
  CHECK(downloads_count() == here + 1, "once");
  downloads_remove_account();
  CHECK(downloads_of_account(&bytes) == 0 && access(p, F_OK), "they are gone when the viewer says so");
  for (int i = 0; i < 4; i++)
    downloads_add(&(Download){ .key = 0, .season = -1, .type = "movie", .id = { "wxyz"[i] }, .vid = "v" }, &s, 0),
        settle(i);

  /* a list that cannot be saved: told, and Android is not kept busy for it */
  snprintf(p, sizeof p, "%s/downloads/index.tmp", dir);
  mkdir(p, 0700);
  Download late = item("tt6", "tt6", "C", -1, 0);
  downloads_add(&late, &s, 0);
  CHECK(settle(4) == DL_FAILED, "it is not started");
  SDL_Delay(1000);
  downloads_pump();
  CHECK(status == -2, "and nothing is asked of Android");
  rmdir(p);
  downloads_retry(downloads_at(4)->key);
  CHECK(settle(4) == DL_READY, "it goes on once the list can be saved");
  downloads_shutdown();

  /* the profile changes under way: the transfer goes on, the addons of the other one are not asked for the rest */
  write_index("{\"items\":[],\"next\":200}");
  profile = 0, nprofiles = 0;
  Download one = item("tt50", "tt50", "One", -1, 0), two = item("tt51", "tt51", "Two", -1, 0);
  Stream first = src("A 1080p", "https://x/one.mkv"), hand = src("Hand 1080p", "https://x/hand.mkv");
  slow = 3;
  downloads_add(&one, &first, 0);
  downloads_add(&two, NULL, 0);
  int k1b = downloads_at(0)->key, k2b = downloads_at(1)->key;
  for (int i = 0; i < 200 && downloads_get(k1b)->state != DL_RUNNING; i++)
    downloads_pump(), SDL_Delay(5);
  nprofiles = 2, profiles[0] = 1, profiles[1] = 2, profile = 2, sourceAsks = 0;
  for (int i = 0; i < 300; i++)
    downloads_pump(), SDL_Delay(5);
  CHECK(downloads_count() == 0 && !sourceAsks, "another profile sees nothing of it and asks nobody");
  profile = 1;
  downloads_pump();
  CHECK(downloads_get(k1b)->state == DL_READY && whole(k1b), "what had its link is whole");

  /* a source chosen for one that waits is the one that is fetched */
  noffered = 1, offered[0] = src("B 1080p", "https://x/own.mkv");
  downloads_pause(k2b);
  while (downloads_busy())
    downloads_pump(), SDL_Delay(5);
  slow = 0;
  CHECK(downloads_add(&two, &hand, 0) == DL_ADD_OK && settle(1) == DL_READY && !strcmp(lastUrl, "https://x/hand.mkv"),
        "the chosen source, not the queue's own");
  CHECK(downloads_add(&two, &first, 0) == DL_ADD_EXISTS, "what is there already stays");
  /* and the failures of the one before are not its own */
  Download frail = item("tt53", "tt53", "Frail", -1, 0);
  int tries[2], fk = 0;
  for (int i = 0; i < 2; i++) {
    cut = 1000, cutOnce = 0, hits = 0;
    if (!i) {
      downloads_add(&frail, &first, 0);
      fk = downloads_at(downloads_count() - 1)->key;
      while (downloads_get(fk)->state <= DL_RUNNING)
        spin(10);
      tries[0] = hits;
      downloads_remove(fk);
      downloads_pump();
      downloads_add(&frail, &first, 0);
      fk = downloads_at(downloads_count() - 1)->key;
      while (hits < tries[0] * 2 - 1 || downloads_get(fk)->state != DL_QUEUED)
        spin(10);
      continue;
    }
    CHECK(downloads_add(&frail, &hand, 0) == DL_ADD_OK, "one that waits after its last failures takes another source");
    while (downloads_get(fk)->state <= DL_RUNNING)
      spin(10);
    tries[1] = hits;
  }
  CHECK(tries[0] > 2 && tries[1] == tries[0], "which has as many tries as any");
  downloads_remove(fk);
  downloads_pump();
  cut = 0;

  /* no room, then room */
  Download big = item("tt52", "tt52", "Big", -1, 0);
  freeGb = 0.01;
  downloads_add(&big, &first, 0);
  CHECK(settle(2) == DL_NO_SPACE, "no room is told");
  SDL_Delay(1000);
  downloads_pump();
  SDL_Delay(1000);
  downloads_pump();
  CHECK(downloads_at(2)->state == DL_NO_SPACE, "and stays so while there is none");
  freeGb = 50;
  SDL_Delay(1000);
  downloads_pump();
  CHECK(settle(2) == DL_READY, "once there is room it goes on by itself");
  downloads_shutdown();

  /* saved by an older version, which cut the description inside an emoji: its source is still the same one */
  write_index(
      "{\"next\":90,\"items\":[{\"key\":80,\"owner\":\"stremio:u1\",\"id\":\"tt8\",\"vid\":\"tt8\",\"type\":\"movie\",\"title\":\"E\","
      "\"season\":-1,\"state\":0,\"addon\":\"7\",\"link\":\"old\",\"name\":\"Cut\",\"description\":\"4K \xf0\x9f\"}]}");
  memset(offered, 0, sizeof offered);
  offered[0] = src("Cut", "https://x/new.mkv");
  snprintf(offered[0].title, sizeof offered[0].title, "4K ");
  downloads_count();
  downloads_retry(downloads_at(0)->key);
  CHECK(settle(0) == DL_READY && !strcmp(lastUrl, "https://x/new.mkv"), "a source saved with half a character");
  downloads_shutdown();
  if (!fails)
    printf("downloads: ok\n");
  return fails != 0;
}
