/* The text tracks of a film with many of them (mkvsubs.c): only the chosen one's lines are read, those near the
   playhead first, and an index of many megabytes counts. A film of two minutes is built here: a track with a line every
   two seconds and 300 pieces a second for ten seconds, and one with 100 pieces a second all through. */
#include "core/mkvsubs.c"

typedef struct {
  unsigned char *b;
  long n, cap;
} Buf;
static Buf film;
enum { DUR = 120, LINES = 2, SONG = 3, SONG_AT = 60, SONG_END = 70 };
static long clusterAt[DUR + 1];
static int refuse; /* the reads of Clusters fail */
static pthread_mutex_t netMu = PTHREAD_MUTEX_INITIALIZER;
struct NetRange {
  int x;
};
NetRange *net_range_new(void) {
  return calloc(1, sizeof(NetRange));
}
void net_range_free(NetRange *r) {
  free(r);
}
void net_range_strict(NetRange *r, int on) {
  r->x = on;
}
void plat_thread_background(int level) {
  (void)level;
}
int net_range_get(NetRange *r, const char *url, long long start, long len, unsigned char **out, long *got,
                  long long *total, int *status, int timeout) {
  (void)r, (void)url, (void)timeout;
  *out = NULL;
  *got = 0;
  *total = film.n;
  *status = 206;
  pthread_mutex_lock(&netMu);
  int in = start >= clusterAt[0] && start < clusterAt[DUR], no = in && refuse;
  pthread_mutex_unlock(&netMu);
  if (no || start >= film.n)
    return no ? NR_TIMEOUT : NR_HTTP;
  long n = start + len > film.n ? (long)(film.n - start) : len;
  *out = malloc((size_t)n);
  memcpy(*out, film.b + start, (size_t)n);
  *got = n;
  return NR_OK;
}

