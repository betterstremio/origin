/* The SRT and WebVTT reader (subs_parse_body) with files as people make them. Each cue is written as
   "start-end text", line breaks as "/", the cues joined by " | ". */
#include "core/subs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failed;
static void check(const char *name, const char *file, const char *want) {
  Cue *c = NULL;
  int n = subs_parse_body((const unsigned char *)file, strlen(file), &c);
  char got[1000] = "";
  size_t o = 0;
  for (int i = 0; i < n && o + 200 < sizeof got; i++) {
    o += (size_t)snprintf(got + o, sizeof got - o, "%s%g-%g ", i ? " | " : "", c[i].s, c[i].e);
    for (const char *t = c[i].t; *t && o + 1 < sizeof got; t++)
      got[o++] = *t == '\n' ? '/' : *t;
    got[o] = 0;
  }
  subs_free(c, n);
  int ok = !strcmp(got, want);
  printf("%s %s\n", ok ? "ok  " : "FAIL", name);
  if (!ok)
    printf("     got  %s\n     want %s\n", got, want);
  failed += !ok;
}
#define A "00:00:01,000 --> 00:00:02,000\n"
#define B "00:00:03,000 --> 00:00:04,000\n"

int main(void) {
  check("SRT", "1\n" A "Hello\nthere\n\n2\n" B "Bye\n", "1-2 Hello/there | 3-4 Bye");
  check("SRT, Windows line ends",
        "1\r\n00:00:01,000 --> 00:00:02,000\r\nHello\r\n\r\n2\r\n00:00:03,000 --> "
        "00:00:04,000\r\nBye\r\n",
        "1-2 Hello | 3-4 Bye");
  check("WebVTT with settings, a name, a note",
        "WEBVTT\n\nNOTE made by hand\n\nintro\n00:01.000 --> 00:02.000 align:start line:0\n<v Bob>Hi</v>\n\n"
        "NOTE 2\n\n01:00:00.000 --> 01:00:01.000\n<00:00:01.500><c.y>x</c>\n",
        "1-2 Hi | 3600-3601 x");
  check("tags and positions go", "1\n" A "{\\an8}<i>Top</i> <font color=\"#fff\">x</font>\n", "1-2 Top x");
  /* what authors do */
  check("cues parted by a line of spaces", "1\n" A "Hello\n \n2\n" B "Bye\n\t\n", "1-2 Hello | 3-4 Bye");
  check("cues with nothing between them", "1\n" A "Hello\n2\n" B "Bye\n", "1-2 Hello | 3-4 Bye");
  check("a cue that is a number", "1\n" A "42\n\n2\n" B "Bye\n", "1-2 42 | 3-4 Bye");
  check("a cue with no text", "1\n" A "\n2\n" B "Bye\n", "3-4 Bye");
  check("text after an empty line", "1\n" A "\nHello\n\n2\n" B "Bye\n", "1-2 Hello | 3-4 Bye");
  check("every line end doubled (CR CR LF)",
        "1\r\r\n00:00:01,000 --> 00:00:02,000\r\r\nHello\r\r\nthere\r\r\n\r\r\n2\r\r\n00:00:03,000 --> "
        "00:00:04,000\r\r\nBye\r\r\n",
        "1-2 Hello/there | 3-4 Bye");
  check("a heart is text", "1\n" A "I <3 you\nso much\n", "1-2 I <3 you/so much");
  check("a less-than sign is text", "1\n" A "if a < b, c > d\n", "1-2 if a < b, c > d");
  check("an arrow in the text", "1\n" A "left --> right\n\n2\n" B "Bye\n", "1-2 left --> right | 3-4 Bye");
  check("entities", "WEBVTT\n\n00:01.000 --> 00:02.000\nTom &amp; Jerry &lt;3&nbsp;x&#39;s &#x41;&lrm;\n",
        "1-2 Tom & Jerry <3 x's A\xe2\x80\x8e");
  /* Hebrew typed for players that lay lines out from the left: told by the whole file */
#define C "00:00:05,000 --> 00:00:06,000\n"
  check("Hebrew marks typed first", A "?שלום, מה שלומך\n\n" B ".טוב\nואתה -\n\n" C "...אז\nBob, .\n",
        "1-2 שלום, מה שלומך? | 3-4 טוב./- ואתה | 5-6 אז.../Bob, .");
  check("Hebrew marks typed last", A "שלום, מה שלומך?\n\n" B "...טוב.\n- ואתה?\n\n" C "...אז\n...כן\n",
        "1-2 שלום, מה שלומך? | 3-4 ...טוב./- ואתה? | 5-6 ...אז/...כן");
  check("an entity is read once", "1\n" A "&amp;lt; AT&T; R&D &#; &#xZ; &#0;\n", "1-2 &lt; AT&T; R&D &#; &#xZ; &#0;");
  /* UTF-8 with a broken byte: a Spanish and a Russian line stay what they are */
  check("one broken byte in a UTF-8 file", "1\n" A "¿Qué estás haciendo, niño? \xe9 ¡Mañana!\n",
        "1-2 ¿Qué estás haciendo, niño? é ¡Mañana!");
  check("a UTF-8 file cut in the middle of a letter", "1\n" A "Привет, как дела\xd0", "1-2 Привет, как делаÐ");
  check("Windows-1252 with a pair that could be UTF-8", "1\n" A "\xc9t\xe9 \xc2\xab \xe0 l'\xe9t\xe9\n",
        "1-2 Été Â« à l'été");
  /* two people speaking at once stay in the file's order, in a file that is in no order too */
  check("two cues of one start", "1\n" B "Third\n\n2\n" A "First\n\n3\n" A "Second\n\n4\n" B "Fourth\n",
        "1-2 First | 1-2 Second | 3-4 Third | 3-4 Fourth");
  static char mixed[200000];
  size_t m = 0;
  enum { CUES = 1001 };
  for (int i = 0; i < CUES; i++) { /* starts of 0 to 49 s, each many times */
    int at = i * 37 % 50;
    m += (size_t)sprintf(mixed + m, "%d\n00:00:%02d,000 --> 00:01:00,000\n%d\n\n", i + 1, at, i);
  }
  Cue *q = NULL;
  int nq = subs_parse_body((const unsigned char *)mixed, m, &q), inOrder = nq == CUES;
  for (int i = 1; i < nq; i++)
    inOrder = inOrder && (q[i - 1].s < q[i].s || (q[i - 1].s == q[i].s && atoi(q[i - 1].t) < atoi(q[i].t)));
  printf("%s a thousand cues in no order\n", inOrder ? "ok  " : "FAIL");
  failed += !inOrder;
  subs_free(q, nq);
  static char big[5000] = "1\n" A;
  while (strlen(big) < 4000)
    strcat(big, "é");
  Cue *c = NULL;
  int n = subs_parse_body((const unsigned char *)big, strlen(big), &c);
  size_t l = n ? strlen(c[0].t) : 1;
  int ok = n == 1 && l > 2000 && l % 2 == 0;
  printf("%s a very long cue is cut between two letters\n", ok ? "ok  " : "FAIL");
  failed += !ok;
  subs_free(c, n);
  /* a megabyte of arrows on one line: read once, not walked back to its start for each of them (minutes) */
  enum { MANY = 350000 };
  static char arrows[3 * MANY + 200];
  size_t o = (size_t)sprintf(arrows, "1\n" A);
  for (int i = 0; i < MANY; i++, o += 3)
    memcpy(arrows + o, "-->", 3);
  sprintf(arrows + o, "\n\n2\n" B "Bye\n");
  clock_t t0 = clock();
  n = subs_parse_body((const unsigned char *)arrows, strlen(arrows), &c);
  ok = n == 2 && !strcmp(c[1].t, "Bye") && clock() - t0 < 10 * CLOCKS_PER_SEC;
  printf("%s a long line of arrows\n", ok ? "ok  " : "FAIL");
  failed += !ok;
  subs_free(c, n);
  puts(failed ? "parse: FAILED" : "parse: all passed");
  return failed != 0;
}
