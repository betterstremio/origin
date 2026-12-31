/* Whether what plays is a notice clip ("link expired", "opened on a different connection") that a debrid service or a
   dead web link gives instead of the film or the episode. Pure arithmetic: the player passes what it knows.

   A file shorter than NC_SHORT_SEC is one when the title's own runtime is known and is NC_SHORT_MIN_RUNTIME_SEC or
   more. Some notices are longer (Real-Debrid's of a shared account is 2 minutes), so a file shorter than NC_LONG_SEC
   is one too, but only for a title known to be NC_LONG_MIN_RUNTIME_SEC or more, and never one that is half of it: a
   short film, a short episode or a long intro is believed. So is a file of a few MB where the addon told of a whole
   film. */
#ifndef SB_NOTICECLIP_H
#define SB_NOTICECLIP_H
#define NC_SHORT_SEC 90.0
#define NC_SHORT_MIN_RUNTIME_SEC 600.0
#define NC_LONG_SEC 600.0
#define NC_LONG_MIN_RUNTIME_SEC 1200.0

/* len: the file's length; runtime: the film's or the episode's own (0 not known); kept: the length of this very video
   from an earlier play (0 none); tiny: a few MB where the addon told of a whole film */
static inline int nc_is(double len, double runtime, double kept, int tiny) {
  if (!(len > 0 && len < NC_LONG_SEC))
    return 0;
  if (tiny || (len < NC_SHORT_SEC && runtime >= NC_SHORT_MIN_RUNTIME_SEC))
    return 1;
  double known = runtime > kept ? runtime : kept;
  return known >= NC_LONG_MIN_RUNTIME_SEC && len < known / 2;
}
#endif
