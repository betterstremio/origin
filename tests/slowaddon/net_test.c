/* One addon that takes every request and never answers, first in line, and the others behind it: net.c's quick requests
   against tests/slowaddon/server.py. Run by tests/slowaddon/run.sh */
#include "../../src/core/net.c"
unsigned SDL_GetTicks(void) {
  return (unsigned)ms_now();
}
const char *plat_device_name(void) {
  return "test";
}
int plat_mem_total_mb(void) {
  return 2048;
}
void plat_thread_background(int level) {
  (void)level;
}
const char *update_current(void) {
  return "0";
}
static int back[3];
static double last[3]; /* by addon: the answers so far, and when the last came */
static unsigned long long t0;
static void on_answer(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b;
  (void)n;
  int k = (int)(intptr_t)ud;
  if ((st == 200) != (k > 0))
    printf("addon %d: status %d\n", k, st);
  back[k]++;
  last[k] = (double)(ms_now() - t0) / 1000;
}
static void ask(const char *base, const char *addon, int n, int k) {
  for (int i = 0; i < n; i++) {
    char u[200];
    snprintf(u, sizeof u, "%s/%s/catalog/movie/c%d.json", base, addon, i);
    net_get_timeout(u, 4000, on_answer, (void *)(intptr_t)k);
  }
}
static void run(double s, int k, int n) { /* until k has had n answers, s seconds at most */
  while ((back[k] < n) && (double)(ms_now() - t0) / 1000 < s) {
    net_pump();
    struct timespec ts = { 0, 2000000 };
    nanosleep(&ts, NULL);
  }
}
int main(int argc, char **argv) {
  char base[64], other[64];
  if (argc < 2 || net_init(NULL) != 1)
    return 1;
  snprintf(base, sizeof base, "http://127.0.0.1:%s", argv[1]);
  snprintf(other, sizeof other, "http://localhost:%s", argv[1]); /* (another host: no connection in common) */
  t0 = ms_now();
  ask(other, "hang", 8, 0);
  ask(base, "good", 20, 1);
  ask(base, "late", 3, 2); /* (it answers after a second) */
  run(3, 1, 20);
  printf("20 answers of the good addon behind 8 that hang: %.2f s\n", last[1]);
  int ok = back[1] == 20 && last[1] < 1.5;
  run(3.5, 2, 3);
  printf("3 of a slow one: %.2f s\n", last[2]);
  ok &= back[2] == 3 && !back[0];
  run(6, 0, 2);
  printf("the first that hang failed after their 4 s: %.2f s\n", last[0]);
  ok &= back[0] == 2 && !net_link_down(); /* (it took the connections: the network is not what is wrong) */
  if (!ok)
    printf("answers %d %d %d, link %d\n", back[0], back[1], back[2], net_link_down());
  /* an addon whose server is gone fails with all its rows at once: that looks like a lost network, until the host that
     answered before is asked. (A name under localhost: 127.0.0.1 itself answers with no network too) */
  char other_net[64];
  snprintf(other_net, sizeof other_net, "http://good.localhost:%s", argv[1]);
  ask(other_net, "good", 1, 1);
  run(30, 1, 21);
  for (int i = 0; i < 100 && back[0] < 8; i++) /* (the rest of those that hang) */
    run((double)(ms_now() - t0) / 1000 + 0.25, 0, 8);
  int was = back[0];
  ask("http://gone.localhost:1", "x", 6, 0); /* (nothing listens there) */
  run((double)(ms_now() - t0) / 1000 + 5, 0, was + 6);
  int down = net_link_down();
  net_link_probe();
  for (int i = 0; i < 1500 && net_link_down(); i++) {
    net_pump();
    nanosleep(&(struct timespec){ 0, 2000000 }, NULL);
  }
  printf("a dead addon with 6 rows: link %d, after a probe: %d\n", down, net_link_down());
  ok &= down && !net_link_down();
  puts(ok ? "slow addon requests passed" : "FAILED");
  return !ok;
}
