/* Discord's "Watching" status (core/discord.h): the app thread compares what plays with what Discord was told, twice a
   second, and hands a change to a thread that talks with Discord. That thread connects only once there is something
   to show, says nothing to a Discord that is not running (it looks again every 20 s while a film plays), and sends at
   most one change every 15 s (Discord's own pace for a status: the latest one waits and goes then). */
#if SB_DISCORD
#include "core/discord.h"
#include "core/i18n.h"
#include "core/kidslock.h"
#include "core/sbthread.h"
#include "core/store.h"
#include "core/stremio.h"
#include "screens/player.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

/* the Discord application the status is shown as: Origin's own, or another one from tools/build.sh
   (SB_DISCORD_CLIENT_ID in the environment, or DISCORD_CLIENT_ID= in the keys file); "0": none, and nothing here runs
 */
#ifndef SB_DISCORD_CLIENT_ID
#define SB_DISCORD_CLIENT_ID "1584841731268939869"
#endif
#ifndef GAP_MS
#define GAP_MS 15000
#endif
#ifndef RETRY_MS
#define RETRY_MS 20000
#endif
#define REFUSED_RETRY_MS 120000 /* (an id Discord does not take: it is not asked again and again) */

int discord_available(void) {
  return SB_DISCORD_CLIENT_ID[0] && strcmp(SB_DISCORD_CLIENT_ID, "0") && !getenv("SB_NO_DISCORD");
}

