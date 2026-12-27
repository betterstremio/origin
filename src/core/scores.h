/* The scores a title has from each rating source: which ones the viewer wants to see and in what order (Settings >
   Keys), and MDBList, one address that has them all for whoever adds a key of their own (free, 1000 titles a day).
   Without it the reviews still show what the app finds by itself (core/reviews.c). Main thread only. */
#ifndef SB_SCORES_H
#define SB_SCORES_H
enum { /* in the order they show until the viewer changes it */
       SC_TRAKT,
       SC_TMDB,
       SC_IMDB,
       SC_RT,
       SC_POPCORN,
       SC_MC,
       SC_MC_USERS,
       SC_LETTERBOXD,
       SC_EBERT,
       SC_MAL,
       SC_N
};
const char *score_name(int src); /* a name, not to translate: "Rotten Tomatoes" */
float score_share(const char *name, const char *val); /* 0..1: how much of the most this source gives */
/* the viewer's choice: every source, in order; and whether one shows (all do until it is changed) */
void scores_order(int out[SC_N]);
void scores_order_set(const int *l); /* SC_N of them; NULL: the usual order */
int scores_on(int src);
void scores_on_set(int src, int on);
unsigned scores_gen(void); /* moves with any change of these */

typedef struct {
  char val[SC_N][8]; /* as the source shows it: "8.0", "85%", "78"; "" none */
  int votes[SC_N];
} Scores;
int mdblist_has_key(void);
void mdblist_key_clear(void);
unsigned mdblist_generation(void); /* moves when the key comes or goes */
/* a title's scores ("movie" or "series"; an IMDb id or tmdb:N). cb is called once, perhaps before this returns, with
   NULL when there is no answer; 0: not asked, cb is not called */
typedef void (*ScoresCb)(const Scores *s, void *ud);
int mdblist_ask(const char *type, const char *id, ScoresCb cb, void *ud);
/* the same for a page that draws every frame: asked the first time, NULL until it is in or when there is none */
const Scores *mdblist_get(const char *type, const char *id);
#endif
