#ifndef SB_LANSTREAM_H
#define SB_LANSTREAM_H
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* A numeric LAN endpoint only. Never let an addon's URL supply the host. */
static inline int lan_endpoint(const char *s, char *out, size_t cap) {
  unsigned a, b, c, d, port = 11470;
  int end = 0;
  if (!strncasecmp(s, "http://", 7))
    s += 7;
  size_t len = strlen(s);
  char own[32];
  if (len && len < sizeof own && s[len - 1] == '/') { /* as a browser writes it */
    memcpy(own, s, len - 1);
    own[len - 1] = 0;
    s = own;
  }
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
  int n = snprintf(out, cap, "http://%s/%.40s/%.*s", host, hash,
                   idx == query ? 2 : (int)(query - idx), idx == query ? "-1" : idx);
  if (n < 0 || (size_t)n >= cap)
    return 0;
  size_t used = (size_t)n;
  int has_sources = 0;
  const char *p = *query ? query + 1 : query;
  while (*p) {
    const char *end = p + strcspn(p, "&");
    if (end - p > 3 && !memcmp(p, "tr=", 3)) {
      if (!has_sources) {
        n = snprintf(out + used, cap - used, "?tr=dht%%3A%.40s", hash);
        if (n < 0 || (size_t)n >= cap - used)
          return 0;
        used += (size_t)n;
        has_sources = 1;
      }
      n = snprintf(out + used, cap - used, "&tr=tracker%%3A");
      if (n < 0 || (size_t)n >= cap - used)
        return 0;
      used += (size_t)n;
      const char *value = p + 3;
      while (value < end) {
        unsigned char c = (unsigned char)*value;
        if (c == '%' && end - value >= 3 && isxdigit((unsigned char)value[1]) &&
            isxdigit((unsigned char)value[2])) {
          if (cap - used <= 3)
            return 0;
          memcpy(out + used, value, 3);
          used += 3;
          value += 3;
        } else {
          if (strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~", c)) {
            if (cap - used <= 1)
              return 0;
            out[used++] = (char)c;
          } else {
            n = snprintf(out + used, cap - used, "%%%02X", (unsigned)c);
            if (n < 0 || (size_t)n >= cap - used)
              return 0;
            used += (size_t)n;
          }
          value++;
        }
      }
      out[used] = 0;
    }
    p = *end ? end + 1 : end;
  }
  return 1;
}
#endif
