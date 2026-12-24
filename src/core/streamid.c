#include "core/streamid.h"
#include <ctype.h>
#include <string.h>

/* the first 40-hex-digit run in a link (a debrid resolve link carries the torrent's info hash), lower-cased */
static int url_hash(const char *u, char out[41]) {
  size_t run = 0;
  for (const char *p = u;; p++) {
    if (*p && isxdigit((unsigned char)*p))
      run++;
    else {
      if (run == 40) {
        for (int i = 0; i < 40; i++)
          out[i] = (char)tolower((unsigned char)p[-40 + i]);
        out[40] = 0;
        return 1;
      }
      run = 0;
      if (!*p)
        return 0;
    }
  }
}
static size_t path_len(const char *u) {
  return strcspn(u, "?#");
}
int sb_stream_is_debrid_link(const Stream *s) {
  return s->url[0] && !s->p2p && strncmp(s->url, "ytid:", 5) && strncmp(s->url, "nzb:", 4);
}
int sb_stream_same(const Stream *a, const Stream *b) {
  if (!sb_stream_is_debrid_link(a) || !sb_stream_is_debrid_link(b))
    return 0;
  if (a->addonKey && b->addonKey ? a->addonKey != b->addonKey : strcmp(a->addon, b->addon))
    return 0;
  char ha[41], hb[41];
  if (url_hash(a->url, ha) && url_hash(b->url, hb))
    return !strcmp(ha, hb) && (!a->filename[0] || !b->filename[0] || !strcmp(a->filename, b->filename)); /* a pack: one hash, many files */
  if (a->filename[0] && b->filename[0])
    return !strcmp(a->filename, b->filename);
  size_t n = path_len(a->url);
  return n && n == path_len(b->url) && !strncmp(a->url, b->url, n);
}
int sb_stream_refresh(Stream *old, const Stream *fresh) {
  if (!sb_stream_same(old, fresh))
    return 0;
  int changed = old->cache != fresh->cache || old->debridVerified != fresh->debridVerified ||
                strcmp(old->title, fresh->title) || strcmp(old->name, fresh->name);
  old->cache = fresh->cache;
  old->debridVerified = fresh->debridVerified;
  memcpy(old->title, fresh->title, sizeof old->title);
  memcpy(old->name, fresh->name, sizeof old->name);
  return changed;
}
int sb_stream_refresh_first(Stream *old, const Stream *items, int n) {
  for (int i = 0; i < n; i++)
    if (sb_stream_same(old, &items[i]))
      return sb_stream_refresh(old, &items[i]);
  return 0;
}
