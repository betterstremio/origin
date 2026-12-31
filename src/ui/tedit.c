#include "ui/tedit.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is_cont(unsigned char c) {
  return (c & 0xc0) == 0x80;
}
static int prev_char(const char *b, int i) {
  if (i > 0)
    i--;
  while (i > 0 && is_cont((unsigned char)b[i]))
    i--;
  return i;
}
static int next_char(const char *b, int i, int n) {
  if (i < n)
    i++;
  while (i < n && is_cont((unsigned char)b[i]))
    i++;
  return i;
}
static int is_space(char c) {
  return c == ' ' || c == '\t';
}
/* a word: spaces are skipped, then the run of non-spaces (as Option+arrow does in a text field) */
static int word_left(const char *b, int i) {
  while (i > 0 && is_space(b[i - 1]))
    i--;
  while (i > 0 && !is_space(b[i - 1]))
    i--;
  return i;
}
static int word_right(const char *b, int i, int n) {
  while (i < n && is_space(b[i]))
    i++;
  while (i < n && !is_space(b[i]))
    i++;
  return i;
}
void tedit_sync(TEdit *t, const char *buf) {
  int n = (int)strlen(buf);
  if (n != t->len) {
    t->caret = t->anchor = n;
    t->len = n;
  }
  if (t->caret > n)
    t->caret = n;
  if (t->anchor > n)
    t->anchor = n;
}
void tedit_span(const TEdit *t, int *a, int *b) {
  *a = t->caret < t->anchor ? t->caret : t->anchor;
  *b = t->caret < t->anchor ? t->anchor : t->caret;
}
static void erase(TEdit *t, char *buf, int a, int b) {
  memmove(buf + a, buf + b, strlen(buf + b) + 1);
  t->caret = t->anchor = a;
  t->len = (int)strlen(buf);
}
static int erase_selection(TEdit *t, char *buf) {
  int a, b;
  tedit_span(t, &a, &b);
  if (a == b)
    return 0;
  erase(t, buf, a, b);
  return 1;
}
/* s without its control characters into out (NULL: only counted), at most room bytes and whole characters; line: its
   first line only. Returns the bytes */
static int clean(char *out, int room, const char *s, int line) {
  int m = 0, whole = 0;
  while (line && s && (*s == '\n' || *s == '\r')) /* (copied with an empty line before it) */
    s++;
  for (const char *p = s; p && *p && !(line && (*p == '\n' || *p == '\r')); p++) {
    if ((unsigned char)*p < ' ' || *p == 0x7f)
      continue;
    if (!is_cont((unsigned char)*p))
      whole = m;
    if (m >= room)
      return whole;
    if (out)
      out[m] = *p;
    m++;
  }
  return m;
}
int tedit_insert(TEdit *t, char *buf, int max, const char *s) {
  tedit_sync(t, buf);
  erase_selection(t, buf);
  int n = (int)strlen(buf), m = clean(NULL, max - n, s, 0);
  if (m <= 0)
    return 0;
  memmove(buf + t->caret + m, buf + t->caret, (size_t)(n - t->caret + 1));
  clean(buf + t->caret, m, s, 0);
  t->caret += m;
  t->anchor = t->caret;
  t->len = n + m;
  return 1;
}
int tedit_clipboard(char *out, int cap) {
  char *c = getenv("SB_CLIPBOARD") ? SDL_strdup(getenv("SB_CLIPBOARD")) : SDL_GetClipboardText();
  int m = clean(out, cap - 1, c, 1);
  out[m] = 0;
  SDL_free(c);
  return m > 0;
}
int tedit_cmd(TEdit *t, char *buf, int max, int cmd, int secret) {
  int sel = (cmd & TE_SEL) != 0;
  cmd &= ~TE_SEL;
  tedit_sync(t, buf);
  int n = (int)strlen(buf), a, b;
  tedit_span(t, &a, &b);
  int to = t->caret;
  switch (cmd) {
  case TE_PROBE:
    return 1;
  case TE_LEFT:
    to = !sel && a != b ? a : prev_char(buf, t->caret);
    break;
  case TE_RIGHT:
    to = !sel && a != b ? b : next_char(buf, t->caret, n);
    break;
  case TE_WORD_L:
    to = word_left(buf, t->caret);
    break;
  case TE_WORD_R:
    to = word_right(buf, t->caret, n);
    break;
  case TE_HOME:
    to = 0;
    break;
  case TE_END:
    to = n;
    break;
  case TE_BACKSPACE:
  case TE_DEL_WORD:
  case TE_DEL_LINE:
    if (!erase_selection(t, buf)) {
      int f = cmd == TE_BACKSPACE ? prev_char(buf, t->caret) : cmd == TE_DEL_WORD ? word_left(buf, t->caret) : 0;
      erase(t, buf, f, t->caret);
    }
    return 1;
  case TE_DELETE:
    if (!erase_selection(t, buf))
      erase(t, buf, t->caret, next_char(buf, t->caret, n));
    return 1;
  case TE_SELALL:
    t->anchor = 0;
    t->caret = n;
    return 1;
  case TE_COPY:
  case TE_CUT:
    if (secret)
      return 1; /* (a password never goes to the clipboard) */
    if (a != b) {
      char *c = malloc((size_t)(b - a) + 1);
      if (!c)
        return 1;
      snprintf(c, (size_t)(b - a) + 1, "%s", buf + a);
      SDL_SetClipboardText(c);
      free(c);
      if (cmd == TE_CUT)
        erase(t, buf, a, b);
    }
    return 1;
  case TE_PASTE: {
    char *c = malloc((size_t)max + 1);
    if (c && tedit_clipboard(c, max + 1))
      tedit_insert(t, buf, max, c);
    free(c);
    return 1;
  }
  default:
    return 0;
  }
  t->caret = to;
  if (!sel)
    t->anchor = to;
  return 1;
}
