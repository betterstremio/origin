#pragma once
/* A second subtitle at the same time, at the top of the picture, for people who learn a language or watch with somebody
   who speaks another one. The viewer's choice is a language ("subs2Lang" in the store, "" = off): each film takes the
   best file of it from the lists the player already has. This holds that one file: which it is, its lines, and which
   show at a time. The player tells what plays and draws the lines. Off: nothing is asked, kept or drawn. Main thread.
 */
#include "core/subs.h"
typedef struct {
  const char *lang; /* the language wanted, "" = off */
  const SubEntry *l[2]; /* the add-ons' list and OpenSubtitles' */
  int n[2];
  const char *firstUrl, *firstLang; /* the first subtitle: its file and its language ("" none, or not known) */
  int playing; /* the picture runs */
  int busy; /* a list is still coming, or the first subtitle is still loading: they go first, for a while */
  double now;
} Subs2In;
enum { SUBS2_CHANGED = 1, SUBS2_FAILED = 2 }; /* what a tray shows changed; the file picked by hand could not be read */
int subs2_tick(const Subs2In *in); /* every frame; returns SUBS2_ flags */
void subs2_pick(const char *url, const char *lang); /* a file chosen by hand instead of the best one, for this video */
void subs2_reset(void); /* another video or source, or none: everything is let go */
const char *subs2_url(void); /* the file loading or on, "" none */
int subs2_loading(void);
int subs2_at(double t, const char *out[2]); /* the lines at t, the earlier first: how many (the last two at most) */
int subs2_rtl(const char *s); /* a line with a Hebrew or Arabic letter in it */

/* the best file of the language: one found by the video's own hash, then one the stream brought, then the preferred
   add-on's, then OpenSubtitles', then the others in their order; never the first subtitle's file nor one that failed.
   NULL: none */
const SubEntry *subs2_best(const Subs2In *in);

/* where a block of height h, from x0 to x1, goes: at top, or under the boxes (the first subtitle's lines) it would
   cover there; -1 when it would then end below foot */
typedef struct {
  float x0, y0, x1, y1;
} SubBox;
float subs2_place(float x0, float x1, float h, float top, float foot, const SubBox *b, int n);
/* adds a box to the n at b (cap at most): joined to one it touches, or to the last when there is no room; the new n */
int subs2_box(SubBox *b, int n, int cap, SubBox a);
