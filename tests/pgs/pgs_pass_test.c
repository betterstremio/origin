/* What is kept of a film as it passes (mkv_passed in core/mkvsubs.c) stays within its bounds, whatever the file is
   like: a Cluster full of large pictures, requests that keep breaking off, Clusters with next to nothing in them. And
   after each of them an ordinary Cluster is still kept whole. Built and run by tests/pgs/run.sh. */
#include "../../src/core/mkvsubs.c"

static int bad;
#define CHECK(c)                                    \
  do {                                              \
    if (!(c)) {                                     \
      printf("FAILED line %d: %s\n", __LINE__, #c); \
      bad++;                                        \
    }                                               \
  } while (0)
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
int net_range_get(NetRange *r, const char *url, long long start, long len, unsigned char **out, long *got,
                  long long *total, int *status, int timeoutMs) {
  (void)r, (void)url, (void)start, (void)len, (void)out, (void)got, (void)total, (void)status, (void)timeoutMs;
  return NR_NET;
}
void plat_thread_background(int level) {
  (void)level;
}

enum { TRACK = 5 };
static MkvSession *S;
static long long at; /* the place in the file */
static unsigned conn;
static long most;
static void begin(void) {
  S = calloc(1, sizeof *S);
  pthread_mutex_init(&S->mu, NULL);
  pthread_cond_init(&S->cv, NULL);
  S->info.tscale = 1000000;
  S->info.ntr = 1;
  S->info.tr[0].type = 17;
  S->info.tr[0].num = TRACK;
  S->info.tr[0].kind = 3;
  S->info.tr[0].unindexed = 1;
  S->listed = S->passKnown = 1;
  S->passNum[TRACK] = 1;
  S->state = MKV_HARVESTING;
  S->wantN = S->sel = -1;
  at = 100000;
  conn = 1;
}
static void end_(void) {
  session_free(S);
}
static void give(const unsigned char *p, long n) {
  mkv_passed(S, conn, at, p, (size_t)n);
  at += n;
  if (S->pkBytes > most)
    most = S->pkBytes;
}
static long held(void) { /* what is really there */
  long n = 0;
  for (int i = 0; i < S->npk; i++)
    n += S->pk[i].n;
  return n;
}
static void head(unsigned id, long size) {
  unsigned char t[12];
  int l = id > 0xFFFFFF ? 4 : 1, n = 0;
  while (l--)
    t[n++] = (unsigned char)(id >> (8 * l));
  t[n++] = 0x08; /* a size of 5 bytes */
  for (int i = 3; i >= 0; i--)
    t[n++] = (unsigned char)((unsigned long)size >> (8 * i));
  give(t, n);
}
#define BLOCK(n) (1 + 5 + 4 + (n))
static void picture(long n) {
  static unsigned char z[1 << 20];
  head(ID_SIMPLEBLOCK, 4 + n);
  give((const unsigned char *)"\x85\0\0\0", 4);
  give(z, n);
}
/* a Cluster of k pictures of n bytes, of which `made` are there before the request breaks off */
static long long cluster(int second, int k, long n, int made) {
  long long cl = at;
  unsigned char t[6] = { ID_TIMESTAMP, 0x84, 0, 0, (unsigned char)(second * 1000 >> 8), (unsigned char)(second * 1000) };
  head(ID_CLUSTER, 6 + k * BLOCK(n));
  give(t, 6);
  for (int i = 0; i < made; i++)
    picture(n);
  if (made < k) {
    mkv_passed(S, conn++, at, NULL, 0);
    at += (k - made) * BLOCK(n) + 777;
  }
  return cl;
}
static int whole(long long cl, int k) { /* known, with its k blocks */
  int is = 0, n = 0;
  for (int i = 0; i < S->npc; i++)
    is |= S->pc[i].cl == cl;
  for (int i = 0; i < S->npk; i++)
    n += S->pk[i].cl == cl;
  return is && n == k;
}
static void ordinary(void) {
  long long cl = cluster(3, 2, 30000, 2);
  cluster(4, 1, 100, 1); /* (its beginning says that the one before is over) */
  CHECK(whole(cl, 2));
  CHECK(S->pkBytes == held() && S->pkBytes <= PASS_KEEP);
}

int main(void) {
  begin();
  long long big = cluster(1, 60, 900000, 60); /* 54 MB of pictures in one */
  ordinary();
  CHECK(!whole(big, 60) && most <= PASS_KEEP);
  for (int i = 0; i < S->npc; i++)
    CHECK(S->pc[i].cl != big); /* (some of it was left out: not known, so it is read again) */
  end_();
  begin();
  most = 0;
  for (int i = 0; i < 40; i++) /* each leaves 1.8 MB behind that belong to no Cluster known */
    cluster(1, 3, 900000, 2);
  ordinary();
  CHECK(most <= PASS_KEEP);
  end_();
  begin();
  for (int i = 0; i < 30000; i++)
    cluster(1, 0, 0, 0);
  CHECK(S->npc <= PASS_CLUSTERS);
  for (int i = 0; i < 30; i++)
    cluster(1, 2000, 1, 2000);
  CHECK(S->npk <= PASS_BLOCKS);
  ordinary();
  end_();
  if (bad)
    return 1;
  puts("what is kept of a passing film: all passed");
  return 0;
}
