#include "core/seekpreview.h"
#if SB_SEEK_PREVIEW
#include "core/net.h"
#include "platform/plat.h"
#include "platform/mem.h"
#include "ui/gfx.h"
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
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
  int left = (3 << 20) - r->bytes;
  if (!current(r) || elapsed >= 1500 || ++r->calls > 16 || left <= 0 || n <= 0)
    return -1;
  if (n > left)
    n = left;
  if (n > (256 << 10))
    n = 256 << 10;
  long got;
  long long total;
  unsigned char *data = NULL;
  int status = net_range_get(r->range, r->url, offset, n, &data, &got, &total, NULL, 1500 - elapsed);
  if (status != NR_OK || !data || got <= 0 || got > n || total <= 0 || (*size >= 0 && total != *size) || !current(r)) {
    free(data);
    return -1;
  }
  *size = total;
  memcpy(dst, data, got);
  free(data);
  r->bytes += (int)got;
  return (int)got;
}

static void *worker(void *opaque) {
  Request *r = opaque;
  plat_thread_background(15);
  int mb = plat_mem_free_mb();
  if ((mb < 0 || mb >= 160) && current(r)) {
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (lib) {
      SpDecode decode = (SpDecode)dlsym(lib, "sp_decode_v1");
      if (decode && (r->range = net_range_new())) {
        net_range_strict(r->range, 1);
        r->ok = decode(read_part, r, r->second, r->rgb);
        net_range_free(r->range);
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
  if (!url || (strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) || !isfinite(seconds) || seconds < 0 ||
      seconds > 86400 || !seek_preview_available())
    return 0;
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
