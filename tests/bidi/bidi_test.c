/* Lines as they are read from left to right on the screen. Capitals A-Z stand for Arabic letters (see run.sh). */
#include "ui/bidi.h"
#include <stdio.h>
#include <string.h>

static int bad;
static void line(int rtl, const char *in, const char *want) {
  uint32_t c[200];
  signed char lv[200];
  int map[200], n = 0;
  char out[400] = "", *o = out;
  for (const char *s = in; *s; s++) /* '|' is the dot between two facts */
    c[n++] = *s == '|' ? 0xb7 : *s >= 'A' && *s <= 'Z' ? 0x627 + (uint32_t)(*s - 'A') : (uint32_t)(unsigned char)*s;
  bidi_levels(c, n, rtl, lv);
  bidi_order(lv, n, map);
  for (int i = 0; i < n; i++)
    *o++ = in[map[i]];
  *o = 0;
  if (strcmp(out, want)) {
    printf("FAIL rtl %d \"%s\": \"%s\", not \"%s\"\n", rtl, in, out, want);
    bad = 1;
  }
}
int main(void) {
  line(0, "4.2 gb | 12 seeds", "4.2 gb | 12 seeds");
  line(0, "one ABC two", "one CBA two");
  line(0, "ABC | 12", "12 | CBA");            /* (a left-to-right app: as the rules have it) */
  line(1, "a latin title | 12", "a latin title | 12"); /* no Arabic letter: left to right */
  line(1, "ABC 12", "12 CBA");
  /* a line of facts: each is read by itself, the first on the right */
  line(1, "4.2 gb | 12 ABC | long", "long | CBA 12 | 4.2 gb");
  line(1, "4.2 gb  |  12 ABC  |  long", "long  |  CBA 12  |  4.2 gb");
  line(1, "s21 | e40  |  short 1039  |  30 ABC", "CBA 30  |  short 1039  |  e40 | s21");
  line(1, "2024 | ABC | DEF 7.5", "7.5 FED | CBA | 2024");
  line(1, "a|b ABC", "CBA a|b"); /* no spaces: no two facts */
  line(1, "", "");
  /* the order of runs alone */
  int m[4];
  bidi_order((signed char[]){ 1, 2, 2, 1 }, 4, m);
  if (m[0] != 3 || m[1] != 1 || m[2] != 2 || m[3] != 0) {
    printf("FAIL runs %d %d %d %d\n", m[0], m[1], m[2], m[3]);
    bad = 1;
  }
  puts(bad ? "bidi: FAILED" : "bidi: ok");
  return bad;
}
