/* the conversion speed log's arithmetic: windows, the lines kept, a segment's speed, the summary */
#include "core/convstat.h"
#include <math.h>
#include <stdio.h>

static int bad;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      bad++;                                      \
    }                                             \
  } while (0)
static int near(double a, double b) {
  return fabs(a - b) < 0.01 * (fabs(b) + 1);
}

int main(void) {
  ConvStat c;
  CsWin w;
  cs_reset(&c);
  /* the first call starts the window; nothing closes before 5 s */
  CHECK(!cs_note(&c, 100.0, 1e6, 0, 0, 0, 1, &w));
  CHECK(!cs_note(&c, 104.9, 5e6, 3e6, 0.5, 0.1, 1, &w));
  /* closes at 5 s: 6 MB read and 3 MB sent over 5 s */
  CHECK(cs_note(&c, 105.0, 0, 0, 0, 0, 0, &w));
  CHECK(near(w.secs, 5.0));
  CHECK(near(w.readMbps, 6e6 * 8 / 1e6 / 5.0));
  CHECK(near(w.outMbps, 3e6 * 8 / 1e6 / 5.0));
  CHECK(near(w.waitS, 0.5) && near(w.blockedS, 0.1) && w.rounds == 2);
  CHECK(c.windows == 1 && c.lines == 1 && c.starved == 0);
  /* the next window starts where the last ended, and is empty */
  CHECK(!cs_note(&c, 109.0, 0, 0, 0, 0, 0, &w));
  CHECK(cs_note(&c, 110.0, 0, 0, 0, 0, 0, &w) && near(w.readMbps, 0));

  /* bounded: all of the first CS_FIRST_WINDOWS, then one in CS_EVERY, never more than CS_MAX_LINES */
  cs_reset(&c);
  double t = 1000;
  int lines = 0;
  cs_note(&c, t, 0, 0, 0, 0, 0, &w);
  for (int i = 0; i < 20000; i++) {
    t += CS_WINDOW_S;
    if (cs_note(&c, t, 1e6, 1e6, 0, 0, 1, &w))
      lines++;
  }
  CHECK(c.windows == 20000);
  CHECK(lines == CS_MAX_LINES && c.lines == CS_MAX_LINES);
  cs_reset(&c);
  t = 1000;
  lines = 0;
  cs_note(&c, t, 0, 0, 0, 0, 0, &w);
  for (int i = 0; i < 120; i++) {
    t += CS_WINDOW_S;
    if (cs_note(&c, t, 1e6, 1e6, 0, 0, 1, &w))
      lines++;
  }
  /* 120 windows (10 minutes): the first 12, then windows 12, 24, ... 108 (9 more) */
  CHECK(lines == CS_FIRST_WINDOWS + 9);

  /* a starving window is always logged, and counted */
  cs_reset(&c);
  t = 1000;
  cs_note(&c, t, 0, 0, 0, 0, 0, &w);
  for (int i = 0; i < 40; i++) {
    t += CS_WINDOW_S;
    cs_note(&c, t, 1e6, 0, 0, 0, 1, &w);
  }
  int before = c.lines;
  t += CS_WINDOW_S;
  CHECK(cs_note(&c, t, 1e5, 0, 3.0, 0, 1, &w)); /* waited 3 of 5 s */
  CHECK(c.lines == before + 1 && c.starved == 1);
  t += CS_WINDOW_S;
  CHECK(!cs_note(&c, t, 1e6, 0, 0.5, 0, 1, &w)); /* a quiet one, not on the schedule: nothing */

  /* a segment's speed: 2 s of film made in 1 s is 2x; in 2.5 s it is slow */
  cs_reset(&c);
  c.needMbps = 50;
  CHECK(near(cs_seg_done(&c, 10, 2.0, 1.0, 0.3, 0.4, 0.1), 2.0));
  CHECK(c.segs == 1 && c.slow == 0 && near(c.worstRt, 2.0));
  CHECK(near(cs_seg_done(&c, 12, 2.0, 2.5, 0.3, 1.9, 0.0), 0.8));
  CHECK(c.segs == 2 && c.slow == 1 && near(c.worstRt, 0.8) && near(c.lastEnd, 12));
  CHECK(cs_seg_done(&c, 13, 2.0, 0, 0, 0, 0) == 0); /* no time: no speed, nothing slow */
  CHECK(c.slow == 1);
  CHECK(near(cs_other(1.0, 0.3, 0.4, 0.1), 0.2));
  CHECK(cs_other(1.0, 0.6, 0.6, 0.0) == 0);

  /* the lines read well */
  char txt[512];
  cs_note(&c, 20, 0, 0, 0, 0, 0, &w);
  c.runSeg = 7;
  c.runT0 = 20;
  cs_state(&c, 23.5, txt, sizeof txt);
  CHECK(strstr(txt, "making segment 7 for 3.5 s") != NULL);
  c.runSeg = -1;
  cs_state(&c, 15.0, txt, sizeof txt);
  CHECK(strstr(txt, "idle 2.0 s since segment 0.0x real time") != NULL);
  cs_summary(&c, 30, txt, sizeof txt);
  CHECK(strstr(txt, "3 segment(s)") != NULL && strstr(txt, "2 under 1.2x") == NULL);
  CHECK(strstr(txt, "1 under 1.2x") != NULL);
  cs_reset(&c);
  cs_state(&c, 5, txt, sizeof txt);
  CHECK(strstr(txt, "no segment made yet") != NULL);
  cs_summary(&c, 5, txt, sizeof txt); /* nothing made: no division by zero */
  CHECK(strstr(txt, "0 segment(s)") != NULL);

  if (bad) {
    printf("%d failed\n", bad);
    return 1;
  }
  printf("convstat: ok\n");
  return 0;
}
