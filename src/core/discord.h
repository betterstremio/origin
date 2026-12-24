/* Discord's "Watching" status on a computer (#489): with Settings > Playback > "Show what you watch on Discord" on,
   the Discord app running on the same computer is told what plays, over its local connection (a Unix socket on a Mac
   and on Linux, a named pipe on Windows): the film's or the series' name, the episode ("S11 E2: Its name"), the poster
   and a bar of the time played. Paused: no bar, "Paused". Nothing while a trailer plays; it goes when the film ends or
   the switch is turned off. Without Discord nothing happens: it is looked for again now and then.
   Shown as Origin's Discord application (its id in core/discord.c; SB_DISCORD_CLIENT_ID another one, 0 none), with
   its art asset "logo". All the talk with Discord is on a thread of its own. */
#ifndef SB_DISCORD_H
#define SB_DISCORD_H
#include <stddef.h>

int discord_available(void); /* 1: this build can show the status (it has an application id), so Settings shows the
                                switch */
void discord_tick(void); /* every frame, app thread: what plays is compared with what Discord was told */

/* ---- what is said, apart from the connection (tests/discord) ---- */
#define DISCORD_TEXT_MAX 128 /* Discord's longest details, state and image text */
#define DISCORD_IMAGE_MAX 256 /* the longest image address it takes */
#define DISCORD_LOGO "logo" /* the application's art asset: the app's round icon */
#define DISCORD_APP_NAME "Better Stremio Origin"
typedef struct {
  char details[DISCORD_TEXT_MAX + 1], state[DISCORD_TEXT_MAX + 1], image[DISCORD_IMAGE_MAX + 1],
      imageText[DISCORD_TEXT_MAX + 1];
  long long start, end; /* Unix ms; 0: none (paused: no bar; a live channel: no end) */
} DiscordActivity;
/* the activity for what plays: `name` (a film's, a series' or a channel's), an episode (episode > 0, season -1 for
   none) and its title, the poster's address (kept only when discord_picture_ok), paused (with `pausedWord`,
   the app's language's "Paused"), a channel (`liveSinceMs`: when it started, no end), the place and length in seconds,
   and now in Unix ms */
void discord_activity_make(DiscordActivity *a, const char *name, int season, int episode, const char *epTitle,
                           const char *poster, int paused, const char *pausedWord, int channel, long long liveSinceMs,
                           double pos, double dur, long long nowMs);
int discord_picture_ok(const char *url); /* 1: a public picture server's address, short enough for Discord */
/* 1 when b says the same as a, the bar's ends within slackMs */
int discord_activity_same(const DiscordActivity *a, const DiscordActivity *b, long long slackMs);
/* the messages, malloc'd: the handshake, and SET_ACTIVITY for a (NULL: no activity, the status goes) */
char *discord_handshake_json(const char *clientId);
char *discord_activity_json(const DiscordActivity *a, long pid, unsigned nonce);
/* a frame: the opcode and the length (32 bits each, little-endian), then the JSON. discord_frame writes it into out
   and returns its size (0: cap too small); discord_frame_header reads the first 8 bytes */
enum { DISCORD_OP_HANDSHAKE = 0, DISCORD_OP_FRAME = 1, DISCORD_OP_CLOSE = 2, DISCORD_OP_PING = 3, DISCORD_OP_PONG = 4 };
size_t discord_frame(unsigned char *out, size_t cap, unsigned op, const char *json, size_t len);
void discord_frame_header(const unsigned char h[8], unsigned *op, unsigned *len);

/* ---- the connection (core/discord_ipc.c) ---- */
typedef struct {
  long long h; /* a socket, or a pipe's HANDLE; -1: closed */
} DiscordConn;
/* the first discord-ipc-0..9 that answers: on Windows \\.\pipe\, elsewhere in $XDG_RUNTIME_DIR, $TMPDIR, $TMP, $TEMP or
   /tmp, each also under Flatpak's and Snap's folders for Discord. 0 on success */
int discord_ipc_open(DiscordConn *c);
int discord_ipc_write(DiscordConn *c, unsigned op, const char *json); /* 0 on success */
/* one frame within waitMs: 1 with its opcode and its JSON in buf (cut to cap - 1), 0 none yet, -1 the connection is
   gone */
int discord_ipc_read(DiscordConn *c, unsigned *op, char *buf, size_t cap, int waitMs);
void discord_ipc_close(DiscordConn *c);
#endif