static long long now_ms(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

/* ---- the thread that talks with Discord ---- */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static struct {
  unsigned gen;
  int on, show;
  DiscordActivity a;
} want;
static int threadUp;
static char buf[8192];

static int greet(DiscordConn *c, int *refused) {
  static int said;
  unsigned op = 0;
  *refused = 0;
  if (discord_ipc_open(c))
    return -1; /* (no Discord: nothing said) */
  char *j = discord_handshake_json(SB_DISCORD_CLIENT_ID);
  int r = !j || discord_ipc_write(c, DISCORD_OP_HANDSHAKE, j) ? -1 : discord_ipc_read(c, &op, buf, sizeof buf, 3000);
  free(j);
  if (r == 1 && op == DISCORD_OP_FRAME && strstr(buf, "\"READY\"")) {
    if (!said++)
      fprintf(stderr, "[discord] connected\n");
    return 0;
  }
  if (r == 1 && op == DISCORD_OP_CLOSE) {
    *refused = 1;
    fprintf(stderr, "[discord] refused: %.200s\n", buf);
  }
  discord_ipc_close(c);
  return -1;
}
/* what Discord sent meanwhile: a ping is answered, a close or a lost connection is -1 */
static int drain(DiscordConn *c) {
  unsigned op;
  int r;
  while ((r = discord_ipc_read(c, &op, buf, sizeof buf, 0)) == 1) {
    if (op == DISCORD_OP_CLOSE || (op == DISCORD_OP_PING && discord_ipc_write(c, DISCORD_OP_PONG, buf)))
      return -1;
    if (op == DISCORD_OP_FRAME && strstr(buf, "\"evt\":\"ERROR\""))
      fprintf(stderr, "[discord] %.200s\n", buf);
  }
  return r < 0 ? -1 : 0;
}
static void *worker(void *arg) {
  (void)arg;
  DiscordConn c = { -1 };
  unsigned done = 0, nonce = 0;
  long long lastSend = 0, nextTry = 0;
  int shown = 0, again = 0; /* again: the connection went while something showed, so it is said again on the next */
#ifdef _WIN32
  long pid = (long)GetCurrentProcessId();
#else
  long pid = (long)getpid();
#endif
  for (;;) {
    pthread_mutex_lock(&mu);
    long long now = now_ms(), wake = -1; /* -1: until there is a change */
    if (want.gen != done || again)
      wake = c.h != -1 ? (want.on && want.show ? lastSend + GAP_MS : now) : want.on && want.show ? nextTry : now;
    if (c.h != -1 && (wake < 0 || wake > now + 1000))
      wake = now + 1000; /* (Discord's pings answered) */
    if (wake < 0)
      pthread_cond_wait(&cv, &mu);
    else if (wake > now) {
      struct timespec ts = { (time_t)(wake / 1000), (long)(wake % 1000) * 1000000 };
      pthread_cond_timedwait(&cv, &mu, &ts);
    }
    unsigned gen = want.gen;
    int on = want.on, show = want.on && want.show;
    DiscordActivity a = want.a;
    pthread_mutex_unlock(&mu);
    now = now_ms();
    if (c.h != -1 && drain(&c)) {
      discord_ipc_close(&c);
      again = shown;
      shown = 0;
      nextTry = now + 2000;
    }
    if (gen == done && !again)
      continue;
    if (c.h == -1) {
      if (!show) { /* (no connection: Discord shows nothing of ours) */
        done = gen;
        again = 0;
        continue;
      }
      int refused;
      if (now < nextTry)
        continue;
      if (greet(&c, &refused)) {
        nextTry = now + (refused ? REFUSED_RETRY_MS : RETRY_MS);
        continue;
      }
    }
    if (show && now - lastSend < GAP_MS && now >= lastSend)
      continue; /* (a clear goes at once: the status leaves when the switch is turned off, not up to 15 s later) */
    char *j = discord_activity_json(show ? &a : NULL, pid, ++nonce);
    int bad = !j || discord_ipc_write(&c, DISCORD_OP_FRAME, j);
    free(j);
    lastSend = now;
    if (bad) {
      discord_ipc_close(&c);
      again = show;
      shown = 0;
      nextTry = now + 2000;
      continue;
    }
    done = gen;
    again = 0;
    shown = show;
    if (!on)
      discord_ipc_close(&c); /* switched off: the status cleared, the connection goes too */
  }
  return NULL;
}
static void post(int on, const DiscordActivity *a) {
  pthread_mutex_lock(&mu);
  want.gen++;
  want.on = on;
  want.show = a != NULL;
  if (a)
    want.a = *a;
  if (!threadUp) {
    pthread_t t;
    if (!sb_thread_start(&t, worker, NULL)) {
      pthread_detach(t);
      threadUp = 1;
    }
  }
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
}

/* ---- the app thread ---- */
void discord_tick(void) {
  static long long checkAt, liveSince;
  static unsigned serial;
  static int sw, shown, wasOn;
  static DiscordActivity last;
  static char liveName[256];
  if (!discord_available())
    return;
  long long now = now_ms();
  if (now >= checkAt && now - checkAt < 500)
    return;
  checkAt = now;
  if (store_serial() != serial || !serial) {
    serial = store_serial();
    sw = !strcmp(store_get("discordStatus", "false"), "true");
  }
  int on = sw && !device_kids_active(); /* (never what a child watches) */
  DiscordActivity a;
  PlayerNow pn;
  double pos = 0, dur = 0;
  int st = on ? player_cast_state(&pos, &dur, NULL, 0) : 0, show = 0;
  if (st >= 1 && st <= 3 && player_now(&pn) && !pn.trailer) {
    if (pn.channel && strcmp(liveName, pn.name)) {
      snprintf(liveName, sizeof liveName, "%s", pn.name);
      liveSince = now;
    }
    if (st == 1)
      return; /* loading or buffering: what was said stands until it plays */
    if (!discord_picture_ok(pn.poster) && sb_is_imdb(pn.id)) /* (a private address: the title's public poster) */
      snprintf(pn.poster, sizeof pn.poster, "https://images.metahub.space/poster/medium/%s/img", pn.id);
    discord_activity_make(&a, pn.name, pn.season, pn.episode, pn.epTitle, pn.poster, st == 3, T("Paused"), pn.channel,
                          liveSince, pos, dur, now);
    show = 1;
  } else
    liveName[0] = 0;
  /* a change: another title or episode, played or paused, or the bar off by more than 5 s (a seek, a speed) */
  if (show == shown && on == wasOn && (!show || discord_activity_same(&a, &last, 5000)))
    return;
  shown = show;
  wasOn = on;
  if (show)
    last = a;
  if (show || threadUp)
    post(on, show ? &a : NULL);
}
#endif
