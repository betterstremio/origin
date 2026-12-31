/* tests/recentq: the last searches (src/core/recentq.c), no app */
#include "core/recentq.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, what)                              \
  do {                                              \
    int ok_ = (c) != 0;                             \
    fails += !ok_;                                  \
    printf("%s %s\n", ok_ ? "ok  " : "FAIL", what); \
  } while (0)

static cJSON *list;
static char got[RQ_MAX][RQ_CAP];
static int add(const char *q) {
  cJSON *l = rq_with(list, q);
  if (!l)
    return 0;
  cJSON_Delete(list);
  list = l;
  return 1;
}

int main(void) {
  CHECK(rq_read(NULL, got) == 0, "nothing searched yet");
  CHECK(!add("") && !add("   "), "a blank search is not kept");
  add("  Dune ");
  add("nolan");
  CHECK(rq_read(list, got) == 2 && !strcmp(got[0], "nolan") && !strcmp(got[1], "Dune"), "newest first, without blanks");
  add("DUNE");
  CHECK(rq_read(list, got) == 2 && !strcmp(got[0], "DUNE") && !strcmp(got[1], "nolan"),
        "the same words are there once");
  const char *more[] = { "a", "b", "c", "d", "e" };
  for (int i = 0; i < 5; i++)
    add(more[i]);
  CHECK(cJSON_GetArraySize(list) == RQ_MAX && rq_read(list, got) == RQ_MAX && !strcmp(got[0], "e") &&
            !strcmp(got[RQ_MAX - 1], "a"),
        "the oldest go");

  char w[RQ_CAP];
  rq_words("brea", "Breaking Bad", 1, w);
  CHECK(!strcmp(w, "Breaking Bad"), "the title's name, when the words typed are part of it");
  rq_words("nolan", "Inception", 0, w);
  CHECK(!strcmp(w, "nolan"), "the words typed, when they are not");
  rq_words("dune", "", 1, w);
  CHECK(!strcmp(w, "dune"), "the words typed, for a title without a name");
  rq_words("strange",
           "Dr. Strangelove or: How I Learned to Stop Worrying and Love the Bomb, the whole of it, in the longest cut "
           "that was ever shown to anybody",
           1, w);
  CHECK(!strcmp(w, "Dr. Strangelove or: How I Learned to Stop Worrying and Love the Bomb, the whole of it, in the "
                   "longest cut that was ever shown"),
        "a long name ends after a whole word");
#define D40 "0123456789012345678901234567890123456789"
  rq_words("x", D40 D40 D40 "0123456", 1, w);
  CHECK(strlen(w) == 127, "127 bytes fit whole");
  rq_words("x",
           D40 D40
           "0123456"
           "\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0"
           "\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0\xd0\xb0"
           "a\xd0\xb0\xd0\xb0",
           1, w);
  CHECK(strlen(w) == 126, "a long single word ends after a whole character");

  cJSON *odd = cJSON_Parse("[1, null, \"  \", \"ok\", {\"a\":1}]");
  CHECK(rq_read(odd, got) == 1 && !strcmp(got[0], "ok"), "entries that are no words are passed over");
  CHECK(rq_read(cJSON_GetArrayItem(odd, 4), got) == 0, "a value that is no list is none");
  cJSON_Delete(odd);
  cJSON_Delete(list);
  printf("%s\n", fails ? "FAILED" : "ALL OK");
  return fails != 0;
}
