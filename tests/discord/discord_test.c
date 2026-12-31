/* The Discord status (core/discord.h): the frames' bytes, the activity built from what plays (an episode's line, the
   poster kept only when Discord can take it, the bar's ends, Paused, a channel with no end, long and short names), its
   JSON (escaped, whole-number times), and the connection against a stand-in Discord on a Unix socket: the handshake,
   an activity, a ping answered, and a Discord that goes. */
#include "core/discord.h"
#include "cJSON.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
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

static int utf8_ok(const char *s) {
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
    int n = *p < 0x80 ? 0 : (*p & 0xE0) == 0xC0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : (*p & 0xF8) == 0xF0 ? 3 : -1;
    if (n < 0)
      return 0;
    p++;
    for (int i = 0; i < n; i++, p++)
      if ((*p & 0xC0) != 0x80)
        return 0;
  }
  return 1;
}

static void test_frames(void) {
  unsigned char f[16];
  size_t n = discord_frame(f, sizeof f, DISCORD_OP_FRAME, "{}", 2);
  static const unsigned char want[] = { 1, 0, 0, 0, 2, 0, 0, 0, '{', '}' };
  CHECK(n == 10 && !memcmp(f, want, 10), "frame bytes (%zu)", n);
  unsigned op, len;
  unsigned char h[8] = { 3, 0, 0, 0, 0x34, 0x12, 0x01, 0 };
  discord_frame_header(h, &op, &len);
  CHECK(op == 3 && len == 0x011234, "header %u %u", op, len);
  CHECK(!discord_frame(f, sizeof f, 1, "0123456789", 10), "a frame larger than the room is refused");
}

#define NOW 1700000000000LL
static void test_activity(void) {
  DiscordActivity a, b;
  discord_activity_make(&a, "The Big Bang Theory", 11, 2, "The Retraction Reaction", "https://image.tmdb.org/p.jpg", 0,
                        "Paused", 0, 0, 600, 1200, NOW);
  CHECK(!strcmp(a.details, "The Big Bang Theory"), "details %s", a.details);
  CHECK(!strcmp(a.state, "S11 E2: The Retraction Reaction"), "state %s", a.state);
  CHECK(a.start == NOW - 600000 && a.end == NOW + 600000, "bar %lld %lld", a.start, a.end);
  CHECK(!strcmp(a.image, "https://image.tmdb.org/p.jpg") && !strcmp(a.imageText, "The Big Bang Theory"), "image");
  discord_activity_make(&b, "The Big Bang Theory", 11, 2, "The Retraction Reaction", "https://image.tmdb.org/p.jpg", 0,
                        "Paused", 0, 0, 603, 1200, NOW + 3000);
  CHECK(discord_activity_same(&a, &b, 5000), "playing on: the same");
  discord_activity_make(&b, "The Big Bang Theory", 11, 2, "The Retraction Reaction", "https://image.tmdb.org/p.jpg", 0,
                        "Paused", 0, 0, 900, 1200, NOW + 3000);
  CHECK(!discord_activity_same(&a, &b, 5000), "a seek: told again");

  discord_activity_make(&b, "The Big Bang Theory", 11, 2, "The Retraction Reaction", "https://image.tmdb.org/p.jpg", 1,
                        "Paused", 0, 0, 600, 1200, NOW);
  CHECK(!strcmp(b.state, "S11 E2: The Retraction Reaction \xc2\xb7 Paused") && !b.start && !b.end, "paused %s",
        b.state);
  CHECK(!discord_activity_same(&a, &b, 5000), "paused differs");

  discord_activity_make(&a, "Dune", 0, 0, "", "http://img.example/p.jpg", 0, "Paused", 0, 0, 10, 0, NOW);
  CHECK(!a.state[0] && !a.image[0] && a.start == NOW - 10000 && !a.end, "film, no length, http poster");
  discord_activity_make(&a, "Dune", 0, 0, "", "https://image.tmdb.org/\"x.jpg", 1, "Pausa", 0, 0, 10, 100, NOW);
  CHECK(!strcmp(a.state, "Pausa") && !a.image[0], "film paused %s, odd poster dropped", a.state);
  discord_activity_make(&a, "Anime", -1, 5, "", "", 0, "Paused", 0, 0, 1, 2, NOW);
  CHECK(!strcmp(a.state, "E5"), "no season %s", a.state);
  discord_activity_make(&a, "Blender", -1, 0, "Big Buck Bunny", "", 0, "Paused", 0, 0, 1, 2, NOW);
  CHECK(!strcmp(a.details, "Blender") && !strcmp(a.state, "Big Buck Bunny"), "a channel's video: its name %s", a.state);
  discord_activity_make(&a, "News 24", 0, 0, "", "", 0, "Paused", 1, NOW - 60000, 30, 0, NOW);
  CHECK(a.start == NOW - 60000 && !a.end, "channel: since it opened, no end");

  CHECK(discord_picture_ok("https://images.metahub.space/poster/medium/tt1160419/img"), "a public poster");
  CHECK(!discord_picture_ok("https://api.ratingposterdb.com/t0-key/imdb/poster-default/tt1160419.jpg"), "a key's poster");
  CHECK(!discord_picture_ok("https://image.tmdb.org.example/p.jpg") && !discord_picture_ok("https://image.tmdb.org@x.example/p") &&
            !discord_picture_ok("http://image.tmdb.org/p.jpg") && !discord_picture_ok(NULL),
        "not that server");
  char longp[400] = "https://image.tmdb.org/";
  memset(longp + 20, 'a', 300);
  longp[320] = 0;
  discord_activity_make(&a, "Dune", 0, 0, "", longp, 0, "Paused", 0, 0, 1, 2, NOW);
  CHECK(!a.image[0], "a poster address too long is dropped");

  char name[400];
  memset(name, 'x', 300);
  name[300] = 0;
  discord_activity_make(&a, name, 0, 0, "", "", 0, "Paused", 0, 0, 1, 2, NOW);
  CHECK(strlen(a.details) <= DISCORD_TEXT_MAX && strstr(a.details, "\xe2\x80\xa6"), "long name cut (%zu)",
        strlen(a.details));
  name[0] = 0;
  for (int i = 0; i < 100; i++)
    strcat(name, "\xc3\xa9"); /* é, 2 bytes each */
  discord_activity_make(&a, name, 0, 0, "", "", 0, "Paused", 0, 0, 1, 2, NOW);
  CHECK(strlen(a.details) <= DISCORD_TEXT_MAX && utf8_ok(a.details), "cut on a character's boundary");
  discord_activity_make(&a, "M", 0, 0, "", "", 0, "Paused", 0, 0, 1, 2, NOW);
  CHECK(!a.details[0], "one character: left out (Discord wants 2)");
  discord_activity_make(&a, "\xe6\x97\xa5", 0, 0, "", "", 0, "Paused", 0, 0, 1, 2, NOW);
  CHECK(!a.details[0], "one character of 3 bytes: left out too");
}

