/* The kinds of subtitles that are pictures: a Blu-ray's (PGS, core/pgs.h), a DVD's (VobSub) and those of television
   (DVB, EN 300 743). One way to ask all of them: blocks go in, and what shows after them comes out as one picture, as
   core/pgs.h has it. The bytes come from a file anybody could have made: every length is checked. No thread, no
   drawing, no files (tests/pgs) */
#ifndef SB_PICSUB_H
#define SB_PICSUB_H
#include "core/pgs.h"
enum { PICSUB_NONE = 0, PICSUB_PGS, PICSUB_VOB, PICSUB_DVB };
int picsub_kind(const char *codec); /* a Matroska CodecID */
/* a block without decoding it, as pgs_peek: 1 it stands on its own, 0 it needs those before it, -1 it shows nothing by
   itself. *objects: how many it shows; *hold: for how long (seconds), 0 until the next one */
int picsub_peek(int kind, const unsigned char *priv, long np, const unsigned char *b, long n, int *objects,
                double *hold);
typedef struct PicDec PicDec;
/* priv: the track's own data, as Matroska's CodecPrivate has it, may be NULL: a DVD's colours and frame, or which of
   television's pages are this track's (2 bytes the page, 2 the one it shares with others). NULL: no memory */
PicDec *picdec_new(int kind, const unsigned char *priv, long n);
void picdec_free(PicDec *d);
void picdec_reset(PicDec *d);
void picdec_feed(PicDec *d, const unsigned char *b, long n);
int picdec_picture(const PicDec *d, PgsPicture *out); /* as pgs_picture */
#endif
