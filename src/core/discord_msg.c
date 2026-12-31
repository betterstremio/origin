/* What Discord is told (core/discord.h): the activity built from what plays, its JSON, and the frames around it. */
#if SB_DISCORD
#include "core/discord.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* src into dst (cap bytes with the NUL), cut on a character's boundary with an ellipsis when too long; Discord refuses
   a text under 2 characters, so such a one is left empty */
static void text_fit(char *dst, size_t cap, const char *src) {
  size_t n = strlen(src ? src : "");
  dst[0] = 0;
  if (!n)
    return;
  while (n && (src[n - 1] == ' ' || src[n - 1] == '\t'))
    n--;
  if (n >= cap) {
    size_t k = cap - 4; /* (room for the 3 bytes of the ellipsis) */
    while (k && ((unsigned char)src[k] & 0xC0) == 0x80)
      k--;
    while (k && src[k - 1] == ' ')
      k--;
    memcpy(dst, src, k);
    memcpy(dst + k, "\xe2\x80\xa6", 4);
  } else {
    memcpy(dst, src, n);
    dst[n] = 0;
  }
  int chars = 0;
  for (const unsigned char *p = (const unsigned char *)dst; *p; p++)
    chars += (*p & 0xC0) != 0x80;
  if (chars < 2)
    dst[0] = 0;
}

/* A status is public, its picture's address with it, and some addresses carry a key of the viewer's own (a service that
   draws ratings on posters) or name their playlist's provider: only the public picture servers' are sent */
int discord_picture_ok(const char *url) {
  static const char *const HOST[] = { "images.metahub.space", "live.metahub.space",   "image.tmdb.org",
                                      "m.media-amazon.com",   "artworks.thetvdb.com", "media.kitsu.app",
                                      "media.kitsu.io",       "s4.anilist.co",        "cdn.myanimelist.net" };
  if (!url || strncmp(url, "https://", 8) || strlen(url) > DISCORD_IMAGE_MAX || strpbrk(url, " \"\\<>?#"))
    return 0;
  size_t n = strcspn(url + 8, "/");
  for (size_t i = 0; i < sizeof HOST / sizeof *HOST; i++)
    if (strlen(HOST[i]) == n && !strncmp(url + 8, HOST[i], n))
      return 1;
  return 0;
}
void discord_activity_make(DiscordActivity *a, const char *name, int season, int episode, const char *epTitle,
                           const char *poster, int paused, const char *pausedWord, int channel, long long liveSinceMs,
                           double pos, double dur, long long nowMs) {
  memset(a, 0, sizeof *a);
  text_fit(a->details, sizeof a->details, name);
  char st[600] = "";
  if (episode > 0) {
    int n = season >= 0 ? snprintf(st, sizeof st, "S%d E%d", season, episode) : snprintf(st, sizeof st, "E%d", episode);
    if (epTitle && epTitle[0] && n > 0 && (size_t)n < sizeof st)
      snprintf(st + n, sizeof st - (size_t)n, ": %s", epTitle);
  } else if (epTitle)
    snprintf(st, sizeof st, "%s", epTitle); /* a channel's video: its name */
  if (paused && pausedWord && pausedWord[0]) {
    size_t n = strlen(st);
    snprintf(st + n, sizeof st - n, "%s%s", n ? " \xc2\xb7 " : "", pausedWord);
  }
  text_fit(a->state, sizeof a->state, st);
  if (discord_picture_ok(poster)) {
    snprintf(a->image, sizeof a->image, "%s", poster);
    text_fit(a->imageText, sizeof a->imageText, name);
  }
  if (paused)
    return;
  if (channel) {
    a->start = liveSinceMs > 0 ? liveSinceMs : nowMs;
    return;
  }
  if (pos < 0)
    pos = 0;
  a->start = nowMs - (long long)(pos * 1000);
  if (dur > 0 && dur >= pos)
    a->end = a->start + (long long)(dur * 1000);
}

static long long absll(long long v) {
  return v < 0 ? -v : v;
}
int discord_activity_same(const DiscordActivity *a, const DiscordActivity *b, long long slackMs) {
  return !strcmp(a->details, b->details) && !strcmp(a->state, b->state) && !strcmp(a->image, b->image) &&
         !strcmp(a->imageText, b->imageText) && !a->start == !b->start && !a->end == !b->end &&
         absll(a->start - b->start) <= slackMs && absll(a->end - b->end) <= slackMs;
}

static char *print(cJSON *o) {
  char *s = o ? cJSON_PrintUnformatted(o) : NULL;
  cJSON_Delete(o);
  return s;
}
char *discord_handshake_json(const char *clientId) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddNumberToObject(o, "v", 1);
  cJSON_AddStringToObject(o, "client_id", clientId);
  return print(o);
}
char *discord_activity_json(const DiscordActivity *a, long pid, unsigned nonce) {
  cJSON *o = cJSON_CreateObject();
  char nb[16];
  cJSON_AddStringToObject(o, "cmd", "SET_ACTIVITY");
  cJSON *args = cJSON_AddObjectToObject(o, "args");
  cJSON_AddNumberToObject(args, "pid", (double)pid);
  if (a) {
    cJSON *ac = cJSON_AddObjectToObject(args, "activity");
    cJSON_AddNumberToObject(ac, "type", 3); /* Watching */
    if (a->details[0]) {
      cJSON_AddNumberToObject(ac, "status_display_type", 2); /* the status says "Watching <details>" */
      cJSON_AddStringToObject(ac, "details", a->details);
    }
    if (a->state[0])
      cJSON_AddStringToObject(ac, "state", a->state);
    if (a->start) {
      cJSON *t = cJSON_AddObjectToObject(ac, "timestamps");
      cJSON_AddNumberToObject(t, "start", (double)a->start);
      if (a->end)
        cJSON_AddNumberToObject(t, "end", (double)a->end); /* (both: the bar of the time played) */
    }
    /* the poster (an address: Discord fetches it through its proxy) with the app's logo in its corner (the
       application's art asset "logo"), or the logo alone */
    cJSON *as = cJSON_AddObjectToObject(ac, "assets");
    if (a->image[0]) {
      cJSON_AddStringToObject(as, "large_image", a->image);
      if (a->imageText[0])
        cJSON_AddStringToObject(as, "large_text", a->imageText);
      cJSON_AddStringToObject(as, "small_image", DISCORD_LOGO);
      cJSON_AddStringToObject(as, "small_text", DISCORD_APP_NAME);
    } else {
      cJSON_AddStringToObject(as, "large_image", DISCORD_LOGO);
      cJSON_AddStringToObject(as, "large_text", DISCORD_APP_NAME);
    }
  }
  snprintf(nb, sizeof nb, "%u", nonce);
  cJSON_AddStringToObject(o, "nonce", nb);
  return print(o);
}

size_t discord_frame(unsigned char *out, size_t cap, unsigned op, const char *json, size_t len) {
  if (len > 0xFFFFFFFFu || cap < 8 || len > cap - 8)
    return 0;
  for (int i = 0; i < 4; i++) {
    out[i] = (unsigned char)(op >> (8 * i));
    out[4 + i] = (unsigned char)(len >> (8 * i));
  }
  memcpy(out + 8, json, len);
  return len + 8;
}
void discord_frame_header(const unsigned char h[8], unsigned *op, unsigned *len) {
  *op = (unsigned)h[0] | (unsigned)h[1] << 8 | (unsigned)h[2] << 16 | (unsigned)h[3] << 24;
  *len = (unsigned)h[4] | (unsigned)h[5] << 8 | (unsigned)h[6] << 16 | (unsigned)h[7] << 24;
}
#endif
