#include "core/seekpreview.h"
#if SB_SEEK_PREVIEW
#include "core/net.h"
#include "platform/plat.h"
#include "platform/mem.h"
#include "ui/gfx.h"
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* One request at a time across stream changes. Only the drawing thread touches the texture.
   A cancelled worker finishes its current bounded read and discards the result. */
typedef struct {
  char *url;
  unsigned generation, film;
  int second, ok; /* second -1: only the film's index is wanted */
  int slot; /* which of the pictures made ahead it is, -1 for one a seek asks for */
  int opening; /* the head and the index are being read: they serve whichever second is wanted next */
  Uint32 start;
  int calls, bytes;
  int limit;            /* the budget that stopped a read (SP_LIM_*) */
  int fail, status, http; /* a read the server or network failed (fail 1), or answered oddly (2) */
  unsigned took; /* ms */
  int never; /* short memory, or no library: the next one would not come either */
  int big; /* the size of the picture: the large layout's, or the small one */
  unsigned char rgb[];
} Request;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned generation, film = 1; /* they move when the picture under way is given up, and with every film */
static int busy; /* 1 on a picture, 2 on the index alone */
static Request *ready;
static int target = -1, attempted = -1, shown = -1; /* shown: the second the texture is of, not always the target */
static int first; /* where the seek's first press led */
static int jobAt = -1, jobSlot; /* what the worker is on, while busy (jobAt -1: given up, or the index alone) */
static Uint32 changed, launched, shownAt, began;
static Request *kept[SP_KEPT]; /* this film's pictures: those made ahead, the last ones of seeks, those of a press on */
static int recent; /* where the next one of a seek goes */
static unsigned took; /* ms the last one made ahead took */
static double filmAt = -1; /* where the film plays, -1: not known */
static Uint32 nextSince; /* when it began to play, or went on after a seek */
static unsigned made; /* the pictures made ahead, or being made (a bit each; all of them: no more are to be made) */
static struct {
  int on, fails, never; /* fails: one after the other */
  Uint32 began, last; /* last: when the last new one came */
} prep; /* the film waits for its pictures (seek_preview_prepare) */
static GLuint texture;
static int large, shownBig; /* the layout asked for last; the size of the picture shown */
static struct {
  GLuint tex;
  int of, big;
} side[2]; /* the large layout's scenes beside the chosen one */
static int sidesTried; /* for this target: a bit each */
static char path[1200];
/* The film kept open between pictures: one connection and one reading of its index, or each picture would come after
   the seek it is for. The worker's while busy, the drawing thread's otherwise. */
static struct {
  char *url;
  char at[4096]; /* where the link led to: the addon's own address is not asked again for every picture */
  void *lib;
  SpNeed need;
  SpFrame frame;
  SpFrameSized sized;
  SpClose close;
  SpWhy why;
  NetRange *net;
  SpFile *file;
  Request *r; /* whom the reads are for */
} S;
static unsigned hopeless; /* the film (its number) that has no index, or a picture the library does not know */
static int warmed; /* the film's index was asked for ahead, whatever came of it */
static char seen[10][16]; /* the log keys written in this play */

void seek_preview_begin(void) {
  pthread_mutex_lock(&lock);
  memset(seen, 0, sizeof seen);
  pthread_mutex_unlock(&lock);
}
void seek_preview_note(const char *key, const char *fmt, ...) {
  pthread_mutex_lock(&lock);
  int i = 0;
  while (i < 10 && seen[i][0] && strncmp(seen[i], key, sizeof seen[i] - 1))
    i++;
  int fresh = i < 10 && !seen[i][0];
  if (fresh)
    snprintf(seen[i], sizeof seen[i], "%s", key);
  pthread_mutex_unlock(&lock);
  if (!fresh)
    return;
  char msg[200];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof msg, fmt, ap);
  va_end(ap);
  fprintf(stderr, "[seek] %s\n", msg);
}

