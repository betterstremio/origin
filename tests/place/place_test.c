/* Where a title goes on from (core/resume.h): the place kept, and that place in a file of another length */
#include "core/resume.h"
#include <math.h>
#include <stdio.h>

static int fails;
static void is(const char *what, double got, double want) {
  if (fabs(got - want) > 0.01) {
    printf("%s: %.2f, want %.2f\n", what, got, want);
    fails++;
  }
}
int main(void) {
  is("half way", resume_kept(750, 1500), 750);
  is("hardly begun", resume_kept(4, 1500), 0);
  is("no length known", resume_kept(750, 0), 750);
  is("a film left in its credits", resume_kept(1455, 1500), 0);
  is("the credits of a long film", resume_kept(6900, 7200), 0);
  is("before them", resume_kept(6800, 7200), 6800);
  is("the last seconds of something short", resume_kept(275, 300), 0);
  is("no number", resume_kept(NAN, 1500), 0);
  is("over a week", resume_kept(8 * 86400.0, 0), 0);

  is("the same file", resume_fit(1300, 1500, 1500), 1300);
  is("a longer one", resume_fit(1300, 1500, 1800), 1300);
  is("its length not known yet", resume_fit(1300, 1500, 0), 1300);
  is("a shorter one, the place still in it", resume_fit(900, 1500, 1200), 900);
  is("a shorter one, the place past its end", resume_fit(1300, 1500, 1200), 1040);
  is("a shorter one, the place in its last seconds", resume_fit(1190, 1500, 1200), 952);
  is("past the end, the old length not known", resume_fit(1300, 0, 1200), 0);
  is("in the last seconds, the old length not known", resume_fit(1190, 0, 1200), 1190);
  is("another source chosen in the last seconds", resume_fit(1490, 1500, 1500), 1490);
  is("a kept place past its own length", resume_fit(1600, 1500, 1200), 0);
  is("converted while it is sent: 9 s of it so far", resume_fit(600, 1200, 9), 600);
  is("the same, the old length not known", resume_fit(600, 0, 9), 600);
  is("the same, the place already in what came", resume_fit(600, 1200, 590), 600);
  is("a version of just over half the length", resume_fit(1100, 1200, 700), 1100 * 700 / 1200.0);
  is("nowhere", resume_fit(-1, 1500, 1200), 0);
  puts(fails ? "FAILED" : "all passed");
  return fails != 0;
}
