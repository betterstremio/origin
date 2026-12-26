/* The Discord status end to end (core/discord.c with a stand-in player, settings and Discord): nothing is sent while
   the switch is off, the first film connects and is shown, a pause and a seek are told, a trailer is not, the film's
   end clears it, and turning the switch off clears it and lets go of the connection. Built with short waits
   (GAP_MS, RETRY_MS) instead of Discord's 15 s. */
#include "core/discord.h"
#include "screens/player.h"
#include "cJSON.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static int fails;
#define CHECK(c, ...)                     \
  do {                                    \
    if (!(c)) {                           \
      printf("FAIL line %d: ", __LINE__); \
      printf(__VA_ARGS__);                \
      printf("\n");                       \
      fails++;                            \
    }                                     \
  } while (0)

/* ---- the stand-ins ---- */
static int pState;
static double pPos, pDur;
static PlayerNow pNow;
static const char *swOn = "false";
static unsigned serial = 1;
int player_cast_state(double *pos, double *dur, char *title, int cap) {
  *pos = pPos;
  *dur = pDur;
  return pState;
}
int player_now(PlayerNow *out) {
  *out = pNow;
  return pState != 0;
}
const char *store_get(const char *key, const char *def) {
  return !strcmp(key, "discordStatus") ? swOn : def;
}
unsigned store_serial(void) {
  return serial;
}
static int kids;
int device_kids_active(void) {
  return kids;
}
int sb_is_imdb(const char *id) {
  return !strncmp(id, "tt", 2);
}
const char *T(const char *en) {
  return en;
}

/* ---- a stand-in Discord: what it got, in order ---- */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char frames[32][2048];
static int nframes, conns, closes;
static int lfd;
static int rd(int fd, unsigned *op, char *buf, size_t cap) {
  unsigned char h[8];
  unsigned len;
  if (recv(fd, h, 8, MSG_WAITALL) != 8)
    return -1;
  discord_frame_header(h, op, &len);
  if (len >= cap || (len && recv(fd, buf, len, MSG_WAITALL) != (ssize_t)len))
    return -1;
  buf[len] = 0;
  return 0;
}
static void *server(void *arg) {
  (void)arg;
  for (;;) {
    int fd = accept(lfd, NULL, NULL);
    if (fd < 0)
      return NULL;
    pthread_mutex_lock(&mu);
    conns++;
    pthread_mutex_unlock(&mu);
    char buf[2048];
    unsigned op;
    while (!rd(fd, &op, buf, sizeof buf)) {
      if (op == DISCORD_OP_HANDSHAKE) {
        const char *r = "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\",\"data\":{\"v\":1}}";
        unsigned char f[256];
        size_t n = discord_frame(f, sizeof f, DISCORD_OP_FRAME, r, strlen(r));
        send(fd, f, n, 0);
        continue;
      }
      pthread_mutex_lock(&mu);
      if (nframes < 32)
        snprintf(frames[nframes++], sizeof frames[0], "%s", buf);
      pthread_mutex_unlock(&mu);
    }
    close(fd);
    pthread_mutex_lock(&mu);
    closes++;
    pthread_mutex_unlock(&mu);
  }
}
static void ms_sleep(int ms) {
  struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 };
  nanosleep(&t, NULL);
}
/* ticks for up to ms (each tick 600 ms apart: the app checks twice a second) until Discord got frame n */
static const char *wait_frame(int n, int ms) {
  for (int t = 0; t <= ms; t += 50) {
    if (t % 600 == 0)
      discord_tick();
    pthread_mutex_lock(&mu);
    int have = nframes > n;
    pthread_mutex_unlock(&mu);
    if (have)
      return frames[n];
    ms_sleep(50);
  }
  return NULL;
}
static const cJSON *activity(const char *f, cJSON **root) {
  *root = cJSON_Parse(f);
  return cJSON_GetObjectItem(cJSON_GetObjectItem(*root, "args"), "activity");
}
static const char *field(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItem(o, k);
  return cJSON_IsString(v) ? v->valuestring : "";
}