int seek_preview_available(void) {
  static int available = -1;
  if (available < 0) {
#ifdef __ANDROID__
    const char *dir = getenv("SB_LIBDIR");
    if (!dir || !*dir)
      return 0;
    snprintf(path, sizeof path, "%s/libseekpreview.so", dir);
#else
    char *dir = SDL_GetBasePath();
    if (!dir)
      return 0;
    snprintf(path, sizeof path, "%slibseekpreview" SB_DL_SUFFIX, dir);
    SDL_free(dir);
#endif
    available = access(path, R_OK) == 0;
  }
  return available;
}

static int current(Request *r) {
  pthread_mutex_lock(&lock);
  int same = r->film == film && (r->opening || r->generation == generation);
  pthread_mutex_unlock(&lock);
  return same;
}
static int read_part(void *opaque, int64_t offset, unsigned char *dst, int n, int64_t *size) {
  (void)opaque;
  Request *r = S.r;
  Uint32 elapsed = SDL_GetTicks() - r->start;
  if (!current(r))
    return -1;
  int limit = sp_limit(r->opening, elapsed, ++r->calls, r->bytes),
      left = (r->opening ? SP_OPEN_BYTES : SP_BUDGET_BYTES) - r->bytes;
  if (limit || n <= 0) {
    if (!r->limit)
      r->limit = limit;
    return -1;
  }
  if (n > left)
    n = left;
  if (n > (512 << 10))
    n = 512 << 10;
  long got = 0;
  long long total = 0;
  unsigned char *data = NULL;
  int http = 0;
  int status = net_range_get(S.net, S.at[0] ? S.at : S.url, offset, n, &data, &got, &total, &http,
                             (r->opening ? SP_OPEN_MS : SP_BUDGET_MS) - elapsed);
  if (status != NR_OK || !data || got <= 0 || got > n || total <= 0 || (*size >= 0 && total != *size) || !current(r)) {
    if (!r->fail && current(r)) {
      r->fail = status != NR_OK ? 1 : 2;
      r->status = status;
      r->http = http;
    }
    free(data);
    return -1;
  }
  *size = total;
  memcpy(dst, data, got);
  free(data);
  r->bytes += (int)got;
  return (int)got;
}

static const char *range_status(int status) {
  static const char *const name[] = { "ok",  "server has no byte ranges", "http error", "connection busy",
                                      "timed out", "network error", "redirected" };
  return status >= 0 && status < (int)(sizeof name / sizeof *name) ? name[status] : "unknown";
}
/* Said once per play: why an attempt ended without a picture, or how long a good one took */
static void report(Request *r, const char *why) {
  Uint32 ms = SDL_GetTicks() - r->start;
  char what[40];
  if (!current(r))
    return;
  if (r->opening)
    snprintf(what, sizeof what, "the film's index");
  else
    snprintf(what, sizeof what, "preview at %d s", r->second);
  if (r->ok)
    seek_preview_note(r->opening ? "index" : "ok", "%s ready: %u ms, %d reads, %d bytes", what, (unsigned)ms, r->calls,
                      r->bytes);
  else if (r->limit)
    seek_preview_note("budget", "%s stopped, %s: %u ms, %d reads, %d bytes", what, sp_limit_name(r->limit),
                      (unsigned)ms, r->calls, r->bytes);
  else if (r->fail == 1)
    seek_preview_note("read", "%s: read failed, %s (code %d, http %d) after %d reads, %d bytes, %u ms", what,
                      range_status(r->status), r->status, r->http, r->calls, r->bytes, (unsigned)ms);
  else if (r->fail == 2)
    seek_preview_note("read", "%s: a read came back empty or with the wrong range (%d reads, %d bytes)", what, r->calls,
                      r->bytes);
  else
    seek_preview_note("decode", "%s: %s, %s (%d reads, %d bytes, %u ms)", what,
                      r->opening ? "not usable" : "no picture", why && *why ? why : "the decoder gave no reason",
                      r->calls, r->bytes, (unsigned)ms);
}

