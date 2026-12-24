/* tests/iosfonts: the file CoreText draws a sample of each script with (src/platform/ios/fonts_ios.c), asked of a Mac's
   CoreText: a readable font file for emoji, Han, kana, Hangul, Thai, Hebrew and Devanagari, and the path cut, not
   overrun, when the buffer is too short */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int ios_font_file(const char *sample, char *path, size_t cap);

static int fails;
static void has(const char *what, const char *sample) {
  char p[320];
  int ok = ios_font_file(sample, p, sizeof p), readable = ok && !access(p, R_OK);
  size_t n = strlen(p);
  int font = n > 4 && (!strcmp(p + n - 4, ".ttf") || !strcmp(p + n - 4, ".ttc") || !strcmp(p + n - 4, ".otf"));
  int pass = readable && font;
  fails += !pass;
  printf("%s %s -> %s\n", pass ? "ok  " : "FAIL", what, ok ? p : "(none)");
}

int main(void) {
  has("emoji", "\xf0\x9f\x98\x80");
  has("Han", "\xe6\xbc\xa2\xe5\xad\x97");
  has("kana", "\xe3\x81\x8b\xe3\x81\xaa");
  has("Hangul", "\xed\x95\x9c\xea\xb8\x80");
  has("Thai", "\xe0\xb9\x84\xe0\xb8\x97\xe0\xb8\xa2");
  has("Hebrew", "\xd7\xa2\xd7\x91\xd7\xa8\xd7\x99\xd7\xaa");
  has("Devanagari", "\xe0\xa4\xb9\xe0\xa4\xbf\xe0\xa4\xa8\xe0\xa5\x8d\xe0\xa4\xa6\xe0\xa5\x80");
  char tiny[8];
  memset(tiny, 'x', sizeof tiny);
  int ok = ios_font_file("\xf0\x9f\x98\x80", tiny, 4); /* (no path fits in 4 bytes: none, and nothing past them) */
  int pass = !ok && !tiny[0] && tiny[4] == 'x';
  fails += !pass;
  printf("%s a short buffer gives no path\n", pass ? "ok  " : "FAIL");
  if (fails)
    printf("%d failed\n", fails);
  else
    printf("iosfonts: all checks passed\n");
  return fails != 0;
}
