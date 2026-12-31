/* What a Kids profile may see. Every list on its way to a screen passes here, and a title goes through only when TMDB
   gave it a certificate of the app's country at or below the ceiling (core/kids.h); anything else, a title nobody could
   be asked about too, is left out. What goes through carries TMDB's name and pictures, never an addon's. With Live TV
   allowed, its channels go through as they are. Answers are kept on disk, so a later start fills the rows at once. All
   of it runs on the main thread and none of it waits.
   With no Kids profile in use every call below does nothing and lets everything through. */
#ifndef SB_KIDSGATE_H
#define SB_KIDSGATE_H
#include "core/stremio.h"

int kg_on(void); /* a Kids profile is in use */
int kg_no_key(void); /* one is, and there is no TMDB key to ask with: nothing can be shown but Live TV */
int kg_down(void); /* one is, and TMDB answers nothing: what is empty may not be so for the age */
void kg_again(void); /* the titles nobody answered for may be asked about now, not in a minute (Try again) */
/* 1: may be shown, 0: not, -1: not known yet (nothing is asked) */
int kg_state(const char *type, const char *id);
void kg_want(const char *type, const char *id); /* asked ahead of the rest; kg_version moves when it may be shown */
unsigned kg_version(void);
/* the title and this video of it may play (the certificate, and that the video belongs to the title) */
int kg_video(const char *type, const char *id, const char *vid);
int kg_known_name(const char *name); /* some title known to be allowed has this name */

/* An answer on its way to a screen (l is taken, NULL is passed on): cb gets it once, with only what may be shown, in
   its order. It waits for titles nobody has rated yet, a few at a time, first list first, until `enough` may be shown
   (0: all of the list is looked at); its total is then how many it looked at, so the rest can be given in another call.
   Straight away when everything is known already */
typedef void (*KgCb)(ItemList *l, void *ud);
void kg_list(ItemList *l, int enough, KgCb cb, void *ud);
/* the same with a place in the line, asked for again and again: the lowest is served first, -1 is given back empty */
void kg_list_by(ItemList *l, int enough, KgCb cb, void *ud, int (*rank)(void *ud));
void kg_list_first(ItemList *l, int enough, KgCb cb, void *ud); /* a search's: ahead of the rows */
void kg_search_new(void); /* another search: the lists of the last one are given back empty, nothing more asked */
/* A list made on this device (Continue Watching, My List): only what is known to be allowed stays. The rest is asked
   for, and lib_version moves once the ones that may be shown are known, so whoever drew the list makes it again */
void kg_now(ItemList *l);
int kg_item(Item *it); /* the same for one: 1 it stays, under TMDB's name and pictures */

/* a title's details as a Kids profile gets them: TMDB's name and pictures, no trailers, no links elsewhere. 0: this
   title may not be shown */
int kg_meta(cJSON *meta, const char *type, const char *id);
void kg_tick(void); /* once per frame */
void kg_flush(void); /* what was learned goes to disk now (the app closes) */
#endif
