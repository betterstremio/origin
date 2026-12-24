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
  unsigned generation;
  int second, ok;
  Uint32 start;
  NetRange *range;
  int calls, bytes;
  int limit;            /* the budget that stopped a read (SP_LIM_*) */
  int fail, status, http; /* a read the server or network failed (fail 1), or answered oddly (2) */
  unsigned char rgb[SP_BYTES];
} Request;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned generation;
static int busy;
static Request *ready;
static int target = -1, attempted = -1, shown = -1;
static Uint32 changed, launched;
static GLuint texture;
static char path[1200];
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
  int same = r->generation == generation;
  pthread_mutex_unlock(&lock);
  return same;
}
static int read_part(void *opaque, int64_t offset, unsigned char *dst, int n, int64_t *size) {
  Request *r = opaque;
  Uint32 elapsed = SDL_GetTicks() - r->start;
  if (!current(r))
    return -1;
  int limit = sp_limit(elapsed, ++r->calls, r->bytes), left = SP_BUDGET_BYTES - r->bytes;
  if (limit || n <= 0) {
    if (!r->limit)
      r->limit = limit;
    return -1;
  }
  if (n > left)
    n = left;
  if (n > (256 << 10))
    n = 256 << 10;
  long got = 0;
  long long total = 0;
  unsigned char *data = NULL;
  int http = 0;
  int status = net_range_get(r->range, r->url, offset, n, &data, &got, &total, &http, SP_BUDGET_MS - elapsed);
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
  if (!current(r))
    return;
  if (r->ok)
    seek_preview_note("ok", "preview ready at %d s: %u ms, %d reads, %d bytes", r->second, (unsigned)ms, r->calls,
                      r->bytes);
  else if (r->limit)
    seek_preview_note("budget",
                      "preview at %d s stopped, %s: %u ms, %d reads, %d bytes (limits %d ms, %d reads, %d bytes)",
                      r->second, sp_limit_name(r->limit), (unsigned)ms, r->calls, r->bytes, SP_BUDGET_MS,
                      SP_BUDGET_READS, SP_BUDGET_BYTES);
  else if (r->fail == 1)
    seek_preview_note("read", "preview at %d s: read failed, %s (code %d, http %d) after %d reads, %d bytes, %u ms",
                      r->second, range_status(r->status), r->status, r->http, r->calls, r->bytes, (unsigned)ms);
  else if (r->fail == 2)
    seek_preview_note("read", "preview at %d s: a read came back empty or with the wrong range (%d reads, %d bytes)",
                      r->second, r->calls, r->bytes);
  else
    seek_preview_note("decode", "preview at %d s: no picture, %s (%d reads, %d bytes, %u ms)", r->second,
                      why && *why ? why : "the decoder gave no reason", r->calls, r->bytes, (unsigned)ms);
}

static void *worker(void *opaque) {
  Request *r = opaque;
  plat_thread_background(15);
  int mb = plat_mem_free_mb();
  if (!sp_memory_ok(mb)) {
    if (current(r))
      seek_preview_note("mem", "preview skipped: %d MB free, needs %d MB", mb, SP_MIN_FREE_MB);
  } else if (current(r)) {
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
      const char *e = dlerror();
      seek_preview_note("dlopen", "preview library did not load: %s", e ? e : "no reason given");
    } else {
      SpDecode decode = (SpDecode)dlsym(lib, "sp_decode_v1");
      if (!decode) {
        const char *e = dlerror();
        seek_preview_note("dlsym", "preview library has no sp_decode_v1: %s", e ? e : "no reason given");
      } else if (!(r->range = net_range_new()))
        seek_preview_note("range", "preview skipped: no memory for the range reader");
      else {
        net_range_strict(r->range, 1);
        r->ok = decode(read_part, r, r->second, r->rgb);
        net_range_free(r->range);
        const char *(*whyFn)(void) = (const char *(*)(void))dlsym(lib, "sp_why_v1"); /* (older libraries lack it) */
        char why[128] = ""; /* (room for the library's longest reason, 111 characters) */
        if (!r->ok && whyFn)
          snprintf(why, sizeof why, "%s", whyFn());
        report(r, why);
      }
      dlclose(lib);
    }
  }
  free(r->url);
  pthread_mutex_lock(&lock);
  busy = 0;
  if (generation == r->generation)
    ready = r;
  else
    free(r);
  pthread_mutex_unlock(&lock);
  return NULL;
}

static void invalidate(void) {
  pthread_mutex_lock(&lock);
  generation++;
  free(ready);
  ready = NULL;
  pthread_mutex_unlock(&lock);
}
void seek_preview_clear(void) {
  if (target < 0)
    return;
  invalidate();
  target = attempted = shown = -1;
  if (texture)
    gfx_tex_free(texture);
  texture = 0;
}

unsigned seek_preview(const char *url, double seconds) {
  if (!url || !isfinite(seconds) || seconds < 0 || seconds > 86400 || !seek_preview_available())
    return 0;
  if (strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) {
    seek_preview_note("scheme", "preview skipped: the stream is not an http(s) address");
    return 0;
  }
  int second = (int)seconds;
  Uint32 now = SDL_GetTicks();
  if (target != second) {
    invalidate();
    target = second;
    attempted = -1;
    changed = now;
  }
  if (shown == target)
    return texture;
  pthread_mutex_lock(&lock);
  Request *done = ready;
  ready = NULL;
  int running = busy;
  pthread_mutex_unlock(&lock);
  if (done) {
    if (done->ok && done->second == target) {
      if (texture)
        gfx_tex_free(texture);
      texture = gfx_tex_create(done->rgb, SP_WIDTH, SP_HEIGHT, 3, 1);
      shown = texture ? target : -1;
    }
    free(done);
    return shown == target ? texture : 0;
  }
  if (running || attempted == target || now - changed < 140 || (launched && now - launched < 500))
    return 0;
  attempted = target;
  launched = now;
  Request *r = calloc(1, sizeof *r);
  if (!r || !(r->url = strdup(url))) {
    free(r);
    return 0;
  }
  r->generation = generation;
  r->second = target;
  r->start = now;
  pthread_mutex_lock(&lock);
  busy = 1;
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
  return 0;
}
#endif
