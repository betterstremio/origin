/* What a conversion's log says about speed (core/hproxy.c): bytes read from the source and sent to the TV in windows
   of 5 s, the time the demuxer waited for the source and the TV's connection was full, and for each segment how many
   times faster than real time it was made. Pure arithmetic with no clock or lock of its own, so a test can drive it:
   the caller passes the time and serialises the calls.

   The log stays small (Share logs keeps the last 400 lines): every window for the first minute, then one a minute, and
   in between any window in which the demuxer waited for more than 40 % of the time (a starving source), never more
   than CS_MAX_LINES lines. */
#ifndef SB_CONVSTAT_H
#define SB_CONVSTAT_H
#include <stdio.h>
#include <string.h>

#define CS_WINDOW_S 5.0
#define CS_FIRST_WINDOWS 12 /* all of them for the first minute */
#define CS_EVERY 12 /* then one a minute */
#define CS_WAIT_FRAC 0.4
#define CS_MAX_LINES 120
#define CS_SLOW_RT 1.2 /* a segment made slower than this many times real time is "slow" */

typedef struct {
  double secs; /* the window's length */
  double readMbps, outMbps; /* from the source / to the TV */
  double waitS, blockedS; /* the demuxer waited for the source; the TV's connection was full */
  int rounds;
} CsWin;

typedef struct {
  double t0; /* the window's start, 0 = none yet */
  double rdBytes, outBytes, waitS, blockedS;
  int rounds;
  int windows, lines; /* windows closed, lines asked for */
  double needMbps; /* the file's own rate (size over length), 0 unknown */
  CsWin last; /* the last window closed */
  /* gauges the readers keep up to date: the ring's fill ahead of the demuxer and its size, MiB; connections */
  double ringAheadMiB, ringMiB;
  int par;
  char host[64];
  /* segments */
  int segs, slow, runSeg; /* runSeg: the segment being made, -1 none */
  double runT0, lastEnd, lastRt; /* when it began; when the last one ended; its speed */
  double media, wall, cpu, readS, writeS, worstRt;
  /* the whole conversion */
  double totRd, totOut, totWait, totBlocked, t0All;
  int starved; /* windows with the demuxer waiting for more than CS_WAIT_FRAC of the time */
} ConvStat;

static inline void cs_reset(ConvStat *c) {
  memset(c, 0, sizeof *c);
  c->runSeg = -1;
  c->worstRt = -1;
}
/* whether a window that has just closed (and been counted) gets a line */
static inline int cs_log_window(ConvStat *c, const CsWin *w) {
  int n = c->windows - 1; /* (this one is already counted) */
  int starving = w->secs > 0 && w->waitS > CS_WAIT_FRAC * w->secs;
  if (c->lines >= CS_MAX_LINES)
    return 0;
  if (n < CS_FIRST_WINDOWS || n % CS_EVERY == 0 || starving)
    return 1;
  return 0;
}
/* Add to the window and close it once CS_WINDOW_S have passed (the first call only starts it). Returns 1 when a window
   closed and its line is to be logged (*out filled); 0 otherwise */
