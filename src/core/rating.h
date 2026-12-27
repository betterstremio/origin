/* A title's official age rating (the viewer notice's age when the Parents Guide has nothing). With a TMDB key: the
   certification for the country of the app's language (else the US one) with its descriptors; without one, films only,
   from Wikidata (FSK, CNC, ClassInd or MPA by language). Kept in memory for the session. */
#ifndef SB_RATING_H
#define SB_RATING_H
#include <stddef.h>

typedef struct {
  char rating[32];
  char desc[4][64];
  int ndesc;
  /* The title's certificate in the app's own country, for its kind (a film's or a series'), and a code that country is
     known to use for it: certifiedAge is then its age. A fallback country, Wikidata, an unknown code or more than one
     certificate for the title leave it 0 (rating above stays what a notice can show) */
  int certified, certifiedAge;
  char title[128]; /* the title as the service that rated it names it (empty when it did not say) */
  char poster[64], backdrop[64], year[8]; /* its pictures there ("/x.jpg") and its year, "" when it has none */
  int answered; /* TMDB did answer: no certificate means it has none, not that nobody could be asked */
} Rating; /* rating "" = none known */
/* cb on the main thread (straight away when it is known already); ud is handed back as given, so a caller
   that may be gone by then passes something it can check (a session number) */
typedef void (*RatingCb)(const Rating *r, void *ud);
void rating_get(const char *type, const char *id, RatingCb cb, void *ud);
/* The same, but only from the kept answers and TMDB: the title's IMDb ID never goes to Wikidata, so Kids mode's lookups
   stay with the one service it already uses. A title TMDB cannot rate answers with none, and that is not kept, so
   rating_get still tries Wikidata for it later. */
void rating_get_local(const char *type, const char *id, RatingCb cb, void *ud);
/* the certification as an age: 0 all ages, 7, 12, 13, 16, 18...; -1 when it says none we can read */
int rating_age(const Rating *r);
#endif
