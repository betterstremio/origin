/* An addon that takes a request and never answers must cost the others nothing but its own place. Pure rules (no
   network, no clock, no screen), times in seconds:
     - which request a quick worker may start (net.c): one addon never holds them all
     - which row of a page is asked next (board.c): rows that keep us waiting are passed over
     - when a title's next addon is asked as well (stremio.c) */
#ifndef SB_SLOWADDON_H
#define SB_SLOWADDON_H
#include <string.h>

#define SLOW_S 3.0 /* an answer that takes longer is not waited for: what stands behind it goes on, and it comes late \
                    */

#define SLOW_GIVE_UP_S \
  20.0 /* the longest a quick request is waited for (net.c): one still in line then has failed too */

/* whose request this is, as a number: the addon (its address before /catalog/, /meta/...: some hosts serve many), else
   the host */
static inline unsigned long long slow_who(const char *url) {
  static const char *const ask[] = { "/catalog/", "/meta/", "/stream/", "/subtitles/" };
  const char *p = strstr(url, "://"), *end = NULL;
  p = p ? p + 3 : url;
  for (size_t i = 0; i < sizeof ask / sizeof *ask; i++) {
    const char *e = strstr(p, ask[i]);
    if (e && (!end || e < end))
      end = e;
  }
  if (!end)
    end = p + strcspn(p, "/?#");
  unsigned long long h = 1469598103934665603ULL;
  for (; p < end; p++)
    h = (h ^ (unsigned char)*p) * 1099511628211ULL;
  return h ? h : 1;
}

/* May an addon have one more of the quick workers? idle: the workers free now (the one asking among them); fresh and
   stuck: its requests running for less and for more than SLOW_S; good: its last request got an answer.
     The last free worker is kept for an addon that has none. One that answers may have all the others. One not heard
   from has two; when neither answers, a third and a fourth, one at a time: a single catalogue may be what hangs */
static inline int slow_may_start(int idle, int fresh, int stuck, int good) {
  if (idle <= 0)
    return 0;
  if (!fresh && !stuck)
    return 1;
  if (idle == 1)
    return 0;
  if (stuck)
    return idle > 2 && (good || !fresh);
  return good || fresh < 2;
}

/* a row of a page, as far as asking goes */
typedef struct {
  unsigned long long who; /* its addon (slow_who) */
  int askable; /* it has a catalogue that is asked for when its turn comes; 0: a row with its own titles */
  int asked, resolved; /* asked for; answered, or failed */
  int shown; /* it has its place on the page */
  int failed; /* resolved, and there was no answer */
  double waited; /* since it was asked */
} SlowRow;
/* what its rows say of an addon: nothing yet, one keeps us waiting, one failed, or one answered (that settles it) */
enum { SLOW_NEW, SLOW_LATE, SLOW_FAILED, SLOW_ANSWERS };
static inline int slow_says(const SlowRow *r, int n, unsigned long long who) {
  int s = SLOW_NEW;
  for (int i = 0; i < n; i++) {
    int v = !r[i].askable || r[i].who != who      ? SLOW_NEW
            : r[i].resolved                       ? (r[i].failed ? SLOW_FAILED : SLOW_ANSWERS)
            : !r[i].asked || r[i].waited < SLOW_S ? SLOW_NEW
            : r[i].waited < SLOW_GIVE_UP_S        ? SLOW_LATE
                                                  : SLOW_FAILED;
    s = v > s ? v : s;
  }
  return s;
}
/* May this row be asked (again)? Of an addon that does not answer, one at a time: when that one is answered, the rest
   follow */
static inline int slow_row_ok(const SlowRow *r, int n, int i) {
  int s = slow_says(r, n, r[i].who);
  if (s == SLOW_NEW || s == SLOW_ANSWERS)
    return 1;
  for (int k = 0; k < n; k++)
    if (r[k].askable && r[k].who == r[i].who && r[k].asked && !r[k].resolved)
      return 0;
  return 1;
}
/* the next row to ask, from row `from` on in direction dir, or -1. room: how many rows may be there or on their way; a
   row that came back empty, one that is late and one whose addon does not answer take none of it. countShown 0: only
   the ones on their way do */
static inline int slow_next_row(const SlowRow *r, int n, int from, int dir, int room, int countShown) {
  for (int i = from; i >= 0 && i < n && room > 0; i += dir) {
    if (r[i].resolved || !r[i].askable) {
      room -= countShown && (r[i].shown || !r[i].resolved);
      continue;
    }
    if (r[i].asked) {
      room -= r[i].waited < SLOW_S;
      continue;
    }
    if (slow_row_ok(r, n, i))
      return i;
  }
  return -1;
}
/* The network is there again: is what failed before that asked again at once, and its tries counted anew? last: when
   that was done for this row (0: never). One addon that is gone, with several rows, looks like a network that comes and
   goes (its rows fail together, then a picture arrives): once in ten minutes, else its tries would never run out */
#define SLOW_BACK_S 600.0
static inline int slow_back_ok(double last, double now) {
  return last <= 0 || now - last > SLOW_BACK_S;
}
/* a page with nothing to show: SLOW_LATE something is still to come (not the rows of an addon that has failed already),
   SLOW_FAILED an addon did not answer, SLOW_ANSWERS they did, with nothing */
static inline int slow_page(const SlowRow *r, int n) {
  int s = SLOW_ANSWERS;
  for (int i = 0; i < n; i++) {
    if (!r[i].askable)
      continue;
    int failed = slow_says(r, n, r[i].who) == SLOW_FAILED;
    if (!r[i].resolved && !failed)
      return SLOW_LATE;
    if (failed)
      s = SLOW_FAILED;
  }
  return s;
}

/* A title's details, asked of the addons in their order: is the next one asked now? asked: how many were, of n;
   lastOut: the last of them has not answered; waited: since it was asked. (One that has nothing is followed at once) */
static inline int slow_ask_next(int asked, int n, int lastOut, double waited) {
  return asked < n && (!asked || !lastOut || waited >= SLOW_S);
}
#endif