static void film_close(void) {
  if (S.file)
    S.close(S.file);
  net_range_free(S.net);
  if (S.lib)
    dlclose(S.lib);
  free(S.url);
  memset(&S, 0, sizeof S);
}
static int film_load(void) {
  if (!(S.lib = dlopen(path, RTLD_NOW | RTLD_LOCAL))) {
    const char *e = dlerror();
    seek_preview_note("dlopen", "preview library did not load: %s", e ? e : "no reason given");
    return 0;
  }
  S.need = (SpNeed)dlsym(S.lib, "sp_need_v2");
  S.frame = (SpFrame)dlsym(S.lib, "sp_frame_v2");
  S.sized = (SpFrameSized)dlsym(S.lib, "sp_frame_sized_v2");
  S.close = (SpClose)dlsym(S.lib, "sp_close_v2");
  S.why = (SpWhy)dlsym(S.lib, "sp_why_v2");
  if (!S.need || !S.frame || !S.sized || !S.close || !S.why || !dlsym(S.lib, "sp_open_v2")) {
    seek_preview_note("dlsym", "preview library is another version's");
    return 0;
  }
  if (!(S.net = net_range_new())) {
    seek_preview_note("range", "preview skipped: no memory for the range reader");
    return 0;
  }
  net_range_strict(S.net, 1);
  return 1;
}
/* the film of this request, open: the one kept from the last picture, or read now */
static int film_open(Request *r) {
  if (S.file && !strcmp(S.url, r->url))
    return 1;
  film_close();
  int mb = plat_mem_free_mb();
  if (!sp_memory_ok(mb, SP_OPEN_MB)) {
    seek_preview_note("mem", "preview skipped: %d MB free, needs %d MB", mb, SP_OPEN_MB);
    r->never = 1;
    return 0;
  }
  if (!(S.url = strdup(r->url)) || !film_load()) {
    r->never = 1;
    return 0;
  }
  r->opening = 1;
  S.r = r;
  S.file = ((SpOpen)dlsym(S.lib, "sp_open_v2"))(read_part, NULL);
  r->ok = S.file != NULL;
  report(r, S.why());
  if (S.file && strlen(net_range_url(S.net)) < sizeof S.at - 1)
    snprintf(S.at, sizeof S.at, "%s", net_range_url(S.net));
  if (!S.file && !r->limit && !r->fail && current(r)) {
    pthread_mutex_lock(&lock);
    hopeless = r->film;
    pthread_mutex_unlock(&lock);
  }
  r->opening = r->ok = r->calls = r->bytes = r->limit = r->fail = 0;
  r->start = SDL_GetTicks();
  return S.file != NULL;
}
static void film_picture(Request *r) {
  int mb = plat_mem_free_mb(), need = S.need(S.file) + SP_LEAVE_MB;
  r->never = 1;
  if (r->slot >= 0 && !sp_memory_ok(mb, need + SP_LEAVE_MB))
    return; /* (one nobody has asked for yet leaves more) */
  if (!sp_memory_ok(mb, need)) {
    seek_preview_note("mem", "preview skipped: %d MB free, this film needs %d MB", mb, need);
    return;
  }
  r->never = 0;
  S.r = r;
  r->ok = r->big ? S.sized(S.file, r->second, SP_BIG_WIDTH, SP_BIG_HEIGHT, r->rgb) : S.frame(S.file, r->second, r->rgb);
  report(r, S.why());
}
static void *worker(void *opaque) {
  Request *r = opaque;
  plat_thread_background(15);
  if (current(r)) { /* (else another second is wanted by now: the film stays open for it) */
    int open = film_open(r);
    if (open && r->second >= 0 && current(r))
      film_picture(r);
    r->took = SDL_GetTicks() - r->start;
    if (!open || r->fail)
      film_close(); /* (a link that no longer answers is asked of the addon again) */
  }
  free(r->url);
  r->url = NULL;
  pthread_mutex_lock(&lock);
  if (r->film != film) { /* (closed meanwhile: seek_preview_end left it to this thread) */
    pthread_mutex_unlock(&lock);
    film_close();
    pthread_mutex_lock(&lock);
  }
  busy = 0;
  if (r->film == film && r->second >= 0 && (r->ok || generation == r->generation))
    ready = r; /* (one that came after all is kept, though the seek is over) */
  else
    free(r);
  pthread_mutex_unlock(&lock);
  return NULL;
}
static void launch(const char *url, int second, int slot) {
  int big = large && second >= 0 && slot < 0; /* (the ones made ahead are small in both layouts) */
  Request *r = calloc(1, sizeof *r + (big ? SP_BIG_BYTES : SP_BYTES));
  if (!r || !(r->url = strdup(url))) {
    free(r);
    return;
  }
  r->generation = generation;
  r->film = film;
  r->second = second;
  r->slot = slot;
  r->big = big;
  jobAt = second;
  jobSlot = slot;
  r->start = SDL_GetTicks();
  pthread_mutex_lock(&lock);
  busy = second < 0 ? 2 : 1;
  pthread_mutex_unlock(&lock);
  pthread_t th;
  if (!pthread_create(&th, NULL, worker, r))
    pthread_detach(th);
  else {
    pthread_mutex_lock(&lock);
    busy = 0;
    pthread_mutex_unlock(&lock);
    free(r->url);
    free(r);
  }
}
static int running(void) {
  pthread_mutex_lock(&lock);
  int b = busy;
  pthread_mutex_unlock(&lock);
  return b;
}
static int by_http(const char *url) {
  return !strncmp(url, "https://", 8) || !strncmp(url, "http://", 7);
}

