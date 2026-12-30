/* The rules that keep one silent addon from holding up the rest (core/slowaddon.h). Run by tests/slowaddon/run.sh */
#include "core/slowaddon.h"
#include <assert.h>
#include <stdio.h>

#define N 17
static SlowRow r[N];
static void page(int hung, int good) { /* rows of addon 1, then of addon 2 */
  memset(r, 0, sizeof r);
  for (int i = 0; i < hung + good; i++) {
    r[i].who = i < hung ? 1 : 2;
    r[i].askable = 1;
  }
}
static int ask_all(int n, int room) { /* as a page does: until nothing is left to ask */
  int c = 0;
  for (int k; (k = slow_next_row(r, n, 0, 1, room, 1)) >= 0; c++)
    r[k].asked = 1;
  return c;
}

int main(void) {
  /* whose request it is */
  assert(slow_who("https://a.test/key/catalog/movie/top.json") == slow_who("https://a.test/key/meta/movie/tt1.json"));
  assert(slow_who("https://a.test/one/catalog/movie/top.json") !=
         slow_who("https://a.test/two/catalog/movie/top.json"));
  assert(slow_who("https://api.test/3/movie/1?key=x") == slow_who("https://api.test/3/tv/2"));
  assert(slow_who("https://api.test") == slow_who("https://api.test/") && slow_who(""));

  /* six workers. An addon not heard from: two, then one at a time up to four, and two stay free for the others */
  assert(slow_may_start(6, 0, 0, 0) && slow_may_start(5, 1, 0, 0) && !slow_may_start(4, 2, 0, 0));
  assert(slow_may_start(4, 0, 2, 0) && !slow_may_start(3, 1, 2, 0) && slow_may_start(3, 0, 3, 0));
  assert(!slow_may_start(2, 0, 4, 0));
  /* one that answers: five, and the last is another's */
  assert(slow_may_start(2, 4, 0, 1) && !slow_may_start(1, 5, 0, 1) && slow_may_start(1, 0, 0, 0));
  assert(!slow_may_start(0, 0, 0, 1));
  /* one that answers but for some of its catalogues */
  assert(slow_may_start(3, 1, 2, 1) && !slow_may_start(2, 1, 3, 1));

  /* a page of 14 rows that hang and 3 good ones: five asked, and after three seconds the good ones, none of the rest */
  page(14, 3);
  assert(ask_all(17, 5) == 5 && r[4].asked && !r[5].asked);
  for (int i = 0; i < 5; i++)
    r[i].waited = 2.9;
  assert(ask_all(17, 5) == 0);
  for (int i = 0; i < 5; i++)
    r[i].waited = 3;
  assert(ask_all(17, 5) == 3 && !r[5].asked && r[14].asked && r[16].asked);
  for (int i = 14; i < 17; i++)
    r[i].resolved = r[i].shown = 1;
  assert(slow_page(r, 17) == SLOW_LATE);
  /* they fail: one more of that addon at a time */
  for (int i = 0; i < 5; i++)
    r[i].resolved = r[i].failed = 1;
  assert(ask_all(17, 5) == 1 && r[5].asked && !r[6].asked);
  /* that one is answered: the rest follow, as many as there is room for */
  r[5].resolved = r[5].shown = 1;
  assert(ask_all(17, 5) == 4 && r[9].asked && !r[10].asked);
  /* a row that failed is asked again only while no other row of that addon is out, or when it answers */
  page(3, 0);
  for (int i = 0; i < 3; i++)
    r[i].asked = r[i].resolved = r[i].failed = 1;
  assert(slow_row_ok(r, 3, 0) && slow_page(r, 3) == SLOW_FAILED);
  r[0].resolved = r[0].failed = 0;
  assert(!slow_row_ok(r, 3, 1) && slow_page(r, 3) == SLOW_FAILED);
  r[0].resolved = 1;
  assert(slow_row_ok(r, 3, 1));

  /* two catalogues hang, the addon's others answer: nothing is held back */
  page(5, 0);
  for (int i = 0; i < 5; i++)
    r[i].asked = 1, r[i].waited = 4;
  r[2].resolved = r[2].shown = 1;
  assert(slow_says(r, 5, 1) == SLOW_ANSWERS && slow_row_ok(r, 5, 4));

  /* a row in line behind silent ones for 20 s: the addon has failed; before that something is still to come */
  page(2, 0);
  r[0].asked = r[1].asked = 1;
  r[0].waited = r[1].waited = 19;
  assert(slow_page(r, 2) == SLOW_LATE);
  r[0].waited = 20;
  assert(slow_page(r, 2) == SLOW_FAILED);
  /* every list came, and is empty */
  for (int i = 0; i < 2; i++)
    r[i].resolved = 1;
  assert(slow_page(r, 2) == SLOW_ANSWERS && slow_page(r, 0) == SLOW_ANSWERS);

  /* backwards, and only counting what is on its way (phones) */
  page(4, 0);
  for (int i = 0; i < 3; i++)
    r[i].asked = r[i].resolved = r[i].shown = 1;
  assert(slow_next_row(r, 4, 0, 1, 3, 1) == -1 && slow_next_row(r, 4, 0, 1, 3, 0) == 3);
  assert(slow_next_row(r, 4, 3, -1, 1, 1) == 3 && slow_next_row(r, 4, -1, -1, 3, 0) == -1);

  /* the network is back: a row that failed is asked at once, but one that goes on failing only now and then */
  assert(slow_back_ok(0, 5) && !slow_back_ok(5, 7.5) && !slow_back_ok(5, 600) && slow_back_ok(5, 606));

  /* a title's details */
  assert(slow_ask_next(0, 2, 0, 0) && !slow_ask_next(1, 2, 1, 2.9) && slow_ask_next(1, 2, 1, 3));
  assert(slow_ask_next(1, 2, 0, 0) && !slow_ask_next(2, 2, 1, 9));
  puts("slow addon rules passed");
  return 0;
}
