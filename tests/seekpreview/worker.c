/* Run the real worker and decoder against the generated clip, with a controllable range reader, clock and GPU. */
#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "core/seekpreview.c"

static atomic_int ticks, reads, blocked, refuse, conns, open_conns, memory = 512;
static const char *wanted; /* the address the next reads are for */
static int textures, freed, red, width; /* width: the last texture's */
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
  assert((w == SP_WIDTH && h == SP_HEIGHT) || (w == SP_BIG_WIDTH && h == SP_BIG_HEIGHT));
  assert(ch == 3 && linear);
  width = w;
  assert(red ? p[0] > 180 && p[2] < 60 : p[2] > 180 && p[0] < 60); /* never a picture that was given up */
  return ++textures;
}
NetRange *net_range_new(void) {
  conns++;
  open_conns++;
  return (NetRange *)malloc(1);
}
void net_range_strict(NetRange *r, int on) {
  assert(r && on);
}
void net_range_free(NetRange *r) {
  open_conns -= r != NULL;
  free(r);
}
const char *net_range_url(NetRange *r) {
  assert(r);
  return "https://cdn.invalid/token";
}
int net_range_get(NetRange *r, const char *url, long long start, long len, unsigned char **out, long *got,
                  long long *total, int *status, int timeout) {
  (void)r;
  (void)status;
  assert(timeout > 0 && timeout <= SP_OPEN_MS);
  assert(!wanted || !strcmp(url, wanted));
  reads++;
  while (blocked)
    usleep(1000);
  if (refuse)
    return NR_HTTP;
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
/* one frame of the large layout, `ms` after the last one and with the worker done with what that one began */
static unsigned frame_of(const char *url, const int *scene, int ms) {
  wait_done();
  ticks += ms;
  return seek_preview_scenes(url, scene);
}
/* the film plays at `at`: the next n pictures are made */
static void ahead(const char *url, double at, int n) {
  while (n--) {
    ticks += SP_AHEAD_MS;
    seek_preview_ahead(url, at, 120);
    assert(running());
    wait_done();
    keep(take());
  }
}
/* the large layout: the same pictures kept, large ones for the places asked for, and the two beside */
static void large_checks(const char *url) {
  const int a[] = { 4, 5, 3 }, b[] = { 5, -1, 4 }, c[] = { 2, 3, 1 };
  int had = textures, gone = freed;
  ticks += 1000;
  assert(!frame_of(url, a, 0) && !frame_of(url, a, 100) && !running() && seek_preview_wait(4, 0));
  assert(!frame_of(url, a, 100) && jobAt == 4);
  assert(frame_of(url, a, 100) && seek_preview_at() == 4 && width == SP_BIG_WIDTH);
  assert(jobAt == 5 && seek_preview_wait(4, 0) && !seek_preview_side(5)); /* the chosen one is there: the next */
  frame_of(url, a, 10);
  assert(seek_preview_side(5) && jobAt == 3 && !seek_preview_side(3));
  frame_of(url, a, 10);
  assert(seek_preview_side(3) && !running() && textures == had + 3 && freed == gone);
  /* a press on: its picture is there already, and nothing is made again. No scene after the end */
  int count = reads;
  assert(frame_of(url, b, 50) && seek_preview_at() == 5 && seek_preview_side(4) && !seek_preview_side(-1));
  frame_of(url, b, 500);
  assert(!running() && reads == count);
  seek_preview_clear();
  assert(!seek_preview_shown() && !seek_preview_side(4) && textures - had == freed - gone);
  /* the arrow held: the picture under way is finished and shown with its own time; none beside until it rests */
  seek_preview_end();
  blocked = 1;
  frame_of(url, c, 1000);
  ticks += 200;
  assert(!seek_preview_scenes(url, c) && running() && jobAt == 2);
  for (int s = 100; s < 200; s += 10, ticks += 60) {
    const int far[] = { s, s + 10, s - 10 };
    assert(!seek_preview_scenes(url, far) && jobAt == 2);
  }
  blocked = 0;
  red = 1;
  const int far[] = { 200, 210, 190 };
  assert(frame_of(url, far, 0) && seek_preview_at() == 2 && !seek_preview_side(210) && seek_preview_wait(200, 0));
  red = 0;
  /* no picture there (more than 15 s after the last key frame): the nearest stays, and it is not tried for ever */
  for (int i = 0; i < 4; i++)
    assert(frame_of(url, far, 600) && seek_preview_at() == 2);
  assert(!running() && !seek_preview_wait(200, 0));
  /* nor is one beside */
  const int e[] = { 4, 200, 5 };
  for (int i = 0; i < 4; i++)
    frame_of(url, e, 600);
  wait_done();
  count = reads;
  frame_of(url, e, 600);
  assert(!running() && reads == count && seek_preview_at() == 4 && seek_preview_side(5) && !seek_preview_side(200));
  seek_preview_clear();
  seek_preview_end();
  /* the ones made ahead are the small ones: one stands in for a place until its large one is made */
  movie = "ahead.mkv";
  ticks += SP_AHEAD_MS;
  ahead(url, 80, 2);
  seek_preview_ahead(url, 80, 120); /* (kept; too early for the next) */
  const int f[] = { 60, 70, 50 }, g[] = { 90, 100, 80 };
  assert(!running() && !frame_of(url, f, 0));
  assert(kept[1] && kept[1]->second == 90 && !kept[1]->big);
  assert(frame_of(url, g, 50) && seek_preview_at() == 90 && width == SP_WIDTH && seek_preview_wait(90, 0));
  frame_of(url, g, 600);
  assert(jobAt == 90);
  frame_of(url, g, 10);
  assert(seek_preview_at() == 90 && width == SP_BIG_WIDTH && jobAt == 100);
  wait_done();
  seek_preview_clear();
  /* back to the small layout: any size is its own there */
  assert(seek_preview(url, 90) && seek_preview_at() == 90 && !running() && its_own());
  seek_preview_clear();
  seek_preview_end();
  assert(!ready && textures - had == freed - gone && !S.file && !open_conns);
}
/* one frame of the wait before a film, with the worker done with what the last one began */
static int prepare(const char *url, int share, int hold, int *done, int *goal) {
  wait_done();
  ticks += 16;
  return seek_preview_prepare(url, 340, share, hold, done, goal); /* (6 places; the clip has pictures for 2 of them) */
}
static void prepare_checks(const char *url) {
  int done, goal, count;
  movie = "ahead.mkv";
  assert(prepare("file:///x", SP_PREP_ALL, 0, &done, &goal) == SP_PREP_NONE && goal == 6);
  /* one after the other with no pause between them, every third place first; not while the film needs the line */
  count = reads;
  assert(prepare(url, SP_PREP_ALL, 1, &done, &goal) == SP_PREP_WAIT && !running() && reads == count);
  assert(prepare(url, SP_PREP_ALL, 0, &done, &goal) == SP_PREP_WAIT && jobAt == 90 && !done);
  assert(prepare(url, SP_PREP_ALL, 0, &done, &goal) == SP_PREP_WAIT && jobAt == 270 && done == 1);
  /* a place with no picture is passed over, and the wait goes on */
  assert(prepare(url, SP_PREP_ALL, 0, &done, &goal) == SP_PREP_WAIT && jobAt == 30 && done == 1 && prep.fails == 1);
  assert(prepare(url, SP_PREP_ALL, 0, &done, &goal) == SP_PREP_WAIT && done == 2 && !prep.fails);
  int st = SP_PREP_WAIT;
  for (int i = 0; i < 9 && st == SP_PREP_WAIT; i++)
    st = prepare(url, SP_PREP_ALL, 0, &done, &goal);
  assert(st == SP_PREP_DONE || st == SP_PREP_FAILED);
  assert(done == 2);
  wait_done();
  seek_preview_prepared(0);
  count = reads;
  ticks += SP_AHEAD_MS;
  seek_preview_ahead(url, 80, 340);
  assert(!running() && reads == count); /* (no more while it plays) */
  seek_preview_end();
  /* "Play now": the rest while the film plays, at its own pace */
  assert(prepare(url, SP_PREP_ALL, 0, &done, &goal) == SP_PREP_WAIT && jobAt == 90);
  seek_preview_prepared(1);
  wait_done();
  seek_preview_ahead(url, 10, 120);
  assert(kept[1] && !running());
  ahead(url, 10, 3);
  assert(jobAt == 30);
  wait_done();
  seek_preview_end();
  /* nobody waits where there is no memory for it, for a film the library does not know, or when nothing comes */
  memory = 55;
  assert(prepare(url, SP_PREP_THIRD, 0, &done, &goal) == SP_PREP_WAIT && goal == 2);
  assert(prepare(url, SP_PREP_THIRD, 0, &done, &goal) == SP_PREP_NONE);
  memory = 512;
  seek_preview_end();
  movie = "OpenGL/gl.h";
  assert(prepare(url, SP_PREP_THIRD, 0, &done, &goal) == SP_PREP_WAIT);
  assert(prepare(url, SP_PREP_THIRD, 0, &done, &goal) == SP_PREP_NONE);
  seek_preview_end();
  movie = "ahead.mkv";
  refuse = 1;
  for (int i = 0; i < SP_PREP_FAILS; i++)
    assert(prepare(url, SP_PREP_ALL, 0, &done, &goal) == SP_PREP_WAIT);
  assert(prepare(url, SP_PREP_ALL, 0, &done, &goal) == SP_PREP_FAILED);
  refuse = 0;
  seek_preview_end();
  blocked = 1;
  assert(seek_preview_prepare(url, 340, SP_PREP_ALL, 0, &done, &goal) == SP_PREP_WAIT);
  ticks += SP_PREP_STUCK_MS;
  assert(seek_preview_prepare(url, 340, SP_PREP_ALL, 0, &done, &goal) == SP_PREP_STUCK);
  seek_preview_end();
  blocked = 0;
  wait_done();
  assert(!ready && !S.file && !open_conns);
  puts("before the film: the places in turn, those passed over, and when nobody waits OK");
}
int main(int argc, char **argv) {
  assert(argc == 2);
  movie = argv[1];
  const char *url = "https://example.invalid/test.mkv";
  unsigned char tmp;
  int64_t size = -1;
  Request limits = { .film = film, .generation = generation, .bytes = SP_BUDGET_BYTES };
  S.r = &limits;
  assert(read_part(NULL, 0, &tmp, 1, &size) < 0);
  limits.bytes = 0;
  limits.calls = SP_BUDGET_READS;
  assert(read_part(NULL, 0, &tmp, 1, &size) < 0);
  limits.calls = 0;
  limits.start = ticks - (Uint32)SP_BUDGET_MS;
  assert(read_part(NULL, 0, &tmp, 1, &size) < 0 && !reads);
  S.r = NULL;
  assert(seek_preview_available());
  assert(!seek_preview("file:///ignored", 1) && !seek_preview(url, NAN));
  assert(!seek_preview_wait(1, 0));
  assert(!seek_preview(url, 1));
  ticks = 100;
  assert(!seek_preview(url, 1) && !reads);
  assert(seek_preview_wait(1, 0)); /* about to begin */
  blocked = 1;
  ticks = 200;
  assert(!seek_preview(url, 1));
  for (int i = 0; i < 5000 && !reads; ++i)
    usleep(1000);
  assert(reads == 1);
  /* a queued seek waits for the picture being made for it, not for another second's, and not for ever */
  assert(seek_preview_wait(1.5, 0) && seek_preview_wait(1, SP_WAIT_S - .1));
  assert(!seek_preview_wait(2, 0) && !seek_preview_wait(1, SP_WAIT_S));
  /* the seek is over before its picture: nothing is shown, but the film's index stays for the next one */
  seek_preview_clear();
  assert(!seek_preview_wait(1, 0));
  assert(!seek_preview(url, 2) && running());
  assert(seek_preview_wait(2, 0) && !seek_preview_wait(2, SP_WAIT_S)); /* its turn is after the one before */
  seek_preview_clear();
  blocked = 0;
  wait_done();
  assert(!ready && !textures && S.file && conns == 1);
  int head = reads;
  memory = 55;
  assert(!seek_preview(url, 4));
  ticks = 800;
  assert(!seek_preview(url, 4));
  wait_done();
  assert(ready && !seek_preview_wait(4, 0)); /* no picture came of it */
  assert(!seek_preview(url, 4) && reads == head && !seek_preview_wait(4, 0));
  seek_preview_clear();
  memory = 512;
  wanted = "https://cdn.invalid/token"; /* where the link led to, not the link again */
  assert(!seek_preview(url, 4));
  ticks = 1400;
  assert(!seek_preview(url, 4));
  wait_done();
  assert(seek_preview_wait(4, 0)); /* made, not drawn yet */
  assert(seek_preview(url, 4) == 1 && reads > head && conns == 1);
  assert(seek_preview_wait(4, 0) && !seek_preview_wait(4, SP_WAIT_S)); /* seen for a moment */
  ticks += SP_SHOW_MS;
  assert(!seek_preview_wait(4, 0));
  ticks -= SP_SHOW_MS;
  int count = reads;
  assert(seek_preview(url, 4.5) == 1 && reads == count);
  seek_preview_clear();
  assert(freed == 1 && !texture && !ready);
  /* the server no longer takes that address: the film is opened again from its link */
  refuse = 1;
  assert(!seek_preview(url, 5));
  ticks = 2000;
  assert(!seek_preview(url, 5));
  wait_done();
  assert(!seek_preview(url, 5) && !S.file && !open_conns);
  /* only the index is being read after a picture that failed: a seek there has none to wait for */
  refuse = 0;
  wanted = NULL;
  blocked = 1;
  int before = reads;
  seek_preview_warm(url);
  assert(running() && !seek_preview_wait(5, 0));
  for (int i = 0; i < 5000 && reads == before; ++i)
    usleep(1000);
  assert(!seek_preview(url, 6) && !seek_preview_wait(6, 0));
  blocked = 0;
  wait_done();
  assert(S.file && conns == 2);
  warmed = 0;
  seek_preview_clear();
  /* a place already seen: its picture is still there */
  count = reads;
  assert(seek_preview(url, 4) == 2 && seek_preview_at() == 4 && !running() && reads == count);
  seek_preview_clear();
  assert(seek_preview_at() == -1 && !seek_preview(url, 3));
  ticks = 2600;
  assert(!seek_preview(url, 3));
  wait_done();
  assert(seek_preview(url, 3) == 3 && conns == 2 && open_conns == 1);
  /* closed, and closed while it is read: the connection goes */
  seek_preview_clear();
  seek_preview_end();
  assert(!S.file && !open_conns);
  blocked = 1;
  count = reads;
  seek_preview_warm(url);
  for (int i = 0; i < 5000 && reads == count; ++i)
    usleep(1000);
  seek_preview_end();
  blocked = 0;
  wait_done();
  assert(!S.file && !open_conns && !ready);
  /* read ahead of the first seek, once: the picture then takes its key frame only */
  seek_preview_warm(url);
  wait_done();
  assert(S.file && conns == 4 && !ready);
  count = reads;
  seek_preview_warm(url);
  assert(!running() && reads == count);
  assert(!seek_preview(url, 4));
  ticks = 3200;
  assert(!seek_preview(url, 4));
  wait_done();
  assert(seek_preview(url, 4) == 4 && conns == 4);
  /* pressed again while a picture is made, then no more: the second place's is next, and the first's is given up. The
     nearest one stays on the screen meanwhile */
  blocked = 1;
  count = reads;
  assert(seek_preview(url, 1) == 4 && seek_preview_at() == 4);
  ticks = 3800;
  assert(seek_preview(url, 1) == 4);
  for (int i = 0; i < 5000 && reads == count; ++i)
    usleep(1000);
  assert(seek_preview(url, 3) == 4);
  ticks = 4400;
  assert(seek_preview(url, 3) == 4 && running() && seek_preview_wait(3, 0));
  blocked = 0;
  wait_done();
  assert(!ready && seek_preview_wait(3, 0));
  assert(seek_preview(url, 3) == 4 && seek_preview_wait(3, 0));
  wait_done();
  assert(seek_preview(url, 3) == 5 && seek_preview_at() == 3 && seek_preview_wait(3, 0));
  ticks += SP_SHOW_MS;
  assert(!seek_preview_wait(3, 0));
  seek_preview_clear();
  seek_preview_end();
  /* the arrow held on a slow TV: the picture begun first is shown while the target goes on, for all that it is of
     another moment, and then the one of the place where it stops */
  blocked = 1;
  ticks = 20000;
  for (int i = 0; i < 4; i++, ticks += 50)
    assert(!seek_preview(url, i ? 2 : 1));
  assert(running() && jobAt == 2);
  for (int i = 0; i < 9; i++, ticks += 50)
    assert(!seek_preview(url, 100 + i * 60) && jobAt == 2); /* never still for 140 ms */
  blocked = 0;
  wait_done();
  red = 1;
  ticks += 50;
  assert(seek_preview(url, 700) == 6 && seek_preview_at() == 2 && seek_preview_wait(700, 0));
  red = 0;
  wait_done();
  ticks += 1000;
  assert(seek_preview(url, 4) == 6); /* (none nearer yet) */
  ticks += 600;
  assert(seek_preview(url, 4) == 6);
  wait_done();
  assert(seek_preview(url, 4) == 7 && seek_preview_at() == 4);
  seek_preview_clear();
  /* one far from where a new seek begins is not shown for it: the film itself is nearer */
  count = reads;
  assert(!seek_preview(url, 60) && !seek_preview(url, 65) && reads == count);
  seek_preview_clear();
  seek_preview_end();
  for (int i = 0; i < SP_AHEAD + SP_RECENT; i++)
    assert(!kept[i]);
  /* made ahead while the film plays: the place a press leads to first, then those of the whole film, the nearest first;
     a pause between them, not during a seek */
  movie = "ahead.mkv";
  ticks = 40000;
  seek_preview_ahead(url, 80, 120);
  assert(jobAt == 100);
  wait_done();
  ticks += SP_AHEAD_MIN_MS - 1;
  seek_preview_ahead(url, 80, 120);
  assert(!running() && !kept[0] && !kept[1]);
  ticks += 1;
  /* a press: the near one is there at once, and the seek does not wait long for its own */
  assert(seek_preview(url, 90) == 8 && seek_preview_at() == 100);
  assert(seek_preview_wait(90, 0) && !seek_preview_wait(90, SP_WAIT_NEAR_S));
  seek_preview_ahead(url, 80, 120);
  assert(!running());
  seek_preview_clear();
  /* one no nearer than what the film shows is not shown */
  seek_preview_ahead(url, 80, 120);
  assert(jobAt == 90 && !seek_preview(url, 71));
  seek_preview_clear();
  wait_done();
  seek_preview_end();
  ahead(url, 80, 3);
  took = SP_AHEAD_MS; /* a slow TV: a longer pause */
  ticks += SP_AHEAD_MS - 1;
  seek_preview_ahead(url, 80, 120);
  assert(!running() && kept[1] && kept[1]->second == 90 && kept[0] && kept[0]->second == 30);
  count = reads;
  assert(seek_preview(url, 40) == 9 && seek_preview_at() == 30 && reads == count);
  assert(seek_preview(url, 70) == 10 && seek_preview_at() == 90 && reads == count);
  seek_preview_clear();
  seek_preview_end();
  /* those passed make room: the next two places and the last two */
  ahead(url, 0, 2);
  ahead(url, 20, 1);
  ahead(url, 45, 1);
  assert(kept[SP_KEPT - 1]->second == 60 && kept[SP_KEPT - 4]->second == 80);
  ahead(url, 65, 1);
  assert(kept[SP_KEPT - 3]->second == 100 && kept[SP_KEPT - 2]->second == 40);
  seek_preview_end();
  /* a slow device stops those of the next press a while after the start, and has them again after a seek; the ones of
     the whole film go on. A fast one goes on. */
  ahead(url, 80, 1);
  assert(kept[SP_KEPT - 4 + 100 / SP_NEXT_STEP % SP_NEXT]->second == 100);
  took = SP_NEXT_FAST_MS + 1;
  ticks += SP_NEXT_FOR_MS;
  seek_preview_ahead(url, 5, 120);
  assert(jobAt == 30 && jobSlot == 0);
  wait_done();
  ticks += SP_AHEAD_MS;
  took = SP_NEXT_FAST_MS + 1;
  assert(seek_preview(url, 101) >= 0);
  seek_preview_clear();
  seek_preview_ahead(url, 5, 120);
  assert(jobAt == 20);
  wait_done();
  ticks += SP_NEXT_FOR_MS;
  seek_preview_ahead(url, 25, 120);
  int slow = jobAt;
  wait_done();
  assert(slow == 90);
  seek_preview_end();
  /* not where memory is short, and then not again */
  memory = 100;
  ticks += SP_AHEAD_MS;
  seek_preview_ahead(url, 80, 120);
  assert(running());
  wait_done();
  memory = 512;
  count = reads;
  for (int i = 0; i < 3; i++) {
    ticks += SP_AHEAD_MS;
    seek_preview_ahead(url, 80, 120);
    assert(!running() && reads == count);
  }
  seek_preview_end();
  movie = argv[1];
  large_checks(url);
  prepare_checks(url);
  /* not a film the library knows: asked once */
  movie = "OpenGL/gl.h"; /* (any text) */
  seek_preview_warm(url);
  wait_done();
  count = reads;
  assert(!S.file && count > 0 && !seek_preview(url, 2));
  ticks += 6000;
  assert(!seek_preview(url, 2) && !running() && reads == count && !seek_preview_wait(2, 0));
  seek_preview_clear();
  seek_preview_end();
  puts("large layout: the chosen one, then the ones beside it, the nearest while the arrow is held, sizes OK");
  puts(
      "debounce, cancellation, low memory, one connection a film, reading ahead, the wait of a queued seek, the nearest "
      "picture while the arrow is held, pictures made ahead, texture reuse and cleanup OK");
}
