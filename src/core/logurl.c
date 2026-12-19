#include "core/logurl.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

const char *log_url(const char *url, char *buf, size_t n) {
  if (!buf || !n)
    return "";
  const char *scheme = url && !strncasecmp(url, "http://", 7)    ? "http://"
                       : url && !strncasecmp(url, "https://", 8) ? "https://"
                                                                 : "";
  if (!*scheme) {
    snprintf(buf, n, "%s", url && *url ? "(hidden)" : "(none)");
    return buf;
  }

  const char *host = url + strlen(scheme);
  const char *end = host + strcspn(host, "/?#");
  for (const char *p = host; p < end; p++)
    if (*p == '@')
      host = p + 1;
  size_t len = (size_t)(end - host);
  if (!len || len > 260 || strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_:[]") < len)
    snprintf(buf, n, "(hidden)");
  else
    snprintf(buf, n, "%s%.*s", scheme, (int)len, host);
  return buf;
}

const char *log_player_message(const char *text) {
  if (!text || (!strstr(text, "://") && !strstr(text, ":\\/\\/")))
    return text;
  /* mpv supplies the newline that separates its log entries. */
  return text[strlen(text) - 1] == '\n' ? "(address hidden)\n" : "(address hidden)";
}