static Request *take(void) {
  pthread_mutex_lock(&lock);
  Request *r = ready;
  ready = NULL;
  pthread_mutex_unlock(&lock);
  return r;
}
static void keep(Request *r) {
  if (!r || !r->ok) {
    if (r && r->slot >= 0 && prep.on) { /* (one of many while the film waits for them: that place is passed over) */
      prep.fails++;
      prep.never |= r->never;
    } else if (r && r->slot >= 0)
      made = ~0u; /* little memory, or a slow server: this film is let be */
    free(r);
    return;
  }
  int i = r->slot;
  if (i >= 0) {
    if (i < SP_AHEAD)
      made |= 1u << i;
    took = r->took;
    prep.fails = 0;
    prep.last = SDL_GetTicks();
  } else {
    i = SP_AHEAD + recent;
    recent = (recent + 1) % SP_RECENT;
  }
  free(kept[i]);
  kept[i] = r;
}
/* The picture under way is not wanted any more: its next read stops it */
static void give_up(void) {
  pthread_mutex_lock(&lock);
  generation++;
  if (busy == 1 && jobSlot >= 0 && jobSlot < SP_AHEAD)
    made &= ~(1u << jobSlot); /* (its turn comes again) */
  pthread_mutex_unlock(&lock);
  jobAt = -1;
}
void seek_preview_clear(void) {
  if (target < 0)
    return;
  keep(take());
  give_up();
  target = attempted = shown = -1;
  filmAt = -1;
  if (texture)
    gfx_tex_free(texture);
  texture = 0;
  for (int i = 0; i < 2; i++) {
    if (side[i].tex)
      gfx_tex_free(side[i].tex);
    side[i].tex = 0;
  }
}

