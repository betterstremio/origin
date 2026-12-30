#include "core/livetv.h"
#include <stdio.h>
#include <string.h>

int live_show_put(LiveShow *s, int n, int max, const char *title, time_t start, time_t stop) {
  int at = n;
  while (at > 0 && s[at - 1].start > start)
    at--;
  if (at >= max)
    return n;
  if (n == max)
    n--;
  memmove(&s[at + 1], &s[at], (size_t)(n - at) * sizeof *s);
  s[at].start = start;
  s[at].stop = stop;
  snprintf(s[at].title, sizeof s[at].title, "%s", title);
  return n + 1;
}
const LiveShow *live_on_now(const LiveShow *s, int n, time_t now) {
  const LiveShow *on = NULL;
  for (int i = 0; i < n && s[i].start <= now; i++)
    if (s[i].stop > now)
      on = &s[i]; /* (two that overlap: the one that began last) */
  return on;
}
const LiveShow *live_up_next(const LiveShow *s, int n, time_t now) {
  for (int i = 0; i < n; i++)
    if (s[i].start > now)
      return &s[i];
  return NULL;
}
float live_progress(time_t start, time_t stop, time_t now) {
  if (now <= start || stop <= start)
    return 0;
  return now >= stop ? 1 : (float)((double)(now - start) / (double)(stop - start));
}
#define DOT " \xc2\xb7 "
static size_t copy_cut(char *out, size_t cap, const char *s) { /* never half a letter */
  size_t n = strlen(s);
  if (n >= cap)
    for (n = cap - 1; n && ((unsigned char)s[n] & 0xc0) == 0x80;)
      n--;
  memcpy(out, s, n);
  out[n] = 0;
  return n;
}
void live_title_make(char *out, size_t cap, const char *name, const char *from) {
  char f[96];
  size_t n = copy_cut(f, sizeof f < cap / 2 ? sizeof f : cap / 2, from), o = 0;
  for (char *p; (p = strstr(f, DOT));) { /* (" · " in " - ", a byte shorter) */
    p[1] = '-';
    memmove(p + 2, p + 3, strlen(p + 3) + 1);
    n--;
  }
  o = copy_cut(out, n ? cap - n - 4 : cap, name);
  if (n)
    snprintf(out + o, cap - o, DOT "%s", f);
  else if (strstr(out, DOT) && o + 5 <= cap)
    memcpy(out + o, DOT, 5); /* (it comes from nowhere: said, for a name that has one) */
}
void live_title(const char *t, char *name, size_t cap, const char **from) {
  const char *dot = NULL;
  for (const char *p = t; (p = strstr(p, DOT)); p += 4)
    dot = p;
  size_t n = dot ? (size_t)(dot - t) : strlen(t);
  snprintf(name, cap, "%.*s", (int)n, t);
  if (from)
    *from = dot ? dot + 4 : "";
}
int live_chips(const LiveCat *c, int n, LiveChip *out, int max, int *chipOf) {
  int k = 0, fav = -1;
  if (max < 2)
    return 0;
  out[k++] = (LiveChip){ .kind = LIVE_CHIP_ALL };
  for (int i = 0; i < n && fav < 0; i++)
    if (c[i].fav) {
      fav = k;
      out[k++] = (LiveChip){ .kind = LIVE_CHIP_FAV };
    }
  for (int i = 0; i < n; i++) {
    if (c[i].fav) {
      chipOf[i] = fav;
      continue;
    }
    char name[sizeof out->name];
    live_title(c[i].title, name, sizeof name, NULL);
    int j = 1;
    while (j < k && (out[j].kind != LIVE_CHIP_CAT || strcmp(out[j].name, name)))
      j++;
    if (j == k && k < max) {
      out[k].kind = LIVE_CHIP_CAT;
      snprintf(out[k++].name, sizeof out->name, "%s", name);
    }
    chipOf[i] = j < k ? j : 0;
  }
  return k;
}
int live_rows(const LiveCat *c, const int *chipOf, int n, int chip, int *out) {
  int k = 0;
  for (int pass = 1; pass >= 0; pass--)
    for (int i = 0; i < n; i++)
      if (!c[i].fav == !pass && (chip == 0 || chipOf[i] == chip))
        out[k++] = i;
  return k;
}
int live_move(const int *count, int n, int cols, int *s, int *col, int dir) {
  if (n <= 0 || *s < 0 || *s >= n)
    return 0;
  int c = *col;
  if (dir == 'l' || dir == 'r') {
    if (dir == 'l' ? c <= 0 || (cols && c % cols == 0) : c + 1 >= count[*s] || (cols && c % cols == cols - 1))
      return 0;
    *col = c + (dir == 'r' ? 1 : -1);
    return 1;
  }
  int up = dir == 'u';
  if (!cols) {
    if (up ? *s == 0 : *s + 1 >= n)
      return up ? -1 : 0;
    *s += up ? -1 : 1;
    *col = -1;
    return 1;
  }
  int x = c % cols, line = c / cols, last = count[*s] > 0 ? (count[*s] - 1) / cols : 0;
  if (up ? line > 0 : line < last) {
    c += up ? -cols : cols;
    *col = c < count[*s] ? c : count[*s] - 1; /* (a short last line: its last card) */
    return 1;
  }
  if (up ? *s == 0 : *s + 1 >= n)
    return up ? -1 : 0;
  *s += up ? -1 : 1;
  int m = count[*s];
  c = up && m > 0 ? (m - 1) / cols * cols + x : x;
  *col = c < m ? c : m > 0 ? m - 1 : 0;
  return 1;
}
