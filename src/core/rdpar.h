/* How many connections a heavy file (a UHD remux, core/hproxy.c) reads on. It starts on two. One connection to a
   debrid server can be held to far less than the 50 to 80 Mb/s such a file needs (its latency, the TV's receive
   window, a per-connection limit at the server); when a round of reading comes in slower than the file plays, and the
   demuxer is about to run out of what is in the ring, another connection is added (to RP_MAX). It never goes back:
   a connection costs a kept-alive socket, and a link that was slow once is likely to be again. Pure arithmetic, so a
   test can drive it. */
#ifndef SB_RDPAR_H
#define SB_RDPAR_H

#define RP_MAX 4
#define RP_MARGIN 1.5 /* a round must come in at this many times the file's rate to be left as it is */

/* par: connections now; bytes, secs: what the last round read and how long it took (all its parts at once);
   needMbps: the file's own rate; ahead: bytes in the ring beyond what the demuxer has read; round: bytes one round
   brings. Returns the connections for the next round */
static inline int rp_next(int par, double bytes, double secs, double needMbps, double ahead, double round) {
  if (par >= RP_MAX || par < 1 || needMbps <= 0 || secs <= 0 || bytes <= 0)
    return par;
  if (bytes * 8 / 1e6 / secs >= needMbps * RP_MARGIN)
    return par; /* fast enough with room to spare */
  if (ahead > round)
    return par; /* the demuxer has more than a round in hand: no hurry */
  return par + 1;
}
#endif