static inline int cs_note(ConvStat *c, double now, double rdBytes, double outBytes, double waitS, double blockedS,
                          int rounds, CsWin *out) {
  if (!c->t0) {
    c->t0 = now;
    if (!c->t0All)
      c->t0All = now;
  }
  c->rdBytes += rdBytes;
  c->outBytes += outBytes;
  c->waitS += waitS;
  c->blockedS += blockedS;
  c->rounds += rounds;
  c->totRd += rdBytes;
  c->totOut += outBytes;
  c->totWait += waitS;
  c->totBlocked += blockedS;
  double dt = now - c->t0;
  if (dt < CS_WINDOW_S)
    return 0;
  CsWin w = { dt, c->rdBytes * 8 / 1e6 / dt, c->outBytes * 8 / 1e6 / dt, c->waitS, c->blockedS, c->rounds };
  c->windows++;
  if (w.secs > 0 && w.waitS > CS_WAIT_FRAC * w.secs)
    c->starved++;
  c->last = w;
  c->t0 = now;
  c->rdBytes = c->outBytes = c->waitS = c->blockedS = 0;
  c->rounds = 0;
  if (!cs_log_window(c, &w))
    return 0;
  c->lines++;
  if (out)
    *out = w;
  return 1;
}
static inline void cs_window_text(const ConvStat *c, const CsWin *w, char *o, size_t n) {
  char need[32] = "";
  if (c->needMbps > 0)
    snprintf(need, sizeof need, " (file %.0f)", c->needMbps);
  snprintf(o, n,
           "%.0f s: read %.0f Mb/s%s, sent to the TV %.0f Mb/s, demuxer waited %.1f s, TV connection full %.1f s, "
           "ring %.0f of %.0f MiB ahead, %d round(s) on %d connection(s)%s%s",
           w->secs, w->readMbps, need, w->outMbps, w->waitS, w->blockedS, c->ringAheadMiB, c->ringMiB, w->rounds,
           c->par, c->host[0] ? " from " : "", c->host);
}
/* a segment made: how many times real time (its length over the time it took); 0 when nothing is known */
static inline double cs_seg_done(ConvStat *c, double now, double segDur, double wall, double cpu, double readS,
                                 double writeS) {
  double rt = wall > 0 && segDur > 0 ? segDur / wall : 0;
  c->segs++;
  c->media += segDur > 0 ? segDur : 0;
  c->wall += wall;
  c->cpu += cpu;
  c->readS += readS;
  c->writeS += writeS;
  c->lastEnd = now;
  c->lastRt = rt;
  c->runSeg = -1;
  if (rt > 0) {
    if (c->worstRt < 0 || rt < c->worstRt)
      c->worstRt = rt;
    if (rt < CS_SLOW_RT)
      c->slow++;
  }
  return rt;
}
/* what a segment's time went to: the processor, the source, the TV's connection, and the rest (the system running
   something else, or the converter waiting to be given the processor) */
static inline double cs_other(double wall, double cpu, double readS, double writeS) {
  double o = wall - cpu - readS - writeS;
  return o > 0 ? o : 0;
}
/* what the converter is doing now, for a stall to point at: making a segment (for how long), or waiting for the TV to
   ask (for how long, and how fast the last one was), with the last window's rates and the ring */
static inline void cs_state(const ConvStat *c, double now, char *o, size_t n) {
  char act[96];
  if (c->runSeg >= 0)
    snprintf(act, sizeof act, "making segment %d for %.1f s", c->runSeg, now - c->runT0);
  else if (c->lastEnd > 0)
    snprintf(act, sizeof act, "idle %.1f s since segment %.1fx real time", now - c->lastEnd, c->lastRt);
  else
    snprintf(act, sizeof act, "no segment made yet");
  snprintf(o, n,
           "converter %s; last window: read %.0f Mb/s (file %.0f), demuxer waited %.1f of %.0f s, TV connection full "
           "%.1f s; ring %.0f of %.0f MiB ahead; %d segment(s), %d slow",
           act, c->last.readMbps, c->needMbps, c->last.waitS, c->last.secs, c->last.blockedS, c->ringAheadMiB,
           c->ringMiB, c->segs, c->slow);
}
/* the whole conversion's speed in one line, for the end of it and for a stall to point at */
static inline void cs_summary(const ConvStat *c, double now, char *o, size_t n) {
  double up = c->t0All ? now - c->t0All : 0;
  double rd = up > 0 ? c->totRd * 8 / 1e6 / up : 0, out = up > 0 ? c->totOut * 8 / 1e6 / up : 0;
  double rt = c->wall > 0 ? c->media / c->wall : 0,
         free_ = c->wall - c->writeS > 0 ? c->media / (c->wall - c->writeS) : 0;
  snprintf(o, n,
           "%d segment(s), %.0f s of film made in %.0f s (%.1fx real time, %.1fx leaving out the time the TV's "
           "connection was full; slowest %.1fx, %d under %.1fx), cpu %.0f s, source wait %.0f s, TV connection full "
           "%.0f s; over %.0f s: read %.0f Mb/s, sent %.0f Mb/s, %d window(s) with the demuxer starved",
           c->segs, c->media, c->wall, rt, free_, c->worstRt < 0 ? 0 : c->worstRt, c->slow, CS_SLOW_RT, c->cpu,
           c->readS, c->writeS, up, rd, out, c->starved);
}
#endif
