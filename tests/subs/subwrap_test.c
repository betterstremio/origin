/* a subtitle line wider than the picture (ui/subwrap.h): how it is broken; every character is 10 wide here */
#include "ui/subwrap.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int pages;
float text_width(const char *s, int px, int weight, float tracking) {
  (void)px, (void)weight, (void)tracking;
  return 10.0f * (float)strlen(s);
}
/* one line of the app's wrap: the longest run of words that fits, a longer word cut */
int text_wrap_page(const char *s, float maxW, int maxLines, int px, int weight, float tracking, size_t *next) {
  (void)maxLines, (void)px, (void)weight, (void)tracking;
  size_t n = strlen(s), fit = (size_t)(maxW / 10), a = 0, end = 0;
  pages++;
  while (s[a] == ' ')
    a++;
  for (size_t i = a; i <= n && i - a <= fit; i++)
    if (i == n || s[i] == ' ')
      end = i;
  if (!end)
    end = a + fit < n ? a + fit : n;
  while (s[end] == ' ')
    end++;
  *next = end;
  return 1;
}
static int is(const char *s, float w, const char *want) {
  const char *rows[SUBWRAP_ROWS];
  char got[4096] = "";
  int n = sub_wrap(s, w, 38, 500, rows);
  for (int i = 0; i < n; i++) {
    if (i)
      strcat(got, "|");
    strcat(got, rows[i]);
  }
  if (strcmp(got, want))
    printf("got  %s\nwant %s\n", got, want);
  return !strcmp(got, want);
}
int main(void) {
  /* a line that fits is left alone, without a look at where it could break */
  assert(is("I never said that.", 180, "I never said that.") && !pages);
  /* two rows about as long as each other, not one full row and a last word */
  assert(is("I never said that you could go there alone.", 400, "I never said that you|could go there alone."));
  assert(is("one two three four five six seven eight nine", 170, "one two three|four five six|seven eight nine"));
  /* asked again each frame: broken once */
  int was = pages;
  assert(is("one two three four five six seven eight nine", 170, "one two three|four five six|seven eight nine"));
  assert(pages == was);
  /* another size, another break; the last answer stays good beside it */
  const char *a[SUBWRAP_ROWS], *b[SUBWRAP_ROWS];
  int na = sub_wrap("aaaa bbbb cccc", 100, 38, 500, a), nb = sub_wrap("aaaa bbbb cccc", 50, 38, 500, b);
  assert(na == 2 && nb == 3 && !strcmp(b[2], "cccc") && !strcmp(a[na - 1] + strlen(a[na - 1]) - 4, "cccc"));
  /* a word with no place to break is cut, never dropped */
  assert(is("aaaaaaaaaaaa", 100, "aaaaaa|aaaaaa"));
  /* more rows than there is room for: the last takes the rest */
  const char *r[SUBWRAP_ROWS];
  char lng[1000] = "";
  for (int i = 0; i < 60; i++)
    strcat(lng, "word ");
  assert(sub_wrap(lng, 100, 38, 500, r) == SUBWRAP_ROWS && strlen(r[SUBWRAP_ROWS - 1]) > 100);
  /* longer than a line's buffer: as it is */
  char big[3000];
  memset(big, 'x', sizeof big - 1);
  big[sizeof big - 1] = 0;
  assert(sub_wrap(big, 100, 38, 500, r) == 1 && r[0] == big);
  /* the direction is the line's own, not the app's */
  assert(sub_rtl("שלום, מה שלומך?", 0) && sub_rtl("قناة iPhone جديدة!", 0) && sub_rtl("קניתי iPhone 15 אתמול!", 0));
  assert(!sub_rtl("What? No.", 1) && !sub_rtl("He said שלום to me.", 1) && !sub_rtl("Привет, как дела?", 1));
  assert(sub_rtl("♪ ... 1999", 1) && !sub_rtl("♪ ... 1999", 0));
  printf("subwrap: ok\n");
  return 0;
}