static void test_json(void) {
  DiscordActivity a;
  discord_activity_make(&a, "Say \"hi\" \\ now\n", 1, 3, "Ep\xc3\xa9", "https://image.tmdb.org/p.jpg", 0, "Paused", 0, 0,
                        600, 1200, NOW);
  char *j = discord_activity_json(&a, 4242, 7);
  cJSON *o = cJSON_Parse(j);
  CHECK(o != NULL, "JSON parses: %s", j);
  const cJSON *args = cJSON_GetObjectItem(o, "args"), *ac = cJSON_GetObjectItem(args, "activity");
  CHECK(!strcmp(cJSON_GetObjectItem(o, "cmd")->valuestring, "SET_ACTIVITY"), "cmd");
  CHECK(!strcmp(cJSON_GetObjectItem(o, "nonce")->valuestring, "7"), "nonce");
  CHECK(cJSON_GetObjectItem(args, "pid")->valuedouble == 4242, "pid");
  CHECK(cJSON_GetObjectItem(ac, "type")->valueint == 3, "Watching");
  CHECK(cJSON_GetObjectItem(ac, "status_display_type")->valueint == 2, "the status names the title");
  CHECK(!strcmp(cJSON_GetObjectItem(ac, "details")->valuestring, "Say \"hi\" \\ now\n"), "escaped and back: %s",
        cJSON_GetObjectItem(ac, "details")->valuestring);
  CHECK(!strcmp(cJSON_GetObjectItem(ac, "state")->valuestring, "S1 E3: Ep\xc3\xa9"), "state");
  CHECK(strstr(j, "\"start\":1699999400000") && strstr(j, "\"end\":1700000600000"), "whole-number times: %s", j);
  const cJSON *as = cJSON_GetObjectItem(ac, "assets");
  CHECK(as && !strcmp(cJSON_GetObjectItem(as, "large_image")->valuestring, "https://image.tmdb.org/p.jpg") &&
            !strcmp(cJSON_GetObjectItem(as, "small_image")->valuestring, "logo") &&
            !strcmp(cJSON_GetObjectItem(as, "small_text")->valuestring, "Better Stremio Origin"),
        "poster, the logo in its corner");
  cJSON_Delete(o);
  free(j);

  discord_activity_make(&a, "M", 0, 0, "", "", 1, "", 0, 0, 1, 2, NOW);
  j = discord_activity_json(&a, 1, 8);
  CHECK(!strstr(j, "details") && !strstr(j, "status_display_type") && !strstr(j, "timestamps") &&
            !strstr(j, "\"state\"") && !strstr(j, "small_image") &&
            strstr(j, "\"assets\":{\"large_image\":\"logo\",\"large_text\":\"Better Stremio Origin\"}"),
        "empty fields left out, the logo alone: %s", j);
  free(j);
  j = discord_activity_json(NULL, 99, 9);
  CHECK(!strcmp(j, "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":99},\"nonce\":\"9\"}"), "clear: %s", j);
  free(j);
  j = discord_handshake_json("123456789012345678");
  CHECK(!strcmp(j, "{\"v\":1,\"client_id\":\"123456789012345678\"}"), "handshake: %s", j);
  free(j);
}

