/* The order the reader asks for lines in: those of the track that shows come before those of the others, and share one
   read when they lie close together. */
#include "core/mkvsubs.c"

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
  (void)r, (void)url, (void)start, (void)len, (void)out, (void)got, (void)total, (void)status, (void)timeout;
  return NR_NET;
}

enum { SONG = 1, CHOSEN = 2 };
static int fails;
static void check(const char *what, int ok) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  fails += !ok;
}
int main(void) {
  MkvSession *s = calloc(1, sizeof *s);
  static Track tr[2] = { { .num = SONG, .kind = 2 }, { .num = CHOSEN, .kind = 2 } };
  s->nts = 2;
  s->ts[0].tr = &tr[0];
  s->ts[1].tr = &tr[1];
  /* a song on another track, 200 pieces a second; a line every 2 s on the chosen one; a Cluster a second */
  s->all = calloc(30000, sizeof *s->all);
  s->status = calloc(30000, 1);
  for (int sec = 0; sec < 120; sec++)
    for (int k = 0; k < 200; k++) {
      s->all[s->nall++] = (Point) { sec + k / 200.0, 2, sec * 1000000LL, k * 200, SONG };
      if (sec % 2 == 0 && (k == 0 || k == 199))
        s->all[s->nall++] = (Point) { sec + k / 200.0, 2, sec * 1000000LL, k * 200 + 100, CHOSEN };
    }
  s->ts[1].total = 120;
  s->pos = 20;
  s->buffered = -1;
  int urgent = 0, g[96], first = -1, others = 0, reads = 0;

  s->sel = -1;
  int i = pick(s, &urgent);
  check("no track chosen: from the playhead on", urgent && i >= 0 && s->all[i].t == 20 - BEHIND_S);

  s->sel = CHOSEN;
  for (;;) { /* until everything near the playhead was asked for */
    i = pick(s, &urgent);
    if (i < 0 || !urgent)
      break;
    if (s->all[i].num != CHOSEN && first < 0)
      first = reads;
    if (s->all[i].num == CHOSEN && first >= 0)
      others++;
    int n = group(s, i, g);
    for (int k = 0; k < n; k++)
      s->status[g[k]] = 2;
    reads++;
  }
  /* 98 s of film around the playhead: 50 Clusters with lines of the chosen track */
  check("the chosen track's lines come before the others", first > 0 && !others);
  check("its lines in one Cluster share a read", first == 50);
  int left = 0;
  for (int k = 0; k < s->nall; k++)
    left += !s->status[k] && s->all[k].t >= 20 - BEHIND_S && s->all[k].t <= 20 + AHEAD_S;
  check("the other tracks near the playhead are read too", !left);
  check("then the rest of the chosen track, not urgent", i >= 0 && !urgent && s->all[i].num == CHOSEN);
  free(s->all);
  free(s->status);
  free(s);
  printf(fails ? "reading order: %d FAILED\n" : "reading order: all passed\n", fails);
  return fails != 0;
}
