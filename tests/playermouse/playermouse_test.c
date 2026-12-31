/* the mouse over a computer's film: a double click is full screen only when it began on the bare picture
   (core/filmclick.h), and an open list holds still under the pointer and moves with the wheel (core/listscroll.h) */
#include "core/filmclick.h"
#include "core/listscroll.h"
#include <stdio.h>
#include <string.h>

static int bad;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      bad++;                                      \
    }                                             \
  } while (0)

/* one click as main.c sees it: the count, a film open, where it lands. 0 nothing handed on, 1 a click, 2 full screen */
static int click(FilmClick *f, int n, int film, int bare) {
  int full = fc_down(f, n, film);
  if (!full)
    fc_landed(f, bare);
  int eaten = fc_up(f);
  CHECK(eaten == full); /* the release goes with its press */
  return full ? 2 : 1;
}

static void clicks(void) {
  FilmClick f;
  memset(&f, 0, sizeof f);
  /* on the picture: a click, then full screen, then a click again */
  CHECK(click(&f, 1, 1, 1) == 1);
  CHECK(click(&f, 2, 1, 1) == 2);
  CHECK(click(&f, 3, 1, 1) == 1);
  CHECK(!fc_up(&f));
  /* on a button: each one is a click */
  CHECK(click(&f, 1, 1, 0) == 1);
  CHECK(click(&f, 2, 1, 0) == 1);
  CHECK(click(&f, 3, 1, 0) == 1);
  /* the picture first, then a button came up under it: the first one counts */
  CHECK(click(&f, 1, 1, 1) == 1);
  CHECK(click(&f, 2, 1, 0) == 2);
  /* two single clicks are no double click */
  CHECK(click(&f, 1, 1, 1) == 1);
  CHECK(click(&f, 1, 1, 1) == 1);
  /* a double click on a card that opens a film is not the film's */
  memset(&f, 0, sizeof f);
  CHECK(click(&f, 1, 0, 0) == 1);
  CHECK(click(&f, 2, 1, 1) == 1);
  /* the film went between the two */
  CHECK(click(&f, 1, 1, 1) == 1);
  CHECK(click(&f, 2, 0, 0) == 1);
}

static void scroll(void) {
  ListScroll s;
  memset(&s, 0, sizeof s);
  /* the keys: where the item in focus wants it, within the list */
  CHECK(ls_at(&s, 120, 500) == 120);
  CHECK(ls_at(&s, 900, 500) == 500);
  CHECK(ls_at(&s, -30, 500) == 0);
  /* the pointer over it: it stays, whatever gets the focus */
  ls_at(&s, 120, 500);
  ls_hold(&s);
  CHECK(ls_at(&s, 400, 500) == 120);
  /* the wheel: down goes on, up goes back, and it stops at both ends */
  ls_wheel(&s, 0, -1, 0);
  CHECK(ls_at(&s, 0, 500) == 120 + LS_COL);
  for (int i = 0; i < 9; i++)
    ls_wheel(&s, 0, -1, 0);
  CHECK(ls_at(&s, 0, 500) == 500);
  ls_wheel(&s, 0, 1, 0); /* (nothing piled up past the end) */
  CHECK(ls_at(&s, 0, 500) == 500 - LS_COL);
  for (int i = 0; i < 9; i++)
    ls_wheel(&s, 0, 1, 0);
  CHECK(ls_at(&s, 300, 500) == 0);
  /* a sideways swipe is not a column's, and it is a row's; so is a plain wheel */
  ls_wheel(&s, 2, -1, 0);
  CHECK(ls_at(&s, 0, 500) == 0);
  ls_wheel(&s, 2, -1, 1);
  CHECK(ls_at(&s, 0, 1000) == 2 * LS_ROW);
  ls_wheel(&s, 0, 1, 1);
  CHECK(ls_at(&s, 0, 1000) == LS_ROW);
  /* a list that got shorter, and one that fits */
  CHECK(ls_at(&s, 0, 50) == 50);
  CHECK(ls_at(&s, 0, -80) == 0);
  /* a key or a new list: it follows again, and a place never drawn is not held */
  ls_wheel(&s, 0, -1, 0);
  ls_reset(&s);
  ls_hold(&s);
  CHECK(ls_at(&s, 330, 500) == 330);
  /* the wheel alone (the pointer was at rest there) takes it over from where it is */
  ls_wheel(&s, 0, -1, 0);
  CHECK(ls_at(&s, 0, 500) == 330 + LS_COL);
}

int main(void) {
  clicks();
  scroll();
  printf(bad ? "playermouse: %d FAILED\n" : "playermouse: ok\n", bad);
  return bad != 0;
}
