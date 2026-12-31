/* Exercise the reader's private range window with a deterministic file. */
#include "core/mkvsubs.c"
#include <assert.h>

static int requests, fail;
static long long last;
NetRange *net_range_new(void) {
  return NULL;
}
void net_range_free(NetRange *r) {
  (void)r;
}
void net_range_strict(NetRange *r, int on) {
  (void)r;
  (void)on;
}
void plat_thread_background(int level) {
  (void)level;
}
int net_range_get(NetRange *r, const char *url, long long start, long len, unsigned char **out, long *got,
                  long long *total, int *status, int timeout) {
  (void)r;
  (void)url;
  (void)timeout;
  requests++;
  last = start;
  *total = 2000000;
  *status = fail ? 0 : 206;
  *got = fail ? 0 : start + len > *total ? (long)(*total - start) : len; /* a file of 2000000 bytes */
  *out = fail ? NULL : malloc(len);
  for (long i = 0; i < *got; i++)
    (*out)[i] = (unsigned char)(start + i);
  return fail ? NR_TIMEOUT : NR_OK;
}
static void check_range(MkvSession *s, long start, long length, int count) {
  unsigned char *b;
  long n;
  int e = subtitle_range(s, start, length, &b, &n);
  assert(requests == count);
  if (fail)
    assert(e == NR_TIMEOUT && !b && !n);
  else {
    assert(!e && n == length);
    for (long i = 0; i < n; i++)
      assert(b[i] == (unsigned char)(start + i));
  }
  free(b);
}
/* #658: a track without index points is read by scanning. While the scan trails the picture, the lines it has are all
   behind the playhead: the track is not ready, so the player's own drawing can take over */
static int status_at(MkvSession *s, double playhead, double scan) {
  mkv_set_pos(s, playhead, -1);
  s->cur.on = 1;
  s->cur.at = scan;
  return mkv_track_status(s, 0);
}
static void check_ready(void) {
  static Line lines[] = { { .s = 100, .e = 102 }, { .s = 104, .e = 106 } };
  Track track = { .num = 3, .type = 17, .kind = 1 };
  Point points[] = { { .t = 100, .num = 3 }, { .t = 104, .num = 3 }, { .t = 110, .num = 3 }, { .t = 200, .num = 3 } };
  unsigned char status[] = { 2, 2, 0, 0 };
  MkvSession *s = calloc(1, sizeof *s);
  pthread_mutex_init(&s->mu, NULL);
  s->sel = -1;
  s->listed = 1;
  s->state = MKV_HARVESTING;
  s->nts = 1;
  s->ts[0] = (TState){ .tr = &track, .l = lines, .n = 2, .cap = 2, .scan = 1 };
  s->pos = 95; /* (no jump below: a jump drops the scan's place) */
  s->posAt = mono();
  assert(status_at(s, 95, 90) == 1); /* lines ahead, from before a jump back */
  assert(status_at(s, 105, 107) == 1); /* read past the playhead */
  assert(!mkv_track_ahead(s, 0)); /* but not well past it */
  assert(status_at(s, 109, 106) == 0); /* trailing by 3 s (it counted as ready until 8 s after the last line) */
  assert(status_at(s, 109, 110) == 0); /* level with it is not enough after that */
  assert(status_at(s, 109, 115) == 1); /* read on, and nobody speaks there */
  assert(status_at(s, 109, 135) == 1 && mkv_track_ahead(s, 0));
  mkv_rest(s, 1); /* mpv draws the track; once it no longer does, a scan that fell behind goes to the playhead */
  assert(status_at(s, 109, 100) == 0 && s->cur.on);
  mkv_rest(s, 0);
  assert(!s->cur.on && !s->rest);
  /* what has to be loaded for it to read beside the film: 15 s, or what the player's memory holds of a heavy one */
  assert(scan_buffer(s) == SCAN_MIN_BUFFER_S);
  s->info.duration = 7200;
  s->info.size = 18000000000LL; /* 20 Mbit/s */
  assert(scan_buffer(s) == SCAN_MIN_BUFFER_S);
  s->info.size = 90000000000LL; /* 100 Mbit/s: 12.6 s fit */
  assert(scan_buffer(s) > 8 && scan_buffer(s) < 10);
  s->ts[0].scan = 0; /* with index points */
  s->all = points;
  s->status = status;
  s->nall = 4;
  assert(status_at(s, 105, -1) == 1);
  assert(status_at(s, 109, -1) == 0); /* the next line is due and still being read */
  status[2] = 2;
  assert(status_at(s, 109, -1) == 1 && mkv_track_ahead(s, 0));
  pthread_mutex_destroy(&s->mu);
  free(s);
}
int main(void) {
  MkvSession *s = calloc(1, sizeof *s);
  pthread_mutex_init(&s->mu, NULL);
  check_range(s, 100, 16, 1);
  check_range(s, 100, 1024, 2);
  assert(last == 116);
  check_range(s, 140, 50, 2);
  fail = 1;
  check_range(s, 1000, 500, 3);
  fail = 0;
  check_range(s, 1000, 500, 4);
  assert(last == 1124);
  check_range(s, 0, 600000, 5);
  assert(s->windowLen == 500);
  check_range(s, 1000, 500, 5);
  { /* a read that runs past the end of the file (a cut last Cluster) brings what is there, not an error */
    unsigned char *b;
    long n;
    int e = subtitle_range(s, 1999900, 300, &b, &n);
    assert(!e && n == 100 && b[0] == (unsigned char)1999900);
    free(b);
    /* and with those last bytes at hand, the size known, nothing is asked past the end (a server says 416 there) */
    s->info.size = 2000000;
    int before = requests;
    fail = 1;
    e = subtitle_range(s, 1999950, 300, &b, &n);
    assert(!e && n == 50 && requests == before && b[0] == (unsigned char)1999950);
    fail = 0;
    free(b);
  }
  pthread_mutex_destroy(&s->mu);
  free(s->window);
  free(s);
  puts("subtitle range reuse passed");
  check_ready();
  puts("subtitle track ready passed");
}
