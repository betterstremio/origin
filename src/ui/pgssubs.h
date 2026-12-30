/* A disc's subtitles (PGS, core/pgs.h) from a track of the film playing, over the picture. A thread of its own takes
   the chosen track's blocks from the reader (core/mkvsubs.h) and decodes them, each picture a moment before its time;
   the main thread puts it in one texture, kept until the next. In memory: the picture shown (the texture alone) and the
   next one. The calls are for the main thread and cost nothing while nothing is open. */
#ifndef SB_PGSSUBS_H
#define SB_PGSSUBS_H
#include "core/mkvsubs.h"
void pgssubs_open(MkvSession *mkv, int n); /* track n; nothing when it is open already */
void pgssubs_close(void); /* before the reader is closed */
void pgssubs_tick(double t, int playing); /* per frame while open: the subtitles' time (the viewer's delay applied) */
/* draws what shows; 0 when nothing does. x, y, w, h: the film on the screen; raise: how far the viewer moved the lines
   up. bottom: how far from the foot of the screen text lines stand now, and moved: how much of that makes room for the
   controls (0: none on). These are for what stands in the lower half: a sign at the top stays */
int pgssubs_draw(float x, float y, float w, float h, float raise, float bottom, float moved);
#endif
