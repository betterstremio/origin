/* The last searches that led to a title, newest first, offered again while the search box is empty. Kept in the store
   under RQ_KEY, an array of words; each profile has its own. */
#ifndef SB_RECENTQ_H
#define SB_RECENTQ_H
#include "cJSON.h"

#define RQ_KEY "recentSearches"
#define RQ_MAX 5
#define RQ_CAP 41 /* with its 0: as long as the search box takes */
/* the list with q first: the same words (any case) are there once, the oldest go. list may be NULL, and is not changed.
   NULL when there is nothing to keep (q is blank) or no memory */
cJSON *rq_with(const cJSON *list, const char *q);
int rq_read(const cJSON *list, char out[RQ_MAX][RQ_CAP]); /* how many */
/* what is worth keeping of a search that opened a title: the title's name when the words typed are part of it ("brea"
   is no use later, "Breaking Bad" is), else the words (a person's name, say) */
void rq_words(const char *typed, const char *name, int fits, char out[RQ_CAP]);
#endif
