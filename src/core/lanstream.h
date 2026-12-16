#ifndef SB_LANSTREAM_H
#define SB_LANSTREAM_H
#include <stdio.h>
#include <string.h>

/* A numeric LAN endpoint only. Never let an addon's URL supply the host. */
static inline int lan_endpoint(const char *s, char *out, size_t cap) {
  unsigned a, b, c, d, port = 11470;
  int end = 0;
  if (!strncmp(s, "http://", 7))
    s += 7;
  if (strspn(s, "0123456789.:") != strlen(s) ||
      sscanf(s, "%3u.%3u.%3u.%3u%n", &a, &b, &c, &d, &end) != 4 || c > 255 || d > 255 || b > 255)
    return 0;
  if (!(a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168)))
    return 0;
  if (s[end]) {
    int used = 0;
    if (sscanf(s + end, ":%5u%n", &port, &used) != 1 || s[end + used] || !port || port > 65535)
      return 0;
  }
  int n = snprintf(out, cap, "%u.%u.%u.%u:%u", a, b, c, d, port);
  return n > 0 && (size_t)n < cap;
}

static inline int lan_stream(const char *server, const char *url, char *out, size_t cap) {
  char host[32];
  if (!lan_endpoint(server, host, sizeof host) || strncmp(url, "p2p://", 6))
    return 0;
  const char *hash = url + 6;
  if (strspn(hash, "0123456789abcdefABCDEF") != 40 || hash[40] != '/')
    return 0;
  const char *idx = hash + 41, *query = idx + strspn(idx, "0123456789");
  if (!strncmp(idx, "-1", 2))
    query = idx + 2;
  if ((*query && *query != '?') || strpbrk(query, "\r\n# "))
    return 0;
  int n = snprintf(out, cap, "http://%s/%.40s/%s%s", host, hash, idx == query ? "-1" : "", idx);
  return n > 0 && (size_t)n < cap;
}
#endif