/* ---- the film ---- */
static void put(Buf *o, const void *p, long n) {
  if (o->n + n > o->cap) {
    o->cap = (o->n + n) * 2 + 1024;
    o->b = realloc(o->b, (size_t)o->cap);
  }
  if (p)
    memcpy(o->b + o->n, p, (size_t)n);
  else
    memset(o->b + o->n, 0, (size_t)n);
  o->n += n;
}
static void head(Buf *o, unsigned id, long n) { /* every size in 8 bytes: places are known before values */
  unsigned char t[12];
  int l = id > 0xFFFFFF ? 4 : id > 0xFFFF ? 3 : id > 0xFF ? 2 : 1, k = 0;
  while (l--)
    t[k++] = (unsigned char)(id >> (8 * l));
  t[k++] = 1;
  for (int i = 6; i >= 0; i--)
    t[k++] = (unsigned char)((unsigned long long)n >> (8 * i));
  put(o, t, k);
}
static void el(Buf *o, unsigned id, Buf *b) {
  head(o, id, b->n);
  put(o, b->b, b->n);
  free(b->b);
  *b = (Buf) { 0 };
}
static void num(Buf *o, unsigned id, unsigned long long v) {
  unsigned char t[8];
  for (int i = 0; i < 8; i++)
    t[i] = (unsigned char)(v >> (8 * (7 - i)));
  head(o, id, 8);
  put(o, t, 8);
}
static void str(Buf *o, unsigned id, const char *s) {
  head(o, id, (long)strlen(s));
  put(o, s, (long)strlen(s));
}
static int order;
static void piece(Buf *cl, Buf *cues, long clAt, int track, int sec, int rel) {
  char t[80];
  Buf b = { 0 }, g = { 0 }, pt = { 0 }, ps = { 0 };
  int n = snprintf(t, sizeof t, "%d,0,Default,,0,0,0,,piece %d", order, order);
  order++;
  put(&b, (unsigned char[]) { (unsigned char)(0x80 | track), (unsigned char)(rel >> 8), (unsigned char)rel, 0 }, 4);
  put(&b, t, n);
  num(&pt, ID_CUETIME, (unsigned)(sec * 1000 + rel));
  num(&ps, ID_CUETRACK, (unsigned)track);
  num(&ps, ID_CUECLUSTER, (unsigned long long)clAt);
  num(&ps, ID_CUEREL, (unsigned long long)cl->n);
  el(&pt, ID_CUETRACKPOS, &ps);
  el(cues, ID_CUEPOINT, &pt);
  el(&g, ID_BLOCK, &b);
  num(&g, ID_BLOCKDUR, 500);
  el(cl, ID_BLOCKGROUP, &g);
}
static unsigned long long oddNum; /* a third text track with this number, which no valid file has */
static void build(int indexed, long pad) { /* pad: bytes of nothing in the index */
  Buf body = { 0 }, eh = { 0 };
  long cuesAt = 0;
  for (int pass = 0; pass < 2; pass++) {
    Buf sk = { 0 }, sh = { 0 }, info = { 0 }, tracks = { 0 }, cues = { 0 };
    body.n = order = 0;
    head(&sk, 0x53AB, 4);
    put(&sk, indexed ? "\x1C\x53\xBB\x6B" : "\x12\x54\xC3\x67", 4);
    num(&sk, 0x53AC, (unsigned long long)cuesAt);
    el(&sh, 0x4DBB, &sk);
    el(&body, 0x114D9B74, &sh);
    num(&info, 0x2AD7B1, 1000000);
    head(&info, 0x4489, 4);
    put(&info, "\x47\xEA\x60\x00", 4); /* 120000 ms as a float */
    el(&body, 0x1549A966, &info);
    for (int t = 1; t <= SONG; t++) {
      Buf e = { 0 };
      num(&e, 0xD7, (unsigned)t);
      num(&e, 0x83, t == 1 ? 1 : 17);
      str(&e, 0x86, t == 1 ? "V_MPEGH/ISO/HEVC" : "S_TEXT/ASS");
      if (t > 1)
        str(&e, 0x63A2, "[Script Info]\n[V4+ Styles]\n[Events]\n");
      el(&tracks, 0xAE, &e);
    }
    if (oddNum) {
      Buf e = { 0 };
      num(&e, 0xD7, oddNum);
      num(&e, 0x83, 17);
      str(&e, 0x86, "S_TEXT/ASS");
      el(&tracks, 0xAE, &e);
    }
    el(&body, 0x1654AE6B, &tracks);
    for (int c = 0; c < DUR; c++) { /* a Cluster holds a second */
      Buf cl = { 0 };
      long at = clusterAt[c] = body.n;
      num(&cl, ID_TIMESTAMP, (unsigned)c * 1000);
      head(&cl, ID_SIMPLEBLOCK, 50000);
      put(&cl, "\x81\0\0\0", 4);
      put(&cl, NULL, 49996);
      if (c % 2 == 0)
        piece(&cl, &cues, at, LINES, c, 5);
      for (int k = 0; k < 300; k++) {
        if (k % 3 == 0)
          piece(&cl, &cues, at, SONG, c, 10 + k * 3);
        if (c >= SONG_AT && c < SONG_END)
          piece(&cl, &cues, at, LINES, c, 11 + k * 3);
      }
      el(&body, ID_CLUSTER, &cl);
    }
    clusterAt[DUR] = cuesAt = body.n;
    if (pad) {
      head(&cues, 0xEC, pad);
      put(&cues, NULL, pad);
    }
    if (indexed)
      el(&body, ID_CUES, &cues);
    free(cues.b);
  }
  film.n = 0;
  str(&eh, 0x4282, "matroska");
  el(&film, ID_EBML, &eh);
  for (int c = 0; c <= DUR; c++)
    clusterAt[c] += film.n + 12; /* (the Segment's header) */
  el(&film, ID_SEGMENT, &body);
}

