/* The state's writes: a pump behind a long queue of cache pictures still ends with the newest state.json (no older copy
   lands over it), the file is whole JSON, and no .tmp is left in the folder. */
#include "core/store.h"
#include <SDL2/SDL.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
void plat_thread_background(int nice) {
  (void)nice;
}
static int fails;
#define CHECK(c, what)                               \
  do {                                               \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)
static int tmp_left(const char *dir) {
  int n = 0;
  DIR *d = opendir(dir);
  struct dirent *e;
  while (d && (e = readdir(d)))
    if (strstr(e->d_name, ".tmp"))
      n++;
  if (d)
    closedir(d);
  return n;
}
static int state_has(const char *dir, const char *needle) {
  char p[1300];
  snprintf(p, sizeof p, "%s/state.json", dir);
  FILE *f = fopen(p, "rb");
  if (!f)
    return 0;
  char b[4096];
  size_t n = fread(b, 1, sizeof b - 1, f);
  fclose(f);
  b[n] = 0;
  return b[0] == '{' && n && b[n - 1] == '}' && strstr(b, needle) != NULL;
}
int main(int argc, char **argv) {
  const char *base = argc > 1 ? argv[1] : "/tmp";
  char d[1200];
  snprintf(d, sizeof d, "%s/sw", base);
  mkdir(d, 0755);
  store_init(d);
  unsigned char *pic = calloc(1, 96 * 1024);
  for (int i = 0; i < 150; i++) {
    char k[40];
    snprintf(k, sizeof k, "picture-%d", i);
    cache_write(k, pic, 96 * 1024);
  }
  /* three saves one after another, each pumped: the last one must be the file that stays */
  for (int i = 1; i <= 3; i++) {
    char v[16];
    snprintf(v, sizeof v, "v%d", i);
    store_set("marker", v);
    SDL_Delay(1600);
    store_pump();
  }
  store_flush();
  for (int w = 0; w < 300 && tmp_left(d); w++) /* (the writer thread finishing the pictures) */
    SDL_Delay(100);
  SDL_Delay(300);
  CHECK(state_has(d, "\"marker\":\"v3\""), "the newest state is the one in state.json");
  CHECK(tmp_left(d) == 0, "no .tmp is left behind");
  store_init(d);
  CHECK(!strcmp(store_get("marker", ""), "v3"), "a new start reads the newest state back");
  /* a write that fails (a folder that takes no new file) is tried again, and the state is saved once the folder allows
   * it */
  if (geteuid() != 0) { /* (root writes in a folder whatever its mode) */
    store_set("marker", "v4");
    chmod(d, 0555);
    SDL_Delay(1600);
    store_pump(); /* the writer thread fails to write it */
    SDL_Delay(300);
    store_pump(); /* takes the failure: the state is to be saved again, after 3 s */
    chmod(d, 0755);
    SDL_Delay(3100);
    store_pump();
    for (int w = 0; w < 30 && !state_has(d, "\"marker\":\"v4\""); w++)
      SDL_Delay(100);
    CHECK(state_has(d, "\"marker\":\"v4\""), "a failed write is made again, and the last state reaches the disk");
    CHECK(tmp_left(d) == 0, "no .tmp is left behind by the failed writes");
  }
  free(pic);
  printf(fails ? "FAILED\n" : "ALL PASSED\n");
  return fails != 0;
}