void seek_preview_end(void) {
  pthread_mutex_lock(&lock);
  film++;
  int b = busy; /* (then the worker closes it) */
  pthread_mutex_unlock(&lock);
  warmed = 0;
  free(take());
  for (int i = 0; i < SP_KEPT; i++) {
    free(kept[i]);
    kept[i] = NULL;
  }
  made = took = 0;
  filmAt = -1;
  memset(&prep, 0, sizeof prep);
  if (!b)
    film_close();
}
void seek_preview_warm(const char *url) {
  if (warmed || !url || !by_http(url) || !seek_preview_available() || running())
    return;
  warmed = 1;
  launch(url, -1, -1);
}
void seek_preview_ahead(const char *url, double at, double length) {
  if (target >= 0 || !url || !by_http(url) || !seek_preview_available())
    return;
  Uint32 now = SDL_GetTicks();
  if (filmAt < 0)
    nextSince = now;
  filmAt = at;
  keep(take());
  pthread_mutex_lock(&lock);
  int waiting = busy || hopeless == film;
  pthread_mutex_unlock(&lock);
  if (waiting || made == ~0u || (launched && now - launched < sp_ahead_pause(took)))
    return;
  for (int i = 0; i < 2 && sp_next_due(took, now - nextSince); i++) {
    int p = sp_next_place(at, i, length), have = p < 0;
    for (int j = 0; j < SP_KEPT && !have; j++)
      have = kept[j] && abs(kept[j]->second - p) <= SP_NEXT_STEP / 4;
    if (!have) {
      launched = now;
      launch(url, p, SP_AHEAD + SP_RECENT + p / SP_NEXT_STEP % SP_NEXT);
      return;
    }
  }
  int k = sp_ahead_next(made, at, length);
  if (k < 0)
    return;
  made |= 1u << k;
  launched = now;
  launch(url, sp_ahead_place(k, length), k);
}
int seek_preview_prepare(const char *url, double length, int share, int hold, int *done, int *goal) {
  *done = 0;
  *goal = sp_prep_goal(share, length);
  if (!url || !by_http(url) || !seek_preview_available())
    return SP_PREP_NONE;
  Uint32 now = SDL_GetTicks();
  if (!prep.on) {
    prep.on = warmed = 1;
    prep.fails = prep.never = 0;
    prep.began = prep.last = now;
  }
  keep(take());
  for (int k = 0; k < SP_AHEAD; k++)
    *done += kept[k] != NULL;
  pthread_mutex_lock(&lock);
  int working = busy, none = hopeless == film;
  pthread_mutex_unlock(&lock);
  int k = sp_prep_next(made, length), st = sp_prep_state(*done, *goal, working || k >= 0, none || prep.never,
                                                         prep.fails, now - prep.began, now - prep.last);
  if (st == SP_PREP_WAIT && !working && !hold && k >= 0) {
    made |= 1u << k;
    launched = now;
    launch(url, sp_ahead_place(k, length), k);
  }
  return st;
}
void seek_preview_prepared(int goOn) {
  prep.on = 0;
  if (!goOn)
    made = ~0u;
}

static GLuint upload(const Request *r) {
  return gfx_tex_create(r->rgb, r->big ? SP_BIG_WIDTH : SP_WIDTH, r->big ? SP_BIG_HEIGHT : SP_HEIGHT, 3, 1);
}
/* the place chosen has its own picture (the large layout: a large one, not one of those made ahead) */
static int its_own(void) {
  return shown == target && shownBig >= large;
}
/* How far a picture is from the target. In the large layout, of two of one place the large one is the nearer. */
static int off_by(int second, int big) {
  return 2 * abs(second - target) + (large && !big);
}
/* The texture gets the picture nearest to the target, if it is nearer than the one it has. With none on the screen it
   must also be nearer than the film's own place (or the one the seek began at), which the viewer still sees; `fresh`,
   made for this seek while it went on, is shown wherever it is by now. */
static void show_nearest(const Request *fresh) {
  const Request *best = NULL;
  int far = abs(target - (filmAt >= 0 ? (int)filmAt : first)),
      d = shown >= 0 ? off_by(shown, shownBig) : 2 * ((far < SP_NEAR_S ? far : SP_NEAR_S) + 1);
  for (int i = 0; i < SP_KEPT; i++)
    if (kept[i] && off_by(kept[i]->second, kept[i]->big) < d) {
      best = kept[i];
      d = off_by(best->second, best->big);
    }
  if (!best && shown < 0)
    best = fresh;
  if (!best)
    return;
  if (texture)
    gfx_tex_free(texture);
  texture = upload(best);
  shown = texture ? best->second : -1;
  shownBig = best->big;
  shownAt = SDL_GetTicks();
  if (texture)
    seek_preview_note("shown", "first picture on the screen %u ms after the first press: of %d s, for %d s",
                      (unsigned)(shownAt - began), shown, target);
}
int seek_preview_at(void) {
  return shown;
}
static unsigned chosen(const char *url, double seconds) {
  if (!url || !isfinite(seconds) || seconds < 0 || seconds > 86400 || !seek_preview_available())
    return 0;
  if (!by_http(url)) {
    seek_preview_note("scheme", "preview skipped: the stream is not an http(s) address");
    return 0;
  }
  int second = (int)seconds;
  Uint32 now = SDL_GetTicks();
  if (target < 0) {
    first = second;
    began = now;
  }
  if (target != second) {
    target = second;
    attempted = -1;
    sidesTried = 0;
    changed = now;
  }
  if (its_own())
    return texture;
  Request *done = take();
  int asked = done && done->ok && done->slot < 0;
  keep(done);
  show_nearest(asked ? done : NULL);
  if (its_own())
    return texture;
  pthread_mutex_lock(&lock);
  int working = busy, waiting = busy || hopeless == film;
  pthread_mutex_unlock(&lock);
  if (working == 1 && jobAt >= 0 && jobAt != target && now - changed >= SP_REST_MS)
    give_up(); /* the jump is near: its own picture is next */
  /* While the target still moves a picture is made for where it is now, unless a near one is shown */
  int moving = now - changed < 140, lost = shown < 0 || abs(shown - target) > SP_NEAR_S;
  if (waiting || attempted == target || (moving && (!lost || now - began < 140)) || (launched && now - launched < 500))
    return texture;
  attempted = target;
  launched = now;
  launch(url, second, -1);
  return texture;
}
unsigned seek_preview(const char *url, double seconds) {
  large = 0;
  return chosen(url, seconds);
}

