/* Run the real worker and decoder against the generated clip, with a controllable range reader, clock and GPU. */
#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "core/seekpreview.c"

static atomic_int ticks, reads, blocked, memory = 512;
static int textures, freed;
static const char *movie;
Uint32 SDL_GetTicks(void) {
  return ticks;
}
char *SDL_GetBasePath(void) {
  return strdup("./");
}
void SDL_free(void *p) {
  free(p);
}
int plat_mem_free_mb(void) {
  return memory;
}
void plat_thread_background(int level) {
  assert(level > 0);
}
void gfx_tex_free(GLuint id) {
  assert(id);
  freed++;
}
GLuint gfx_tex_create(const unsigned char *p, int w, int h, int ch, int linear) {
  assert(w == SP_WIDTH && h == SP_HEIGHT && ch == 3 && linear);
  assert(p[2] > 180 && p[0] < 60); /* never publish the cancelled red frame */
  return ++textures;
}
NetRange *net_range_new(void) {
  return (NetRange *)malloc(1);
}
void net_range_strict(NetRange *r, int on) {
  assert(r && on);
}
void net_range_free(NetRange *r) {
  free(r);
}
int net_range_get(NetRange *r, const char *url, long long start, long len, unsigned char **out, long *got,
                  long long *total, int *status, int timeout) {
  (void)r;
  (void)url;
  (void)status;
  assert(timeout > 0 && timeout <= 1500);
  reads++;
  while (blocked)
    usleep(1000);
  FILE *f = fopen(movie, "rb");
  assert(f && !fseek(f, 0, SEEK_END));
  *total = ftell(f);
  assert(!fseek(f, start, SEEK_SET));
  *out = malloc(len);
  *got = fread(*out, 1, len, f);
  fclose(f);
  return NR_OK;
}
static void wait_done(void) {
  for (int i = 0; i < 5000; i++) {
    pthread_mutex_lock(&lock);
    int running = busy;
    pthread_mutex_unlock(&lock);
    if (!running)
      return;
    usleep(1000);
  }
  assert(0);
}
int main(int argc, char **argv) {
  assert(argc == 2);
  movie = argv[1];
  const char *url = "https://example.invalid/test.mkv";
  unsigned char tmp;
  int64_t size = -1;
  Request limits = { .generation = generation, .bytes = 3 << 20 };
  assert(read_part(&limits, 0, &tmp, 1, &size) < 0);
  limits.bytes = 0;
  limits.calls = 16;
  assert(read_part(&limits, 0, &tmp, 1, &size) < 0);
  limits.calls = 0;
  limits.start = ticks - 1500u;
  assert(read_part(&limits, 0, &tmp, 1, &size) < 0 && !reads);
  assert(seek_preview_available());
  assert(!seek_preview("file:///ignored", 1) && !seek_preview(url, NAN));
  assert(!seek_preview(url, 1));
  ticks = 100;
  assert(!seek_preview(url, 1) && !reads);
  blocked = 1;
  ticks = 200;
  assert(!seek_preview(url, 1));
  for (int i = 0; i < 5000 && !reads; ++i)
    usleep(1000);
  assert(reads == 1);
  seek_preview_clear();
  blocked = 0;
  wait_done();
  assert(!ready && !textures);
  memory = 10;
  assert(!seek_preview(url, 4));
  ticks = 800;
  assert(!seek_preview(url, 4));
  wait_done();
  assert(!seek_preview(url, 4) && reads == 1);
  seek_preview_clear();
  memory = 512;
  assert(!seek_preview(url, 4));
  ticks = 1400;
  assert(!seek_preview(url, 4));
  wait_done();
  assert(seek_preview(url, 4) == 1 && reads > 1);
  int count = reads;
  assert(seek_preview(url, 4.5) == 1 && reads == count);
  seek_preview_clear();
  assert(freed == 1 && !texture && !ready);
  puts("debounce, cancellation, low memory, texture reuse and cleanup OK");
}
