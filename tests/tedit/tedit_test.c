/* a typed line's editing (ui/tedit.c), as a Mac's and a PC's keyboard drive it: the caret by characters and words,
   Shift's selection, Home and End, the deletes, Select All, Cut, Copy and Paste, whole UTF-8 characters, a cap */
#include "ui/tedit.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the clipboard, without SDL's video */
static char clip[8192];
char *SDL_GetClipboardText(void) {
  return strdup(clip);
}
int SDL_SetClipboardText(const char *t) {
  snprintf(clip, sizeof clip, "%s", t);
  return 0;
}
char *SDL_strdup(const char *s) {
  return strdup(s);
}
void SDL_free(void *p) {
  free(p);
}

static int bad;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      bad++;                                      \
    }                                             \
  } while (0)

static void sel(const TEdit *t, int *a, int *b) {
  tedit_span(t, a, b);
}

int main(void) {
  char buf[128] = "";
  TEdit t;
  int a, b;
  tedit_sync(&t, buf);
  CHECK(tedit_insert(&t, buf, 126, "hello big world"));
  CHECK(!strcmp(buf, "hello big world") && t.caret == 15);
  /* words: Control (Option on a Mac) with the arrows */
  tedit_cmd(&t, buf, 126, TE_WORD_L, 0);
  CHECK(t.caret == 10);
  tedit_cmd(&t, buf, 126, TE_WORD_L, 0);
  CHECK(t.caret == 6);
  tedit_cmd(&t, buf, 126, TE_WORD_R | TE_SEL, 0);
  sel(&t, &a, &b);
  CHECK(a == 6 && b == 9); /* Shift: "big" selected */
  tedit_cmd(&t, buf, 126, TE_LEFT, 0);
  CHECK(t.caret == 6 && t.anchor == 6); /* Left on a selection: to its start, nothing selected */
  /* Home and End, with Shift */
  tedit_cmd(&t, buf, 126, TE_END | TE_SEL, 0);
  sel(&t, &a, &b);
  CHECK(a == 6 && b == 15);
  tedit_cmd(&t, buf, 126, TE_HOME, 0);
  CHECK(t.caret == 0 && t.anchor == 0);
  /* forward Delete, then Control+Backspace (a word) */
  tedit_cmd(&t, buf, 126, TE_DELETE, 0);
  CHECK(!strcmp(buf, "ello big world"));
  tedit_cmd(&t, buf, 126, TE_END, 0);
  tedit_cmd(&t, buf, 126, TE_DEL_WORD, 0);
  CHECK(!strcmp(buf, "ello big "));
  /* Select All, Copy, Cut, Paste */
  tedit_cmd(&t, buf, 126, TE_SELALL, 0);
  tedit_cmd(&t, buf, 126, TE_COPY, 0);
  CHECK(!strcmp(clip, "ello big "));
  tedit_cmd(&t, buf, 126, TE_CUT, 0);
  CHECK(!buf[0] && t.caret == 0);
  snprintf(clip, sizeof clip, "me@example.com\nsecond line");
  tedit_cmd(&t, buf, 126, TE_PASTE, 0);
  CHECK(!strcmp(buf, "me@example.com")); /* the first line only */
  /* typed text replaces the selection */
  tedit_cmd(&t, buf, 126, TE_HOME, 0);
  tedit_cmd(&t, buf, 126, TE_RIGHT, 0);
  tedit_cmd(&t, buf, 126, TE_RIGHT | TE_SEL, 0);
  tedit_insert(&t, buf, 126, "you");
  CHECK(!strcmp(buf, "myou@example.com"));
  /* a password: Copy and Cut leave the clipboard alone */
  snprintf(clip, sizeof clip, "kept");
  tedit_cmd(&t, buf, 126, TE_SELALL, 0);
  tedit_cmd(&t, buf, 126, TE_CUT, 1);
  CHECK(!strcmp(clip, "kept") && !strcmp(buf, "myou@example.com"));
  /* UTF-8: a step is a whole character */
  snprintf(buf, sizeof buf,
           "a\xc3\xb1"
           "b");
  tedit_sync(&t, buf);
  CHECK(t.caret == 4);
  tedit_cmd(&t, buf, 126, TE_LEFT, 0);
  tedit_cmd(&t, buf, 126, TE_LEFT, 0);
  CHECK(t.caret == 1);
  tedit_cmd(&t, buf, 126, TE_DELETE, 0);
  CHECK(!strcmp(buf, "ab"));
  /* the cap: what does not fit is left out, never half a character; control characters are dropped */
  snprintf(buf, sizeof buf, "abcd");
  tedit_sync(&t, buf);
  {
    char one[32];
    snprintf(clip, sizeof clip, "\r\n\nhttp://a/b\nmore");
    CHECK(tedit_clipboard(one, sizeof one) && !strcmp(one, "http://a/b"));
  }
  CHECK(tedit_insert(&t, buf, 6, "x\ty\xc3\xb1"));
  CHECK(!strcmp(buf, "abcdxy"));
  CHECK(!tedit_insert(&t, buf, 6, "z"));
  /* a playlist's address is long: all of it is pasted and copied, up to the field's own cap */
  static char longBuf[4001], url[4101];
  memset(url, 'a', 1000);
  snprintf(clip, sizeof clip, "%s", url);
  tedit_sync(&t, longBuf);
  tedit_cmd(&t, longBuf, 4000, TE_PASTE, 0);
  CHECK(!strcmp(longBuf, url) && t.caret == 1000);
  tedit_cmd(&t, longBuf, 4000, TE_SELALL, 0);
  clip[0] = 0;
  tedit_cmd(&t, longBuf, 4000, TE_CUT, 0);
  CHECK(!strcmp(clip, url) && !longBuf[0]);
  memset(url, 'b', 3999);
  snprintf(url + 3999, sizeof url - 3999, "\xc3\xb1 end"); /* the cap falls inside a character */
  snprintf(clip, sizeof clip, "%s", url);
  tedit_cmd(&t, longBuf, 4000, TE_PASTE, 0);
  CHECK(strlen(longBuf) == 3999);
  /* a change made from outside puts the caret at the end */
  snprintf(buf, sizeof buf, "new text");
  tedit_cmd(&t, buf, 126, TE_PROBE, 0);
  CHECK(t.caret == 8 && t.anchor == 8);
  if (bad)
    return 1;
  printf("tedit: all passed\n");
  return 0;
}
