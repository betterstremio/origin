/* The pictures the viewer chose for a title in place of its own: a poster, a background and a logo, each one of those
   TMDB lists for it. Kept in the store under "ownArt", with the other things a profile keeps for itself:
   { "tt0137523": { "p": "/abc.jpg", "b": "/def.jpg", "l": "/ghi.png" } }, the title chosen for last at the end. Only
   the picture's name on image.tmdb.org is kept, never an address, so nothing else can be asked for. The sb_*_of
   functions (core/stremio.h) give these first, so every place that draws the title has them. Main thread only. */
#ifndef SB_OWNART_H
#define SB_OWNART_H
#include "cJSON.h"
#include <stddef.h>

enum { ART_POSTER, ART_BG, ART_LOGO, ART_KINDS };
#define OWNART_KEY "ownArt"
#define OWNART_MAX 200 /* titles; past that the one chosen for the longest ago gets its own pictures back */
#define OWNART_PATH 64
typedef struct {
  char path[OWNART_PATH]; /* "/pB8BM7pdSp6B6Ih7QZ4DrQ3PmJK.jpg" */
  char lang[4]; /* "en"; "" when it has no words in it */
} OwnPic;

int ownart_can(const char *type, const char *id); /* a film or a series TMDB can be asked about by this id */
/* one kind's pictures out of TMDB's /images answer, best first: the language given, English, those without words, the
   rest (a background: without words first), each in TMDB's own order. SVG and doubles are left out. How many */
int ownart_parse(const cJSON *images, int kind, const char *lang, OwnPic *out, int max);
int ownart_address(const char *path, const char *size, char *out, size_t cap); /* size "w342"; 0: no such picture */

const char *ownart_path(const char *id, int kind); /* what was chosen, NULL: the title's own */
const char *ownart_url(const char *id, int kind); /* its address (read it at once: the next choice may change it) */
int ownart_set(const char *id, int kind, const char *path); /* path NULL: the title's own again. 0: not kept */
unsigned ownart_version(void); /* moves when a choice changes, also with the profile */
void ownart_hold(int on); /* while on, ownart_path and ownart_url know of none: to see what a title has of its own */
#endif
