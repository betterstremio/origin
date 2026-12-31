/* The phone's download queue over a made-up server: a film saved whole, resumed after a stop, a list that cannot be
   read left alone, each profile's downloads kept to itself and gone with it, and the source picked for an episode. */
#include "core/downloads.h"
#include "core/app.h"
#include "core/audiolang.h"
#include "core/best.h"
#include "core/dlsubs.h"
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
static int noffered;
int form_touch(void) {
  return 1;
}
const char *store_data_dir(void) {
  return dir;
}
static const char *subLang = ""; /* (none wanted: nobody is asked) */
const char *store_get(const char *k, const char *d) {
  return !strcmp(k, "subsLang") ? subLang : d;
}
void store_set(const char *k, const char *v) {}
int sb_signed_in(void) {
  return 1;
}
int acct_is_nuvio(void) {
  return 0;
}
const char *sb_user_id(void) {
  return "u1";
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
  return 1;
}
int plat_download_status(int progress, int visible) {
  statusAsks++;
  status = progress;
  return 0;
}
int sb_stream_is_limit(const Stream *s) {
  return 0;
}
void audiolang_langs(const char *type, const char *id, BestLangs *l) {
  memset(l, 0, sizeof *l);
}
int best_src_tier(const Stream *s, const BestLangs *l, int x) {
  return 0;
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

/* ---- the server: a Matroska file of SIZE bytes, with ranges and an ETag; it stops after "cut" bytes when set ---- */
enum { SIZE = 200000 };
static int cut, lastFrom, busy, longHdr;
static char lastUrl[64];
static unsigned char byte_at(int i) {
  static const unsigned char magic[] = { 0x1a, 0x45, 0xdf, 0xa3 };
  return i < 4 ? magic[i] : (unsigned char)(i * 7 + i / 251);
}
int net_pipe_sync(const char *url, const char *headers, int head, NetHdrSink hs, NetSink sink, void *ud, int stall) {
  char line[128];
  const char *r = strstr(headers, "Range: bytes=");
  int from = r && strstr(headers, "If-Range: \"v1\"") ? atoi(r + 13) : 0, sent = 0;
  lastFrom = from;
  const char *au = strstr(headers, "Authorization: ");
  longHdr = au ? (int)strcspn(au + 15, "\n") : 0;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  if (busy) {
    hs("HTTP/1.1 503 Service Unavailable\r\n", ud);
    hs("Content-Type: text/html\r\n", ud);
    sink((const unsigned char *)"<html>busy</html>", 17, ud);
    return 503;
  }
  hs(from ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n", ud);
  hs("Content-Type: video/x-matroska\r\n", ud);
  hs("ETag: \"v1\"\r\n", ud);
  snprintf(line, sizeof line, "Content-Length: %d\r\n", SIZE - from);
  hs(line, ud);
  if (from) {
    snprintf(line, sizeof line, "Content-Range: bytes %d-%d/%d\r\n", from, SIZE - 1, SIZE);
    hs(line, ud);
  }
  while (from < SIZE) {
    unsigned char b[1000];
    if (cut && sent >= cut)
      return 0;
    for (int i = 0; i < 1000; i++)
      b[i] = byte_at(from + i);
    if (!sink(b, 1000, ud))
      return 0;
    from += 1000;
    sent += 1000;
  }
  return r && lastFrom ? 206 : 200;
}

/* ---- subtitles: the addons and OpenSubtitles answer at the next subs_pump ---- */
static const char subBody[] = "1\n00:00:01,000 --> 00:00:02,000\n\xcf\xf0\xe8\xe2\xe5\xf2\n\0\n"; /* (Windows-1251) */
static struct {
  int online, finds, lists, loads, hash, noAddons;
  char name[256];
  SubFindCb find;
  void (*list)(SubEntry *, int, int, void *);
  void (*load)(int, const unsigned char *, size_t, void *);
  void *findUd, *listUd, *loadUd;
} subs = { 1 };
static SubEntry *sub(const char *lang, const char *url, int from, int hm) {
  SubEntry *e = calloc(1, sizeof *e);
  snprintf(e->lang, sizeof e->lang, "%s", lang);
  snprintf(e->url, sizeof e->url, "%s", url);
  snprintf(e->addon, sizeof e->addon, from == SUB_FALLBACK ? "OpenSubtitles" : "Addon");
  e->from = from, e->hm = hm;
  return e;
}
void subs_find(const SubQuery *q, const SubEntry *own, int nown, const char *preferred, SubFindCb cb, void *ud) {
  subs.finds++;
  subs.hash = strlen(q->hash) == 16 && q->size == 200000;
  snprintf(subs.name, sizeof subs.name, "%s", q->filename);
  subs.find = cb, subs.findUd = ud;
  cb(NULL, 0, 0, 0, 0, NULL, 0, ud); /* (as the real one does before it asks) */
}
void subs_list(const char *type, const char *vid, void (*cb)(SubEntry *, int, int, void *), void *ud) {
  subs.lists++;
  subs.list = cb, subs.listUd = ud;
}
void subs_load_raw(const char *url, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) {
  subs.loads++;
  subs.load = cb, subs.loadUd = ud;
}
void subs_pump(void) {
  static const SubFindSource addon[1];
  if (subs.load) {
    void (*cb)(int, const unsigned char *, size_t, void *) = subs.load;
    subs.load = NULL;
    cb(200, (const unsigned char *)subBody, sizeof subBody, subs.loadUd);
  }
  if (subs.list) {
    void (*cb)(SubEntry *, int, int, void *) = subs.list;
    subs.list = NULL;
    cb(subs.online ? sub("spa", "https://x/os.srt", SUB_FALLBACK, 0) : NULL, subs.online, subs.online, subs.listUd);
  }
  if (subs.find) {
    SubFindCb cb = subs.find;
    subs.find = NULL;
    cb(subs.online ? sub("spa", "https://x/hash.srt", SUB_ADDON, 1) : NULL, subs.online, 1, subs.online, 0, addon,
       !subs.noAddons, subs.findUd);
  }
}
void subs_free(Cue *c, int n) {
  for (int i = 0; c && i < n; i++)
    free(c[i].t);
  free(c);
}
int subs_lang_match(const char *a, const char *b) {
  return !strcmp(a, b);
}
const char *subs_lang_fallback(const char *l) {
  return NULL;
}
void subs_filename_from_url(const char *url, char *name, size_t cap) {
  if (!name[0])
    snprintf(name, cap, "%s", strrchr(url, '/') + 1);
}
int sb_stream_subs(const Stream *s, SubEntry **out) {
  *out = NULL;
  return 0;
}
int store_write_atomic(const char *p, const void *data, size_t len) {
  FILE *f = fopen(p, "wb");
  int ok = f && fwrite(data, 1, len, f) == len;
  return f && !fclose(f) && ok;
}
static void pumps(int n) {
  while (n--)
    downloads_pump();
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
  snprintf(s.hdrs, sizeof s.hdrs, "Authorization: %01500d\nReferer: https://x/\n", 1);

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
  CHECK(settle(0) == DL_FAILED, "a cut transfer fails");
  cut = 0;
  int key = downloads_at(0)->key;
  busy = 1;
  downloads_retry(key);
  CHECK(settle(0) == DL_FAILED && downloads_at(0)->bytes == 90000, "an error page takes nothing of it away");
  busy = 0;
  downloads_retry(key);
  CHECK(settle(0) == DL_READY && lastFrom == 90000 && whole(key), "it goes on from its last byte and is whole");
  CHECK(longHdr == 1500, "asked with the addon's headers, a long one too");
  CHECK(downloads_add(&film, &s, 0) == DL_ADD_EXISTS, "the same film is not added twice");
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

  /* the subtitles of what is on the device: asked with the file's name and hash, kept beside it, gone with it */
  write_index("{\"items\":[],\"next\":90}");
  subLang = "spa", subs.online = 0;
  downloads_add(&film, &s, 0);
  int k = downloads_at(0)->key;
  SubQuery q = { 0 };
  SubEntry *l;
  settle(0);
  pumps(9);
  CHECK(subs.finds == 1 && subs.lists == 1 && subs.hash && !strcmp(subs.name, "film.mkv"), "asked once, for this file");
  CHECK(!downloads_subs(k, &q, &l) && !l && !strcmp(q.filename, "film.mkv") && strlen(q.hash) == 16,
        "nobody answered: there are none, and the player asks for the same file");
  downloads_shutdown();
  subs.online = 1;
  settle(0);
  pumps(9);
  int nsubs = downloads_subs(k, &q, &l);
  CHECK(nsubs == 2 && l[0].hm && !strcmp(l[1].addon, "OpenSubtitles"), "kept later, those of the same file first");
  for (int i = 0; i < nsubs; i++) {
    long from = 0, len = 0;
    char file[512] = "", body[sizeof subBody] = "";
    CHECK(sscanf(l[i].url, "download-subs:%ld:%ld:%511[^\n]", &from, &len, file) == 3 && len == sizeof subBody,
          "each has its place in the file");
    FILE *f = fopen(file, "rb");
    CHECK(f && !fseek(f, from, SEEK_SET) && fread(body, 1, sizeof body, f) == sizeof body &&
              !memcmp(body, subBody, sizeof body),
          "and is as it came, whatever it is written in");
    if (f)
      fclose(f);
  }
  free(l);
  int finds = subs.finds;
  downloads_shutdown();
  settle(0);
  pumps(9);
  CHECK(subs.finds == finds, "not asked for again");
  subLang = "eng";
  pumps(9);
  CHECK(subs.finds == finds + 1 && !downloads_subs(k, &q, &l), "another language is, and there may be none");
  downloads_shutdown();
  settle(0);
  pumps(9);
  CHECK(subs.finds == finds + 1, "which is kept too");
  snprintf(p, sizeof p, "%s/downloads/%d.subs", dir, k);
  CHECK(!access(p, F_OK), "(its file)");
  subLang = "spa";
  downloads_shutdown();
  remove(p);
  subs.online = 0, subs.noAddons = 1;
  settle(0);
  pumps(9);
  CHECK(access(p, F_OK), "no addons, and OpenSubtitles did not answer: that is not \"there are none\"");
  downloads_shutdown();
  subs.online = 1, subs.noAddons = 0, subLang = "eng";
  finds = subs.finds;
  for (int i = 0; i < 50 && subs.finds == finds; i++)
    downloads_pump();
  subLang = "spa"; /* (chosen while the English ones are asked for) */
  pumps(9);
  CHECK(subs.finds == finds + 2 && downloads_subs(k, &q, &l) == 2, "a language chosen meanwhile is asked for too");
  free(l);
  downloads_shutdown();
  remove(p);
  downloads_pump(); /* (being asked for) */
  downloads_remove(k);
  pumps(9);
  CHECK(access(p, F_OK), "a removed one leaves no subtitles behind");
  downloads_shutdown();
  if (!fails)
    printf("downloads: ok\n");
  return fails != 0;
}