unsigned seek_preview_shown(void) {
  return texture;
}
unsigned seek_preview_side(int scene) {
  for (int i = 0; i < 2; i++)
    if (scene >= 0 && side[i].tex && side[i].of == scene)
      return side[i].tex;
  return 0;
}
/* a scene beside gets its picture on the screen, if it has one (a large one before a small one) */
static const Request *side_show(int scene, int other) {
  const Request *r = NULL;
  for (int i = 0; i < SP_KEPT; i++)
    if (kept[i] && kept[i]->second == scene && (!r || kept[i]->big))
      r = kept[i];
  if (!r)
    return NULL;
  int at = side[0].tex && side[0].of == other; /* its place is the one the other scene does not have */
  if (side[1].tex && side[1].of == scene)
    at = 1;
  if (side[at].tex && side[at].of == scene && side[at].big >= r->big)
    return r;
  if (side[at].tex)
    gfx_tex_free(side[at].tex);
  side[at].tex = upload(r);
  side[at].of = scene;
  side[at].big = r->big;
  return r;
}
unsigned seek_preview_scenes(const char *url, const int scene[3]) {
  large = 1;
  unsigned tex = chosen(url, scene[0]);
  if (target != scene[0])
    return tex;
  if (its_own())
    keep(take()); /* (a scene beside it that is ready) */
  int next = 0;
  for (int i = 1; i < 3; i++) {
    const Request *r = scene[i] < 0 ? NULL : side_show(scene[i], scene[3 - i]);
    if (!next && scene[i] >= 0 && !(r && r->big) && !(sidesTried >> i & 1))
      next = i;
  }
  /* The chosen one first, and only where the seek rests; then these, once each */
  if (next && its_own() && SDL_GetTicks() - changed >= 140 && !running()) {
    sidesTried |= 1 << next;
    launch(url, scene[next], -1);
  }
  return tex;
}

int seek_preview_wait(double seconds, double late) {
  if (target != (int)seconds)
    return 0; /* (no place on the screen asked for it) */
  if (its_own())
    return late < SP_WAIT_S && SDL_GetTicks() - shownAt < SP_SHOW_MS;
  int begun = attempted == target;
  pthread_mutex_lock(&lock);
  int working = busy, coming = begun ? (ready ? ready->ok : busy == 1) : busy != 2 && hopeless != film;
  pthread_mutex_unlock(&lock);
  int standIn = shown >= 0 && abs(shown - target) <= SP_NEXT_STEP / 2;
  if (coming && late < (standIn ? SP_WAIT_NEAR_S : SP_WAIT_S))
    return 1;
  if (coming && standIn)
    return 0;
  if (coming && begun)
    seek_preview_note("late", "preview at %d s came too late for its seek: not shown %u ms after it was begun", target,
                      (unsigned)(SDL_GetTicks() - launched));
  else if (!begun && working)
    seek_preview_note("late", "preview at %d s not begun before its seek: earlier work was still going on", target);
  return 0;
}
#endif