int main(void) {
  char dir[] = "/tmp/dprsXXXXXX", path[128];
  if (!mkdtemp(dir))
    return 1;
  setenv("XDG_RUNTIME_DIR", dir, 1);
  snprintf(path, sizeof path, "%s/discord-ipc-0", dir);
  lfd = socket(AF_UNIX, SOCK_STREAM, 0);
  struct sockaddr_un a;
  memset(&a, 0, sizeof a);
  a.sun_family = AF_UNIX;
  snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
  if (bind(lfd, (struct sockaddr *)&a, sizeof a) || listen(lfd, 4))
    return 1;
  pthread_t t;
  pthread_create(&t, NULL, server, NULL);
  CHECK(discord_available(), "a build with an id");

  /* a film plays with the switch off: nothing */
  pState = 2, pPos = 600, pDur = 1200;
  snprintf(pNow.name, sizeof pNow.name, "The Big Bang Theory");
  snprintf(pNow.epTitle, sizeof pNow.epTitle, "The Retraction Reaction");
  snprintf(pNow.poster, sizeof pNow.poster, "https://image.tmdb.org/p.jpg");
  pNow.season = 11, pNow.episode = 2;
  CHECK(!wait_frame(0, 1300) && !conns, "switch off: Discord never reached");

  /* switched on, but in Kids mode: nothing */
  swOn = "true", serial++, kids = 1;
  CHECK(!wait_frame(0, 1300) && !conns, "Kids mode: Discord never reached");

  /* switched on: connected, shown */
  kids = 0;
  cJSON *r;
  const char *f = wait_frame(0, 2000);
  CHECK(f != NULL, "shown once on");
  const cJSON *ac = f ? activity(f, &r) : NULL;
  CHECK(ac && !strcmp(field(ac, "details"), "The Big Bang Theory") &&
            !strcmp(field(ac, "state"), "S11 E2: The Retraction Reaction") && cJSON_GetObjectItem(ac, "timestamps"),
        "the episode with its bar: %s", f ? f : "-");
  if (f)
    cJSON_Delete(r);

  /* paused: told, no bar (after the gap) */
  pState = 3;
  f = wait_frame(1, 4000);
  ac = f ? activity(f, &r) : NULL;
  CHECK(ac && strstr(field(ac, "state"), "Paused") && !cJSON_GetObjectItem(ac, "timestamps"), "paused: %s",
        f ? f : "-");
  if (f)
    cJSON_Delete(r);

  /* played on and sought ahead: the bar moves */
  pState = 2, pPos = 900;
  f = wait_frame(2, 4000);
  ac = f ? activity(f, &r) : NULL;
  const cJSON *ts = ac ? cJSON_GetObjectItem(ac, "timestamps") : NULL;
  double span = ts ? cJSON_GetObjectItem(ts, "end")->valuedouble - cJSON_GetObjectItem(ts, "start")->valuedouble : 0;
  CHECK(ts && span == 1200000, "playing again, the whole length on the bar: %s", f ? f : "-");
  if (f)
    cJSON_Delete(r);
  /* nothing changed: nothing more */
  CHECK(!wait_frame(3, 1300), "no change: nothing sent");

  /* a trailer: the status goes */
  pNow.trailer = 1;
  f = wait_frame(3, 4000);
  ac = f ? activity(f, &r) : NULL;
  CHECK(f && !ac, "a trailer: cleared: %s", f ? f : "-");
  if (f)
    cJSON_Delete(r);

  /* a film again, then it ends */
  pNow.trailer = 0, pNow.episode = 0, pNow.season = -1, pNow.epTitle[0] = 0;
  snprintf(pNow.name, sizeof pNow.name, "Dune");
  snprintf(pNow.id, sizeof pNow.id, "tt1160419");
  snprintf(pNow.poster, sizeof pNow.poster, "https://posters.example/my-key/tt1160419.jpg");
  f = wait_frame(4, 4000);
  CHECK(f && !strstr(f, "my-key") && strstr(f, "https://images.metahub.space/poster/medium/tt1160419/img"),
        "a private poster address is not sent: %s", f ? f : "-");
  ac = f ? activity(f, &r) : NULL;
  CHECK(ac && !strcmp(field(ac, "details"), "Dune") && !cJSON_GetObjectItem(ac, "state"), "a film: %s", f ? f : "-");
  if (f)
    cJSON_Delete(r);
  pState = 0;
  f = wait_frame(5, 1200); /* (at its tick: a clear does not wait out the gap after the update, GAP_MS here 2 s) */
  ac = f ? activity(f, &r) : NULL;
  CHECK(f && !ac, "ended: cleared at once");
  if (f)
    cJSON_Delete(r);

  /* switched off: told, and the connection let go */
  pState = 2;
  swOn = "false", serial++;
  f = wait_frame(6, 1200);
  ms_sleep(300);
  pthread_mutex_lock(&mu);
  CHECK(f && !strstr(f, "activity") && closes == 1 && conns == 1, "off: cleared and closed (%d %d)", conns, closes);
  pthread_mutex_unlock(&mu);

  close(lfd);
  unlink(path);
  rmdir(dir);
  if (fails) {
    printf("%d FAILED\n", fails);
    return 1;
  }
  printf("discord presence: all passed\n");
  return 0;
}