/* ---- the cases ---- */
static int fails;
static void check(const char *what, int ok) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  fails += !ok;
}
static void ms_sleep(int ms) {
  struct timespec t = { ms / 1000, ms % 1000 * 1000000L };
  nanosleep(&t, NULL);
}
static int here(MkvSession *s, int track, double lo, double hi) { /* the track's lines that start in [lo, hi) */
  int n = 0;
  lock(s);
  TState *t = ts_of(s, track);
  for (int i = 0; t && i < t->n; i++)
    n += t->l[i].s >= lo && t->l[i].s < hi;
  unlock(s);
  return n;
}
static int wait_here(MkvSession *s, int track, double lo, double hi, int want) {
  for (int i = 0; i < 500 && here(s, track, lo, hi) < want; i++)
    ms_sleep(10);
  return here(s, track, lo, hi);
}
static MkvSession *start(double at, int n) {
  MkvSession *s = mkv_open("http://t/film.mkv", at, 0);
  mkv_select(s, n);
  for (int i = 0; i < 500 && mkv_state(s) != MKV_HARVESTING; i++)
    ms_sleep(10);
  return s;
}
static void selected(void) {
  MkvSession *s = start(10, 0);
  check("the chosen track's lines near the playhead", wait_here(s, LINES, 2, 58, 28) == 28);
  int urgent, i;
  ms_sleep(300);
  check("no line of the other track is read", here(s, SONG, 0, DUR) == 0);
  mkv_select(s, 1);
  check("the other one chosen: its lines are there", wait_here(s, SONG, 10, 30, 2000) == 2000);
  mkv_close(s);

  refuse = 1; /* what is asked for, without anything coming in */
  s = start(55, 0);
  lock(s);
  memset(s->status, 0, (size_t)s->nall);
  i = pick(s, &urgent);
  double at = now_pos(s);
  check("what is about to show is asked for first", urgent && s->all[i].num == LINES && s->all[i].t >= at - 1 && s->all[i].t < at + 2);
  for (int k = 0; k < s->nall; k++)
    s->status[k] = s->all[k].t >= at - 1 && s->all[k].t <= at + 10 ? 2 : 0;
  i = pick(s, &urgent);
  check("then what began just before", urgent && s->all[i].num == LINES && s->all[i].t < at - 1 && s->all[i].t >= at - 4);
  memset(s->status, 0, (size_t)s->nall);
  i = s->ts[0].at[point_from(s, &s->ts[0], SONG_AT + 0.01)];
  static int g[GROUP_MAX];
  int n = group(s, i, g), other = 0;
  for (int k = 0; k < n; k++)
    other += s->all[g[k]].num != LINES;
  check("a second of a song is one read, with nothing of the other track", n >= 300 && !other);
  unlock(s);
  mkv_close(s);

  refuse = 0;
  s = start(10, -1);
  check("none chosen: both are read near the playhead",
        wait_here(s, LINES, 2, 58, 28) == 28 && wait_here(s, SONG, 10, 30, 2000) == 2000);
  mkv_close(s);
}
int main(void) {
  build(1, 0);
  selected();
  build(1, 9L << 20);
  MkvSession *s = start(10, 0);
  lock(s);
  check("an index of 10 MB is read", s->nall > 0 && !s->hasScan);
  unlock(s);
  mkv_close(s);
  build(0, 0);
  s = start(55, 0);
  check("no index: the lines near the playhead are found", wait_here(s, LINES, 55, 59.5, 2) == 2);
  mkv_close(s);
  static const unsigned long long ODD[] = { ~0ULL - 15, 0xFFFFF000ULL, 256, 1ULL << 40 }; /* -16 and -4096 as an int */
  for (int i = 0; i < 4; i++) {
    oddNum = ODD[i];
    build(1, 0);
    s = start(10, 0);
    if (wait_here(s, LINES, 2, 58, 28) != 28)
      check("a track number no file has: the other tracks are read", 0);
    mkv_close(s);
  }
  check("track numbers no file has: nothing breaks", 1);
  ms_sleep(200); /* (the sessions' threads end) */
  free(film.b);
  printf(fails ? "chosen track: %d FAILED\n" : "chosen track: all passed\n", fails);
  return fails != 0;
}
