/* tests/growlen/growlen_test.c : a film whose length nobody says (core/growlen.h) */
#include <stdio.h>
#include "core/growlen.h"
static int fails;
#define CHECK(c, what)           \
  do {                           \
    if (!(c)) {                  \
      printf("FAIL %s\n", what); \
      fails++;                   \
    }                            \
  } while (0)
/* plays for secs from at; ahead: how far the player has read, end: where the film really ends */
static int play(GrowLen *g, double at, double secs, double ahead, double end, int *counted) {
  for (double t = at; t < at + secs; t += 0.1) {
    double len = ahead > 0 && t + ahead < end ? t + ahead : end;
    growlen_tick(g, len, 0.1);
    if (growlen_known(g) > 0 && t / len > 0.95)
      *counted = 1;
  }
  return growlen_known(g);
}
/* a converter that makes pieces of piece s at rate times the film's speed, n of them ready; the player waits when it
   has run out of them. 1: the film counted as seen on the way */
static int slow(double piece, int n, double rate) {
  GrowLen g = { 0 };
  double t = 0;
  int waits = 0;
  for (double w = 0; w < 600; w += 0.05) {
    double len = piece * (n + (int)(w * rate / piece + 1e-9));
    waits = len - t <= 0.05 ? 1 : waits && len - t <= 1;
    t += waits ? 0 : 0.05;
    growlen_tick(&g, len, waits ? 0 : 0.05);
    if (!waits && growlen_known(&g) > 0 && t > len * 0.95)
      return 1;
  }
  return 0;
}
int main(void) {
  static const double piece[] = { 0.5, 2, 4, 6, 10 }, rate[] = { 0.3, 0.6, 1, 1.5 };
  for (int i = 0; i < 5; i++)
    for (int j = 0; j < 4; j++)
      for (int n = 1; n < 4; n++)
        CHECK(!slow(piece[i], n, rate[j]), "a converter slower than the film, or hardly faster");
  static const double ahead[] = { 0.5, 1.6, 8, 60 };
  for (size_t i = 0; i < sizeof ahead / sizeof *ahead; i++) {
    GrowLen g = { 0 };
    int counted = 0;
    CHECK(play(&g, 0, 1500, ahead[i], 2700, &counted) == -1, "a film converted while it is sent: its length grows");
    CHECK(!counted, "it is not counted as seen on the way");
  }
  GrowLen a = { 0 }, b = { 0 }, c = { 0 }, d = { 0 };
  int counted = 0;
  CHECK(play(&a, 0, 1, 0, 2700, &counted) == 1 && !counted, "a film of 45 minutes: known at once");
  CHECK(play(&b, 2600, 5, 0, 2700, &counted) == 1 && counted, "one gone on with near its end counts at once");
  counted = 0;
  CHECK(play(&c, 0, 14, 0, 240, &counted) == 0, "one of 4 minutes: not known in the first seconds");
  CHECK(play(&c, 14, 220, 0, 240, &counted) == 1 && counted, "and counts at its end");
  GrowLen e = { 0 };
  counted = 0;
  CHECK(play(&e, 0, 300, 400, 600, &counted) == -1 && !counted, "one read far ahead");
  CHECK(play(&e, 300, 290, 400, 600, &counted) == 1 && counted, "once it is read to its end, that is its length");
  GrowLen f = { 0 };
  growlen_tick(&f, 2400, 0.1); /* (a guess by the bit rate) */
  CHECK(play(&f, 0, 200, 0, 2700, &counted) == 1, "a player that corrects itself once");
  growlen_tick(&d, 0, 60);
  CHECK(growlen_known(&d) == 0, "no length yet");
  CHECK(growlen_guess(600, 45) == 2700 && growlen_guess(600, 0) == 750 && growlen_guess(3000, 45) == 3750,
        "the length kept beside a place");
  printf(fails ? "growlen: %d FAILED\n" : "growlen: ok\n", fails);
  return fails != 0;
}