/* ---- a stand-in Discord ---- */
static int lfd;
static char got[3][4096];
static unsigned gotOp[3];
static int srv_read(int fd, unsigned *op, char *buf, size_t cap) {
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
static void srv_write(int fd, unsigned op, const char *json) {
  unsigned char f[4096];
  size_t n = discord_frame(f, sizeof f, op, json, strlen(json));
  if (send(fd, f, n, 0) != (ssize_t)n)
    printf("server: short write\n");
}
static void *server(void *arg) {
  (void)arg;
  int fd = accept(lfd, NULL, NULL);
  if (fd < 0)
    return NULL;
  for (int i = 0; i < 3; i++) {
    if (srv_read(fd, &gotOp[i], got[i], sizeof got[i]))
      break;
    if (i == 0)
      srv_write(fd, DISCORD_OP_FRAME, "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\",\"data\":{\"v\":1}}");
    if (i == 1)
      srv_write(fd, DISCORD_OP_PING, "{\"n\":5}");
  }
  close(fd); /* (Discord quits) */
  return NULL;
}
static void test_ipc(void) {
  char dir[] = "/tmp/dipcXXXXXX", path[128];
  if (!mkdtemp(dir)) {
    CHECK(0, "mkdtemp");
    return;
  }
  setenv("XDG_RUNTIME_DIR", dir, 1);
  snprintf(path, sizeof path, "%s/discord-ipc-0", dir);
  lfd = socket(AF_UNIX, SOCK_STREAM, 0);
  struct sockaddr_un a;
  memset(&a, 0, sizeof a);
  a.sun_family = AF_UNIX;
  snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
  if (bind(lfd, (struct sockaddr *)&a, sizeof a) || listen(lfd, 1)) {
    CHECK(0, "the stand-in's socket");
    return;
  }
  pthread_t t;
  pthread_create(&t, NULL, server, NULL);
  DiscordConn c;
  unsigned op;
  char buf[256];
  CHECK(!discord_ipc_open(&c), "connects to discord-ipc-0 in $XDG_RUNTIME_DIR");
  char *j = discord_handshake_json("42");
  CHECK(!discord_ipc_write(&c, DISCORD_OP_HANDSHAKE, j), "handshake sent");
  free(j);
  CHECK(discord_ipc_read(&c, &op, buf, sizeof buf, 2000) == 1 && op == DISCORD_OP_FRAME && strstr(buf, "READY"),
        "READY");
  CHECK(discord_ipc_read(&c, &op, buf, sizeof buf, 0) == 0, "nothing more: no wait");
  DiscordActivity ac;
  discord_activity_make(&ac, "Dune", 0, 0, "", "", 0, "Paused", 0, 0, 1, 2, NOW);
  j = discord_activity_json(&ac, 1, 1);
  CHECK(!discord_ipc_write(&c, DISCORD_OP_FRAME, j), "activity sent");
  CHECK(discord_ipc_read(&c, &op, buf, 6, 2000) == 1 && op == DISCORD_OP_PING && !strcmp(buf, "{\"n\":"),
        "a ping, cut to the room: %s", buf);
  CHECK(!discord_ipc_write(&c, DISCORD_OP_PONG, "{\"n\":5}"), "pong sent");
  CHECK(discord_ipc_read(&c, &op, buf, sizeof buf, 2000) == -1, "Discord gone");
  discord_ipc_close(&c);
  pthread_join(t, NULL);
  CHECK(gotOp[0] == DISCORD_OP_HANDSHAKE && !strcmp(got[0], "{\"v\":1,\"client_id\":\"42\"}"), "server got %s", got[0]);
  CHECK(gotOp[1] == DISCORD_OP_FRAME && !strcmp(got[1], j), "server got the activity");
  CHECK(gotOp[2] == DISCORD_OP_PONG && !strcmp(got[2], "{\"n\":5}"), "server got the pong");
  free(j);
  close(lfd);
  unlink(path);
  rmdir(dir);
}

int main(void) {
  test_frames();
  test_activity();
  test_json();
  test_ipc();
  if (fails) {
    printf("%d FAILED\n", fails);
    return 1;
  }
  printf("discord: all passed\n");
  return 0;
}
