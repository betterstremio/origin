#include "core/a11y.h"
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if SB_SCREEN_READER
static int on, checked;
static Uint32 askedAt;
#define WORDS 1024 /* (a card's whole question, or a page of a synopsis) */
typedef struct {
  char in[160], words[WORDS], note[256]; /* what the focus is inside of, the focused item, a line of the page */
} Name;
static Name now, cur, said; /* named by the frame being drawn; the last frame's; the last read out */
static Uint32 nowAt, curAt, inAt, noteAt, msgAt;
static char msg[WORDS]; /* messages not read yet */
static int hush;
int a11y_on(void) {
  Uint32 now = SDL_GetTicks();
  if (!checked || now - askedAt >= 3000) { /* (it can be switched on and off while the app runs) */
    checked = 1;
    askedAt = now;
    int was = on;
    on = plat_screen_reader() != 0;
    if (on != was)
      fprintf(stderr, "[a11y] screen reader %s\n", on ? "on" : "off");
    if (!on)
      msg[0] = said.words[0] = said.in[0] = said.note[0] = 0;
  }
  return on;
}
/* the words, cut to the buffer at a character's start: a cut through a character is invalid UTF-8, which
   [NSString stringWithUTF8String:] refuses (nothing read) */
static void copy_whole_chars(char *to, size_t cap, const char *from) {
  size_t n = strlen(from);
  if (n >= cap) {
    n = cap - 1;
    size_t j = n;
    while (j > 0 && ((unsigned char)from[j - 1] & 0xC0) == 0x80)
      j--; /* back to the last character's first byte */
    if (j > 0) {
      unsigned char c = (unsigned char)from[j - 1];
      size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
      if (j - 1 + len > n)
        n = j - 1; /* that character does not fit: it goes */
    }
  }
  memcpy(to, from, n);
  to[n] = 0;
  for (char *c = to; (c = strchr(c, '\n'));)
    *c = ','; /* (a stream's lines: one after the other, with a pause) */
}
void a11y_focus(const char *words) {
  if (!words || !*words || hush || !a11y_on())
    return;
  copy_whole_chars(now.words, sizeof now.words, words);
  if (strcmp(now.words, cur.words))
    nowAt = SDL_GetTicks();
}
/* to, a part, with a comma after what is there: a pause for the voice */
static void add_part(char *to, size_t cap, const char *part) {
  size_t n = strlen(to);
  if (!part || !*part || n + 3 >= cap)
    return;
  if (n) {
    memcpy(to + n, ", ", 3);
    n += 2;
  }
  copy_whole_chars(to + n, cap - n, part);
}
void a11y_item(const char *first, ...) {
  if (hush || !a11y_on())
    return;
  char w[WORDS] = "";
  va_list ap;
  va_start(ap, first);
  for (const char *p = first; p; p = va_arg(ap, const char *))
    add_part(w, sizeof w, p);
  va_end(ap);
  a11y_focus(w);
}
void a11y_in(const char *name) {
  if (!hush && a11y_on())
    copy_whole_chars(now.in, sizeof now.in, name ? name : "");
}
void a11y_say(const char *words) {
  if (!words || !*words || !a11y_on())
    return;
  msgAt = SDL_GetTicks();
  if (!strstr(msg, words)) /* (the same one twice before it was read) */
    add_part(msg, sizeof msg, words);
}
void a11y_note(const char *words) {
  if (!hush && a11y_on())
    copy_whole_chars(now.note, sizeof now.note, words ? words : "");
}
void a11y_cover(void) {
  if (!hush)
    now.in[0] = now.words[0] = now.note[0] = 0;
}
void a11y_hush(int on) {
  hush += on ? 1 : -1;
}
/* what is new since the last announcement goes out together, once all of it has held still for a quarter of a second:
   holding an arrow down does not read every card it passes, and a message, a line of the page and the focus that change
   at one press do not cut each other off */
void a11y_tick(void) {
  if (!on)
    return;
  Uint32 t = SDL_GetTicks();
  if (strcmp(now.words, cur.words))
    curAt = now.words[0] ? nowAt : t;
  if (strcmp(now.in, cur.in))
    inAt = t;
  if (strcmp(now.note, cur.note))
    noteAt = t;
  cur = now;
  now.in[0] = now.words[0] = now.note[0] = 0;
  /* (the focus on nothing named: coming back to the same item reads it again) */
  if (!cur.words[0])
    said.words[0] = 0;
  if (!cur.in[0])
    said.in[0] = 0;
  if (!cur.note[0])
    said.note[0] = 0;
  int item = strcmp(cur.words, said.words) != 0, in = strcmp(cur.in, said.in) != 0,
      note = strcmp(cur.note, said.note) != 0;
  if ((!item && !in && !note && !msg[0]) || (item && t - curAt < 250) || (in && t - inAt < 250) ||
      (note && t - noteAt < 250) || (msg[0] && t - msgAt < 250))
    return;
  said = cur;
  char w[2 * WORDS + 600] = "";
  add_part(w, sizeof w, msg);
  msg[0] = 0;
  if (note)
    add_part(w, sizeof w, cur.note);
  if (in)
    add_part(w, sizeof w, cur.in);
  if (in || item)
    add_part(w, sizeof w, cur.words);
  plat_announce(w);
}
#else
int a11y_on(void) {
  return 0;
}
void a11y_focus(const char *words) {
  (void)words;
}
void a11y_item(const char *first, ...) {
  (void)first;
}
void a11y_in(const char *name) {
  (void)name;
}
void a11y_say(const char *words) {
  (void)words;
}
void a11y_note(const char *words) {
  (void)words;
}
void a11y_cover(void) {}
void a11y_hush(int on) {
  (void)on;
}
void a11y_tick(void) {}
#endif
void a11y_spell(const char *code, char *out, int cap) {
  int o = 0;
  for (const char *c = code; *c && o + 2 < cap; c++) {
    if (o && (*c & 0xc0) != 0x80)
      out[o++] = ' ';
    out[o++] = *c;
  }
  if (cap > 0)
    out[o] = 0;
}
