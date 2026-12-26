#include "core/recentq.h"
#include <string.h>
#include <strings.h>

/* s without the blanks around it, at most RQ_CAP - 1 bytes: a longer one ends after a whole word, or a whole character
   when it is a single word */
static void fit(const char *s, char out[RQ_CAP]) {
  while (*s == ' ')
    s++;
  size_t n = strnlen(s, RQ_CAP);
  if (n == RQ_CAP) {
    size_t w = RQ_CAP - 1;
    while (w && s[w] != ' ')
      w--;
    n = w;
    if (!n)
      for (n = RQ_CAP - 1; n && ((unsigned char)s[n] & 0xc0) == 0x80;)
        n--;
  }
  while (n && s[n - 1] == ' ')
    n--;
  memcpy(out, s, n);
  out[n] = 0;
}
int rq_read(const cJSON *list, char out[RQ_MAX][RQ_CAP]) {
  int n = 0;
  const cJSON *e;
  if (cJSON_IsArray(list))
    cJSON_ArrayForEach(e, list) {
      if (n == RQ_MAX)
        break;
      if (!cJSON_IsString(e))
        continue;
      fit(e->valuestring, out[n]);
      n += out[n][0] != 0;
    }
  return n;
}
cJSON *rq_with(const cJSON *list, const char *q) {
  char w[RQ_CAP], old[RQ_MAX][RQ_CAP];
  fit(q, w);
  if (!w[0])
    return NULL;
  int n = rq_read(list, old), k = 1;
  cJSON *a = cJSON_CreateArray();
  if (!a)
    return NULL;
  cJSON_AddItemToArray(a, cJSON_CreateString(w));
  for (int i = 0; i < n && k < RQ_MAX; i++)
    if (strcasecmp(old[i], w)) {
      cJSON_AddItemToArray(a, cJSON_CreateString(old[i]));
      k++;
    }
  return a;
}
void rq_words(const char *typed, const char *name, int fits, char out[RQ_CAP]) {
  fit(fits && name && *name ? name : typed, out);
}
