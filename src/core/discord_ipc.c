/* The local connection to the Discord app (core/discord.h): a Unix socket on a Mac and on Linux, a named pipe on
   Windows, discord-ipc-0 to 9 (several Discords: the first that answers). Reads never wait past their time, so the
   thread that talks with Discord is never stuck on it. */
#if SB_DISCORD
#include "core/discord.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0 /* the Mac: SO_NOSIGPIPE on the socket instead */
#endif
#endif

#ifdef _WIN32
#define H(c) ((HANDLE)(intptr_t)(c)->h)
int discord_ipc_open(DiscordConn *c) {
  c->h = -1;
  for (int i = 0; i < 10; i++) {
    wchar_t name[40];
    swprintf(name, 40, L"\\\\.\\pipe\\discord-ipc-%d", i);
    HANDLE p = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (p != INVALID_HANDLE_VALUE) {
      c->h = (long long)(intptr_t)p;
      return 0;
    }
  }
  return -1;
}
/* (no timeout here, unlike the socket's 2 s: a Discord that stops reading holds the status thread, never the UI one,
   which only takes the mutex briefly in discord_tick) */
static int write_all(DiscordConn *c, const unsigned char *b, size_t n) {
  while (n) {
    DWORD w = 0;
    if (!WriteFile(H(c), b, (DWORD)n, &w, NULL) || !w)
      return -1;
    b += w;
    n -= w;
  }
  return 0;
}
/* n bytes within waitMs: 1 read, 0 none had come (only when nothing at all came), -1 gone or cut short */
static int read_all(DiscordConn *c, unsigned char *b, size_t n, int waitMs) {
  size_t got = 0;
  DWORD t0 = GetTickCount();
  while (got < n) {
    DWORD avail = 0;
    if (!PeekNamedPipe(H(c), NULL, 0, NULL, &avail, NULL))
      return -1;
    if (!avail) {
      if ((int)(GetTickCount() - t0) >= waitMs)
        return got ? -1 : 0;
      Sleep(10);
      continue;
    }
    DWORD r = 0, want = (DWORD)(n - got < avail ? n - got : avail);
    if (!ReadFile(H(c), b + got, want, &r, NULL) || !r)
      return -1;
    got += r;
  }
  return 1;
}
void discord_ipc_close(DiscordConn *c) {
  if (c->h != -1)
    CloseHandle(H(c));
  c->h = -1;
}
#else
static int try_path(DiscordConn *c, const char *path) {
  struct sockaddr_un a;
  if (strlen(path) >= sizeof a.sun_path)
    return -1;
  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
  struct timeval tv = { 2, 0 }; /* (a Discord that stops reading: the write gives up) */
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  memset(&a, 0, sizeof a);
  a.sun_family = AF_UNIX;
  snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
  if (connect(fd, (struct sockaddr *)&a, sizeof a)) {
    close(fd);
    return -1;
  }
  c->h = fd;
  return 0;
}
int discord_ipc_open(DiscordConn *c) {
  static const char *const env[] = { "XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP" };
  static const char *const sub[] = { "", "app/com.discordapp.Discord/", "snap.discord/",
                                     ".flatpak/dev.vencord.Vesktop/xdg-run/" };
  c->h = -1;
  for (int e = 0; e <= 4; e++) {
    const char *d = e < 4 ? getenv(env[e]) : "/tmp";
    if (!d || !d[0])
      continue;
    size_t dl = strlen(d);
    for (int s = 0; s < 4; s++)
      for (int i = 0; i < 10; i++) {
        char p[512];
        snprintf(p, sizeof p, "%s%s%sdiscord-ipc-%d", d, d[dl - 1] == '/' ? "" : "/", sub[s], i);
        if (!try_path(c, p))
          return 0;
      }
  }
  return -1;
}
static int write_all(DiscordConn *c, const unsigned char *b, size_t n) {
  while (n) {
    ssize_t w = send((int)c->h, b, n, MSG_NOSIGNAL);
    if (w < 0 && errno == EINTR)
      continue;
    if (w <= 0)
      return -1;
    b += w;
    n -= (size_t)w;
  }
  return 0;
}
static int read_all(DiscordConn *c, unsigned char *b, size_t n, int waitMs) {
  size_t got = 0;
  while (got < n) {
    struct pollfd p = { (int)c->h, POLLIN, 0 };
    int r = poll(&p, 1, got ? 2000 : waitMs); /* (the rest of a frame that began: it is on its way) */
    if (r < 0 && errno == EINTR)
      continue;
    if (r <= 0)
      return r == 0 && !got ? 0 : -1;
    ssize_t k = recv((int)c->h, b + got, n - got, 0);
    if (k < 0 && errno == EINTR)
      continue;
    if (k <= 0)
      return -1;
    got += (size_t)k;
  }
  return 1;
}
void discord_ipc_close(DiscordConn *c) {
  if (c->h >= 0)
    close((int)c->h);
  c->h = -1;
}
#endif

int discord_ipc_write(DiscordConn *c, unsigned op, const char *json) {
  size_t len = strlen(json);
  unsigned char *f = malloc(len + 8);
  int r = f && discord_frame(f, len + 8, op, json, len) ? write_all(c, f, len + 8) : -1;
  free(f);
  return r;
}
int discord_ipc_read(DiscordConn *c, unsigned *op, char *buf, size_t cap, int waitMs) {
  unsigned char h[8];
  unsigned len;
  int r = read_all(c, h, 8, waitMs);
  if (r <= 0)
    return r;
  discord_frame_header(h, op, &len);
  if (len > (1u << 20))
    return -1; /* (not Discord's) */
  size_t keep = len < cap - 1 ? len : cap - 1;
  if (keep && read_all(c, (unsigned char *)buf, keep, 2000) <= 0)
    return -1;
  buf[keep] = 0;
  for (size_t left = len - keep; left;) { /* (the rest of a long one: read and dropped) */
    unsigned char sink[512];
    size_t k = left < sizeof sink ? left : sizeof sink;
    if (read_all(c, sink, k, 2000) <= 0)
      return -1;
    left -= k;
  }
  return 1;
}
#endif
