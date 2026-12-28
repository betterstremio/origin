/* The release an episode's file is of: its name without what belongs to that one episode, so that two episodes of one
   release have the same. "Show.S01E01.Pilot.1080p.WEB.H264-GRP" is "Show.S01.1080p.WEB.H264-GRP". */
#ifndef SB_RELNAME_H
#define SB_RELNAME_H
#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static inline int relname_an(char c) {
  return isalnum((unsigned char)c) != 0;
}
/* where the episode's number stands in a fansub release's name, "[Group] Show - 07v2 [1080p]": the last " - NN" after
   the group; 0: it is no such name. *end: behind the number */
static inline size_t relname_fansub(const char *name, size_t *end) {
  const char *p = name[0] == '[' ? strchr(name, ']') : NULL;
  size_t at = 0;
  while (p && (p = strstr(p, " - "))) {
    p += 3;
    size_t k = strspn(p, "0123456789");
    if (!k || k > 4)
      continue;
    if ((p[k] == 'v' || p[k] == 'V') && isdigit((unsigned char)p[k + 1]))
      k += 2;
    if (!p[k] || strchr(" [(", p[k])) {
      at = (size_t)(p - name);
      *end = at + k;
    }
  }
  return at;
}
/* the same for S01E07, S1E7, S01.E07 and 1x07 */
static inline size_t relname_numbered(const char *name, size_t *end) {
  for (const char *p = name; *p; p++) {
    if (p == name || relname_an(p[-1]))
      continue;
    int s = *p == 's' || *p == 'S';
    const char *q = p + s, *e;
    size_t k = strspn(q, "0123456789");
    if (!k || k > (s ? 4 : 2))
      continue;
    e = q + k;
    if (s) {
      e += *e && strchr(" ._-", *e) ? 1 : 0;
      if (*e != 'e' && *e != 'E')
        continue;
    } else if (*e != 'x' && *e != 'X')
      continue;
    size_t n = strspn(++e, "0123456789");
    if (n < (s ? 1 : 2) || n > 4 || relname_an(e[n]))
      continue;
    *end = (size_t)(e + n - name);
    return (size_t)(q + k - name);
  }
  return 0;
}
/* where the release's own words begin after the episode's title: the first that says a resolution, a source, a codec or
   a language; NULL: none does */
static inline const char *relname_words(const char *tail) {
  static const char *const W[] = {
    "4k",    "uhd",  "web",    "webrip", "webdl",      "bluray", "blu", "bdrip",   "brrip",   "bd",
    "hdtv",  "pdtv", "dvdrip", "dvd",    "hdrip",      "amzn",   "nf",  "dsnp",    "hmax",    "atvp",
    "pcok",  "x264", "x265",   "h264",   "h265",       "hevc",   "avc", "av1",     "xvid",    "10bit",
    "multi", "dual", "german", "french", "truefrench", "vostfr", "ita", "italian", "spanish", "latino"
  };
  for (const char *p = tail; *p;) {
    size_t n = 0;
    while (relname_an(p[n]))
      n++;
    size_t d = strspn(p, "0123456789");
    if (d >= 3 && d <= 4 && n == d + 1 && strchr("pPiI", p[d]))
      return p;
    for (size_t i = 0; n && i < sizeof W / sizeof *W; i++)
      if (strlen(W[i]) == n && !strncasecmp(p, W[i], n))
        return p;
    p += n ? n : 1;
  }
  return NULL;
}
/* name: the file's, without folders, or the first line of a title. "" when it says no episode, or nothing but the show
   and the episode */
static inline void release_name(const char *name, char out[512]) {
  snprintf(out, 512, "%.*s", (int)strcspn(name, "\r\n"), name);
  char *ext = strrchr(out, '.');
  if (ext && (!strcasecmp(ext, ".mkv") || !strcasecmp(ext, ".mp4") || !strcasecmp(ext, ".avi")))
    *ext = 0;
  size_t end = 0, at = relname_numbered(out, &end);
  int fansub = !at;
  if (!at && !(at = relname_fansub(out, &end))) {
    out[0] = 0;
    return;
  }
  char *sum = strrchr(out, '['); /* the file's checksum, "[1A2B3C4D]", is another in every episode */
  if (sum >= out + end && strspn(sum + 1, "0123456789abcdefABCDEF") == 8 && !strcmp(sum + 9, "]")) {
    while (sum > out + end && sum[-1] == ' ')
      sum--;
    *sum = 0;
  }
  const char *tail = out + end, *own = fansub ? NULL : relname_words(tail);
  if (own) {
    if (own > tail)
      own--; /* (with the mark before it: ".1080p", "[1080p") */
    tail = own;
  }
  if (!*tail && out[0] != '[')
    at = 0; /* (no more than the show: any release of it would be the same one) */
  memmove(out + at, at ? tail : "", at ? strlen(tail) + 1 : 1);
}
#endif
