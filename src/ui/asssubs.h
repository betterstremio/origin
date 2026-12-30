/* Styled ASS / SSA subtitles (libass) for an embedded track of the film playing (its script header once, its events as
   the subtitle reader brings them, the fonts the file carries), or for a subtitle file from elsewhere, whole. Drawn as
   tinted alpha pieces in the shared atlas. All rendering is on a thread of its own, made only when what shows changes
   (or at the picture's rate while an animation runs); the calls below are for the main thread and cost nothing while
   nothing is open. */
#ifndef SB_ASSSUBS_H
#define SB_ASSSUBS_H
#include "core/mkvsubs.h"
/* starts styled drawing of track n (url: the file, for its fonts; lang: the track's language, for the fallback font) */
void asssubs_open(MkvSession *mkv, int n, const char *url, const char *lang);
/* the same for a SubStation file from outside the film (its text, copied), with the fonts it brings and the film's own.
   mkv: the film's reader, for where those are, or NULL */
void asssubs_open_script(const char *script, MkvSession *mkv, const char *url, const char *lang);
void asssubs_close(void); /* before the reader is closed; the thread finishes on its own */
int asssubs_on(void);
/* per frame while on: the subtitle time (seconds, the viewer's delay applied), whether it runs, the picture's rate and
   where it sits (layout units) with its own size; scale: the viewer's subtitle size (1 = 100 %); raise: how far the
   viewer moved the lines the script does not place itself, in percent of the picture's height (negative: down) */
void asssubs_tick(double t, int playing, double fps, float vx, float vy, float vw, float vh, int videoW, int videoH,
                  float scale, float raise);
void asssubs_draw(void);
int asssubs_unread(void);   /* the script given is not one libass reads: its lines are to be drawn plain */
int asssubs_too_slow(void); /* 1 once: renders stayed above 40 ms: drawn plain from now on */
double asssubs_render_ms(void); /* the styled renders' running average (0 before the first) */
#endif
