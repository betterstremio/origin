#include "platform/plat.h"
#include "core/mkvsubs.h"
#include "core/net.h"
#include "core/picsub.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include <limits.h>
#include <time.h>
#include <errno.h>
#include <zlib.h>

/* ---- tuning (the same numbers as the web app's reader) ---- */
#define HEAD_BYTES (64 * 1024) /* first read: SeekHead, Info and Tracks live here */
#define CUES_FIRST (256 * 1024) /* first read of the Cues; a 2 h film's index is ~100-400 KB */
#define CUES_MAX (8 * 1024 * 1024)
#define TRACKS_MAX (4 * 1024 * 1024) /* the track list (with its ASS style headers): a bigger one is not believed */
#define BLOCK_BYTES 512 /* a BlockGroup header + one line of dialogue */
#define MERGE_BYTES (256 * 1024) /* blocks this close in one Cluster share one Range */
#define AHEAD_S 90.0
#define BEHIND_S 8.0
#define P2P_AHEAD_S 120.0 /* P2P streams: only what playback downloads anyway... */
#define P2P_MIN_AHEAD_S 12.0 /* ...and no further than the player has buffered (plus this), once it says */
#define READY_AHEAD_S 20.0 /* a chosen track counts as ready once the file is read this far past the playhead */
#define RATE 3 /* Ranges a second in the background... */
#define RATE_URGENT 8 /* ...and while the window around the playhead is missing */
#define FULL_TRACK_MAX 8000 /* above this many lines, only around the playhead */
#define KEEP_BEHIND_S 60.0 /* tracks not chosen keep only this much around the playhead */
#define KEEP_AHEAD_S 150.0
#define SEL_MAX 20000 /* the chosen track keeps everything up to this many lines... */
#define SEL_BEHIND_S 600.0 /* ...then this window */
#define SEL_AHEAD_S 900.0
#define PRUNE_EVERY 15.0
#define SCANNED_MAX 3000
#define DEFAULT_DUR_S 3.0
#define SCAN_CHUNK (512 * 1024)
#define SCAN_CHUNK_URGENT \
  (2 * 1024 * 1024) /* the playhead's own lines: a high-bitrate file holds only a fraction of a second in 512 KB */
#define SCAN_CHUNK_PICTURES \
  (4 * 1024 * 1024) /* ...and its pictures: a remux without their index has 4 MB a second or more to go through */
#define SCAN_AHEAD_S 60.0
#define SCAN_RATE 2
#define SCAN_MIN_BUFFER_S 15.0
#define PIC_SCAN_MIN_BUFFER_S \
  5.0 /* below this the film has the line to itself: its pictures wait, the playhead's too (pic_min_buffer) */
#define TIMEOUT_MS 15000
#define URGENT_TIMEOUT_MS 8000 /* the lines at the playhead: a stuck read is dropped and asked again sooner */
#define URGENT_MAX_LEN (1024L * 1024) /* ...when it is no bigger than this */
/* the disc's pictures (core/picsub.h): only the chosen track, and only near the playhead. A track is 20 to 60 MB in a
   film and a remux has up to 30 of them, all indexed block by block */
#ifndef SB_PICTURE_SUBS
#define SB_PICTURE_SUBS 0 /* (target.h) the platform's player does not show them: read and drawn here */
#endif
#define PIC_AHEAD_S 40.0
#define PIC_BEHIND_S 30.0 /* kept, for a jump back */
#define PIC_KEEP (8L * 1024 * 1024) /* the most kept of them, as they are in the file */
#define PIC_CHAIN 64 /* blocks looked back through for the one that stands on its own */
#define PIC_CLEAR_BYTES 1024 /* the first read of a block that follows a picture: most often it only clears it */
#define PIC_READ_MIN (4 * 1024) /* ...and of one that does not: about what the last pictures took */
#define PIC_READ_MAX (48 * 1024)
#define P2P_CHAPTERS_MAX (64LL * 1024 * 1024) /* P2P streams: Chapters stored further in would fetch pieces there */

enum {
  ID_EBML = 0x1A45DFA3,
  ID_SEGMENT = 0x18538067,
  ID_SEEKHEAD = 0x114D9B74,
  ID_SEEK = 0x4DBB,
  ID_SEEKID = 0x53AB,
  ID_SEEKPOS = 0x53AC,
  ID_INFO = 0x1549A966,
  ID_TSCALE = 0x2AD7B1,
  ID_DURATION = 0x4489,
  ID_TRACKS = 0x1654AE6B,
  ID_TRACKENTRY = 0xAE,
  ID_TRACKNUM = 0xD7,
  ID_TRACKTYPE = 0x83,
  ID_CODECID = 0x86,
  ID_CODECPRIV = 0x63A2,
  ID_LANG = 0x22B59C,
  ID_LANGBCP = 0x22B59D,
  ID_NAME = 0x536E,
  ID_FLAGDEFAULT = 0x88,
  ID_FLAGFORCED = 0x55AA,
  ID_FLAGHI = 0x55AB,
  ID_ENCODINGS = 0x6D80,
  ID_ENCODING = 0x6240,
  ID_COMPRESSION = 0x5034,
  ID_COMPALGO = 0x4254,
  ID_COMPSETTINGS = 0x4255,
  ID_ENCRYPTION = 0x5035,
  ID_CUES = 0x1C53BB6B,
  ID_CUEPOINT = 0xBB,
  ID_CUETIME = 0xB3,
  ID_CUETRACKPOS = 0xB7,
  ID_CUETRACK = 0xF7,
  ID_CUECLUSTER = 0xF1,
  ID_CUEREL = 0xF0,
  ID_CUEDUR = 0xB2,
  ID_CLUSTER = 0x1F43B675,
  ID_TIMESTAMP = 0xE7,
  ID_BLOCKGROUP = 0xA0,
  ID_BLOCK = 0xA1,
  ID_SIMPLEBLOCK = 0xA3,
  ID_BLOCKDUR = 0x9B,
  ID_CHAPTERS = 0x1043A770,
  ID_EDITION = 0x45B9,
  ID_EDHIDDEN = 0x45BD,
  ID_EDDEFAULT = 0x45DB,
  ID_ATOM = 0xB6,
  ID_CHSTART = 0x91,
  ID_CHEND = 0x92,
  ID_CHHIDDEN = 0x98,
  ID_CHENABLED = 0x4598,
  ID_CHDISPLAY = 0x80,
  ID_CHSTRING = 0x85,
  ID_AUDIO = 0xE1,
  ID_CHANNELS = 0x9F,
  ID_ATTACHMENTS = 0x1941A469,
  ID_BLOCKADDMAP = 0x41E4,
  ID_BLOCKADDTYPE = 0x41E7,
  ID_BLOCKADDEXTRA = 0x41ED
};

/* ---- EBML ---- */
typedef const unsigned char cu8;
static int read_id(cu8 *b, long n, long o, unsigned *id) {
  if (o < 0 || o >= n)
    return 0; /* (a negative place: a size from the file that did not fit a long) */
  unsigned c = b[o];
  int l = c & 0x80 ? 1 : c & 0x40 ? 2 : c & 0x20 ? 3 : c & 0x10 ? 4 : 0;
  if (!l || o + l > n)
    return 0;
  unsigned v = 0;
  for (int i = 0; i < l; i++)
    v = v * 256 + b[o + i];
  *id = v;
  return l;
}
static int read_size(cu8 *b, long n, long o, long long *size) { /* size -1 = unknown (all ones) */
  if (o < 0 || o >= n)
    return 0;
  unsigned c = b[o];
  int l = 1;
  unsigned m = 0x80;
  while (l <= 8 && !(c & m)) {
    l++;
    m >>= 1;
  }
  if (l > 8 || o + l > n)
    return 0;
  long long v = c & (m - 1);
  int ones = v == (long long)(m - 1);
  for (int i = 1; i < l; i++) {
    v = v * 256 + b[o + i];
    if (b[o + i] != 0xff)
      ones = 0;
  }
  *size = ones ? -1 : v;
  return l;
}
static unsigned long long read_uint(cu8 *b, long o, long n) {
  unsigned long long v = 0;
  for (long i = 0; i < n && i < 8; i++)
    v = v * 256 + b[o + i];
  return v;
}
static double read_float(cu8 *b, long o, long n) {
  if (n == 4) {
    uint32_t u = (uint32_t)read_uint(b, o, 4);
    float f;
    memcpy(&f, &u, 4);
    return f;
  }
  if (n == 8) {
    uint64_t u = read_uint(b, o, 8);
    double d;
    memcpy(&d, &u, 8);
    return d;
  }
  return 0;
}
static void read_str(cu8 *b, long o, long n, char *out, int cap) {
  int k = n < cap - 1 ? (int)n : cap - 1;
  memcpy(out, b + o, k);
  out[k] = 0;
  while (k > 0 && !out[k - 1])
    k--;
  out[k] = 0;
}
/* walks the children in b[start, end): fn returns 1 to stop; an element that doesn't fit ends the walk (size -1 passed
 * once) */
typedef int (*EachFn)(void *ctx, unsigned id, long d, long long size, long at);
static long each(cu8 *b, long n, long start, long end, EachFn fn, void *ctx) {
  long o = start;
  if (end > n)
    end = n;
  while (o < end) {
    unsigned id;
    int il = read_id(b, n, o, &id);
    if (!il)
      break;
    long long sz;
    int sl = read_size(b, n, o + il, &sz);
    if (!sl)
      break;
    long d = o + il + sl;
    if (sz < 0 || d + sz > end) {
      if (fn(ctx, id, d, -1, o))
        return o;
      break;
    }
    if (fn(ctx, id, d, sz, o))
      return o;
    o = d + (long)sz;
  }
  return o;
}

/* ---- the file ---- */
typedef struct {
  char name[64];
  int an, b, i;
  uint32_t c;
} AssStyle;
typedef struct {
  int resX, resY, nst;
  AssStyle st[48];
  char main[64];
} AssHdr;
typedef struct {
  int num, type, n, kind; /* kind 0 = not text, 1 SubRip-like text, 2 ASS, 3 pictures (core/picsub.h) */
  char codec[32], lang[16], bcp[24], name[128];
  int def, forced, sdh, encrypted, channels;
  int dvProfile, dvEl; /* Dolby Vision (its BlockAdditionMapping): the profile (0 none), an enhancement layer */
  int unindexed; /* pictures the file's index does not name: found by reading the file near the playhead */
  unsigned char *priv;
  long privLen;
  int compAlgo;
  unsigned char *compSet;
  long compSetLen;
  int hasComp;
} Track;
typedef struct {
  double t, d;
  long long cl;
  long rel;
  int num;
} Point;
typedef struct {
  long long cl;
  double t;
} ClusterT;
typedef struct {
  long long segStart, segEnd, size, cuesPos, tracksPos, chapPos, firstCluster, attachPos;
  double tscale, duration;
  Track tr[128];
  int ntr;
  int haveTracks;
  MkvChapter ch[64];
  int nch;
  int haveChapters;
  Point *pts;
  int npts;
  ClusterT *cls;
  int ncls;
  /* #81: the FIRST SeekHead read strictly (LG's webOS player reads only that one): the Cues it names (-1 none), the
     second SeekHead it links to (-1 none); a Cues element met before the first Cluster; the linked head when it lies
     inside the head's bytes (linkSeen; linkCues the Cues it names) */
  int headOk, h1Seen, h1Bad, frontCues, linkSeen, linkBad, clusterIn;
  long long h1Cues, h1Link, linkCues;
} Info;

/* ---- lines ---- */
typedef struct {
  double s, e;
  char *t;
  int an;
  float x, y;
  uint32_t color;
  unsigned char italic, bold, hidden;
  int layer;
} Line; /* hidden: no text of its own (a vector sign), kept for the styled renderer only */
typedef struct {
  Track *tr;
  Line *l;
  int *pidx;
  long long *skey;
  int n, cap;
  AssHdr *hdr;
  int state;
  int total, done;
  int scan;
  char **raw;
  unsigned *rser, nser;
  int rawOn;
} TState;
/* raw / rser: the events as the file has them, with the order they came in (only while rawOn: shown styled) */ /* state:
                                                                                                                   0
                                                                                                                   pending
                                                                                                                   1
                                                                                                                   harvesting
                                                                                                                   2
                                                                                                                   complete
                                                                                                                 */

enum { PIC_WANTED = 0, PIC_READING, PIC_HERE, PIC_LOST };
typedef struct {
  unsigned char *b;
  long n;
  unsigned char state, tries;
  signed char alone; /* picsub_peek's answer, how many objects it shows, and for how long (0 until the next one) */
  unsigned char objects;
  float hold;
} PicBlock;

/* ---- the film as it passes (mkv_passed): one request of the player's, and what is kept of it ---- */
#define PASS_CONNS 4
#define PASS_HEAD 48 /* the start of an element: its ID and size, and a block's track and time */
#define PASS_BLOCK_MAX (1024L * 1024)
#define PASS_KEEP (16L * 1024 * 1024) /* the most kept, as the file has it: every track of pictures, near the playhead */
#define PASS_BLOCKS 20000 /* ...and in no more than so many blocks and Clusters */
#define PASS_CLUSTERS 4000
#define PASS_BEHIND_S 60.0
#define PASS_AHEAD_S 300.0
#define PASS_WAIT_S 4.0 /* the player's next request may be for what is missing: so long it is waited for */
#define PASS_NEAR_S 3.0 /* what was passed over is read here only when the film is about to come to it */
typedef struct {
  unsigned conn; /* 0: none */
  int open, sync; /* sync: at stands among elements that are followed; 0: a Cluster is looked for */
  long long at, skip; /* the place of the next byte, and how many are of no interest from there */
  unsigned char h[PASS_HEAD]; /* the element that begins */
  int hn;
  unsigned char *b; /* ...and one that is kept whole: a block of pictures, or the track list (num -1) */
  long bn, want;
  int num;
  long long cl, clEnd, raw; /* the Cluster at at (-1 none): its place, its end, its time (-1 not read yet) */
  long hdr;
  int whole, ts; /* whole: which tracks have pictures was known all through it; ts: its last block's time in it */
  long long from; /* the first Cluster of this request, -1 none yet */
} Pass;
typedef struct {
  int num;
  long long cl, raw;
  long rel, n;
  unsigned char *b;
} PassBlock;
typedef struct {
  long long cl, end, raw;
  double at; /* when it came */
} PassCluster;

struct MkvSession {
  char *url;
  int p2p;
  pthread_t th;
  pthread_mutex_t mu;
  pthread_cond_t cv;
  int dead, refs;
  int state;
  char err[32];
  double pos, posAt, buffered; /* buffered: -1 the player does not say */
  int bufSaid; /* it has said so for this film */
  double jumpAt;
  int moving;
  int sel, wantN, listed;
  int idxWant, idxKind, idxJob; /* #81: mkv_open_index asked (set before the thread starts); MKV_IDX_* (under mu) */
  Info info;
  TState ts[64];
  int nts;
  Point *all;
  unsigned char *status, *tries;
  int nall; /* tries: reads of that point that came back without its line */
  /* Only the reader thread touches this window. Never shared across sessions or used for index validation. */
  unsigned char *window;
  long long windowStart;
  long windowLen;
  NetRange *net;
  double backoffUntil, backoffMs; /* (under mu) */
  int urgentRead; /* the read under way is for the playhead's lines (the session's thread only) */
  int fails;
  int haveFirst, firstDone;
  int firstSt; /* the file's first read (the latest try until one answers 2xx): its HTTP status (0 no answer) */
  long long firstTotal;
  int hdrLen[13], hdrLenBest;
  double sent[16];
  int nsent;
  double scanSent[16];
  int nscanSent;
  double prunedAt;
  int hasScan;
  int scanEnd; /* the scan read up to the end of the file: nothing more to read until the playhead jumps (under mu) */
  /* scan cursor */
  struct {
    int on;
    long long pos, clStart, end, need;
    long hdr; /* the Cluster's header, for the places in it */
    int inCl;
    unsigned gen; /* picGen as the Cluster began */
    long long raw;
    double ts;
  } cur;
  struct {
    long long cl, end;
    double t;
  } *scanned;
  int nscanned, capscanned;
  long long *seen;
  int nseen, capseen;
  /* the tracks of pictures (under mu): every one's places in the file, by track and time; the blocks of the chosen one
   */
  Point *pic;
  double picDelay; /* the subtitle delay (pic_pos) */
  int npic, picAny; /* picAny: there are such tracks (said before their index is read) */
  int picSel; /* the chosen one's track number, 0 none: pic[picAt .. picAt + picN) */
  int picAt, picN;
  int picCap; /* room in pic, and in pb as the chosen track has no index */
  unsigned picEpoch; /* the blocks were renumbered: one was found before others (pic_no) */
  double picFrom, picTo; /* a chosen track without index: the stretch of the film read for it so far */
  unsigned picGen; /* the choice, for a read under way */
  PicBlock *pb;
  long picBytes;
  int picGot, picBad, picRead; /* blocks read and lost since it was chosen; the first read's size for a picture */
  /* the film as it passes on its way to the player (under mu) */
  Pass pass[PASS_CONNS];
  double passAt; /* when a piece last came, 0 never */
  int passOff, passKnown; /* passOff: nothing of it is wanted; passKnown: passNum says which tracks have pictures */
  unsigned char passNum[256];
  PassBlock *pk;
  PassCluster *pc;
  int npk, capPk, npc, capPc;
  long pkBytes;
};

static double mono(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
static int net_err(int e) {
  return e == NR_NET || e == NR_TIMEOUT || e == NR_BUSY;
}

/* the short limit is for the whole transfer, so only a small read gets it: a whole Cluster (up to 16 MiB) needs the
 * long one on a slower link (a P2P stream's slow read is a piece coming) */
static int read_timeout(const MkvSession *s, long len) {
  return s->urgentRead && !s->p2p && len <= URGENT_MAX_LEN ? URGENT_TIMEOUT_MS : TIMEOUT_MS;
}
static void note_first(MkvSession *s, long long total, int status);
/* reads exactly [start, start+len): some CDNs end a response early, so the rest is asked for while each follow-up
 * brings bytes (3 empty ones end it) */
static int read_bytes(MkvSession *s, long long start, long len, unsigned char **out, long *got, long long *total,
                      int reuse) {
  unsigned char *acc = len > 0 ? malloc(len) : NULL;
  if (!acc) {
    if (total)
      *total = -1;
    *out = NULL;
    *got = 0;
    return NR_NET;
  } /* (nothing to ask for, or no memory for it: as an answer that brought nothing) */
  long have = 0;
  if (reuse && s->window && start >= s->windowStart && start - s->windowStart < s->windowLen) {
    long off = (long)(start - s->windowStart);
    have = s->windowLen - off;
    if (have > len)
      have = len;
    memcpy(acc, s->window + off, have);
  }
  long cached = have;
  int empty = 0, err = NR_OK;
  /* (the size the file's first answer gave: with its last bytes at hand nothing is asked past its end, which a server
     refuses with a 416, and seven of those in a row ended the session) */
  long long tot = reuse && s->info.size > 0 ? s->info.size : -1;
  while (have < len && !s->dead && !(have && tot > 0 && start + have >= tot)) {
    unsigned char *b;
    long g;
    long long t;
    int st;
    err = net_range_get(s->net, s->url, start + have, len - have, &b, &g, &t, &st, read_timeout(s, len - have));
    note_first(s, t, st);
    if (t > 0)
      tot = t;
    if (g > 0) {
      memcpy(acc + have, b, g);
      have += g;
      empty = 0;
      free(b);
    } else
      empty++;
    if (have >= len || (tot > 0 && start + have >= tot)) {
      err = NR_OK;
      break;
    }
    if (reuse && !g)
      break; /* let the session back off after a stalled request */
    if (err != NR_OK && err != NR_NET && err != NR_TIMEOUT)
      break;
    if (empty >= 3)
      break;
  }
  if (total)
    *total = tot;
  if (!have || (reuse && have < len && start + have != tot)) {
    free(acc);
    *out = NULL;
    *got = 0;
    return err ? err : NR_NET;
  }
  /* Keep the last complete subtitle range, so the next read that starts inside it is served from memory. A read that
   * ends short returns above without storing its bytes. */
  if (reuse && have > cached && have <= 512 * 1024) {
    unsigned char *copy = realloc(s->window, have);
    if (copy) {
      s->window = copy;
      s->windowStart = start;
      s->windowLen = have;
      memcpy(copy, acc, have);
    }
  }
  *out = acc;
  *got = have;
  return NR_OK;
}
static int range_full(MkvSession *s, long long start, long len, unsigned char **out, long *got, long long *total) {
  return read_bytes(s, start, len, out, got, total, 0);
}
static int subtitle_range(MkvSession *s, long long start, long len, unsigned char **out, long *got) {
  if (start < 0 || len <= 0 || start > LLONG_MAX - len) {
    *out = NULL;
    *got = 0;
    return NR_NET;
  }
  return read_bytes(s, start, len, out, got, NULL, 1);
}
static int range_once(MkvSession *s, long long start, long len, unsigned char **out, long *got) {
  long long t;
  int st;
  return net_range_get(s->net, s->url, start, len, out, got, &t, &st, read_timeout(s, len));
}

/* ---- head: Segment, SeekHead, Info, Tracks, Chapters ---- */
typedef struct {
  cu8 *b;
  long n;
  Info *info;
  Track *t;
  void *x;
  int which;
  long long pos;
} Ctx;
static uint32_t ass_color(const char *s) { /* "&H00FFFFFF" (AABBGGRR) -> 0xRRGGBB | 0xff000000; 0 when unparsable */
  while (*s == '&' || *s == 'H' || *s == 'h')
    s++;
  char hex[9];
  int k = 0;
  while (isxdigit((unsigned char)*s) && k < 8)
    hex[k++] = *s++;
  hex[k] = 0;
  if (!k)
    return 0;
  unsigned long v = strtoul(hex, NULL, 16);
  unsigned r = v & 255, g = (v >> 8) & 255, b = (v >> 16) & 255;
  return 0xff000000u | (r << 16) | (g << 8) | b;
}
static int legacy_align(int a) {
  int col = a & 3 ? a & 3 : 2;
  if (a & 4)
    return col + 6;
  if (a & 8)
    return col + 3;
  return col;
}
static int each_comp(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (sz < 0)
    return 0;
  if (id == ID_COMPALGO)
    c->t->compAlgo = (int)read_uint(c->b, d, sz);
  else if (id == ID_COMPSETTINGS) {
    free(c->t->compSet);
    c->t->compSet = malloc(sz ? sz : 1);
    c->t->compSetLen = c->t->compSet ? (long)sz : 0; /* (no memory: no bytes to put back) */
    if (c->t->compSetLen)
      memcpy(c->t->compSet, c->b + d, sz);
  }
  return 0;
}
static int each_encoding(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (sz < 0)
    return 0;
  if (id == ID_ENCRYPTION)
    c->t->encrypted = 1;
  else if (id == ID_COMPRESSION) {
    c->t->hasComp = 1;
    c->t->compAlgo = 0;
    each(c->b, c->n, d, d + (long)sz, each_comp, c);
  }
  return 0;
}
static int each_encodings(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (id == ID_ENCODING && sz >= 0)
    each(c->b, c->n, d, d + (long)sz, each_encoding, c);
  return 0;
}
static int each_audio(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (id == ID_CHANNELS && sz >= 0)
    c->t->channels = (int)read_uint(c->b, d, sz);
  return 0;
}
/* a BlockAdditionMapping: Dolby Vision's configuration record (dvcC / dvvC / dvwC): version, then profile 7 bits, level
   6, RPU, enhancement layer and base layer present */
static int each_addmap(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (sz < 0)
    return 0;
  if (id == ID_BLOCKADDTYPE)
    c->which = (int)read_uint(c->b, d, sz);
  else if (id == ID_BLOCKADDEXTRA && sz >= 4)
    c->pos = d;
  return 0;
}
static int each_track(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  Track *t = c->t;
  (void)at;
  if (sz < 0)
    return 0;
  switch (id) {
  case ID_BLOCKADDMAP: {
    Ctx k = *c;
    k.which = 0;
    k.pos = -1;
    each(c->b, c->n, d, d + (long)sz, each_addmap, &k);
    if (k.pos >= 0 && (k.which == 0x64766343 || k.which == 0x64767643 || k.which == 0x64767743)) {
      cu8 *r = c->b + k.pos;
      t->dvProfile = r[2] >> 1;
      t->dvEl = (r[3] >> 1) & 1;
    }
  } break;
  case ID_AUDIO:
    each(c->b, c->n, d, d + (long)sz, each_audio, c);
    break; /* the channels, for the audio choice */
  case ID_TRACKNUM:
    t->num = (int)read_uint(c->b, d, sz);
    break;
  case ID_TRACKTYPE:
    t->type = (int)read_uint(c->b, d, sz);
    break;
  case ID_CODECID:
    read_str(c->b, d, sz, t->codec, sizeof t->codec);
    break;
  case ID_CODECPRIV:
    free(t->priv);
    t->priv = malloc(sz + 1);
    t->privLen = 0;
    if (t->priv) { /* (no memory: the track goes on without its private data, as one that has none) */
      memcpy(t->priv, c->b + d, sz);
      t->priv[sz] = 0;
      t->privLen = (long)sz;
    }
    break;
  case ID_LANG:
    read_str(c->b, d, sz, t->lang, sizeof t->lang);
    break;
  case ID_LANGBCP:
    read_str(c->b, d, sz, t->bcp, sizeof t->bcp);
    break;
  case ID_NAME:
    read_str(c->b, d, sz, t->name, sizeof t->name);
    break;
  case ID_FLAGDEFAULT:
    t->def = read_uint(c->b, d, sz) != 0;
    break;
  case ID_FLAGFORCED:
    t->forced = read_uint(c->b, d, sz) != 0;
    break;
  case ID_FLAGHI:
    t->sdh = read_uint(c->b, d, sz) != 0;
    break;
  case ID_ENCODINGS:
    each(c->b, c->n, d, d + (long)sz, each_encodings, c);
    break; /* zlib (old mkvmerge default) or header stripping; encrypted tracks are skipped */
  }
  return 0;
}
static int each_tracks(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (id != ID_TRACKENTRY || sz < 0 || c->info->ntr >= 128)
    return 0;
  Track *t = &c->info->tr[c->info->ntr];
  memset(t, 0, sizeof *t);
  strcpy(t->lang, "eng");
  t->def = 1;
  Ctx k = *c;
  k.t = t;
  each(c->b, c->n, d, d + (long)sz, each_track, &k);
  if (t->bcp[0])
    snprintf(t->lang, sizeof t->lang, "%.*s", (int)sizeof t->lang - 1, t->bcp);
  if (!strcmp(t->lang, "und"))
    t->lang[0] = 0;
  c->info->ntr++;
  return 0;
}
static void parse_tracks(Info *info, cu8 *b, long n, long d, long long sz) {
  Ctx c = { b, n, info, NULL, NULL, 0, 0 };
  info->ntr = 0;
  each(b, n, d, d + (long)sz, each_tracks, &c);
  info->haveTracks = 1;
}

typedef struct {
  int hidden, def, n;
  MkvChapter l[64];
} Edition;
typedef struct {
  double s, e;
  char name[96];
  int hidden, on;
} Atom;
static int each_chdisplay(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  Atom *a = c->x;
  (void)at;
  if (id == ID_CHSTRING && sz >= 0 && !a->name[0])
    read_str(c->b, d, sz, a->name, sizeof a->name);
  return 0;
}
static int each_atom(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  Atom *a = c->x;
  (void)at;
  if (sz < 0)
    return 0;
  if (id == ID_CHSTART)
    a->s = read_uint(c->b, d, sz) / 1e9;
  else if (id == ID_CHEND)
    a->e = read_uint(c->b, d, sz) / 1e9;
  else if (id == ID_CHHIDDEN)
    a->hidden = read_uint(c->b, d, sz) != 0;
  else if (id == ID_CHENABLED)
    a->on = read_uint(c->b, d, sz) != 0;
  else if (id == ID_CHDISPLAY && !a->name[0])
    each(c->b, c->n, d, d + (long)sz, each_chdisplay, c);
  return 0;
}
static int each_edition(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  Edition *e = c->x;
  (void)at;
  if (sz < 0)
    return 0;
  if (id == ID_EDHIDDEN)
    e->hidden = read_uint(c->b, d, sz) != 0;
  else if (id == ID_EDDEFAULT)
    e->def = read_uint(c->b, d, sz) != 0;
  else if (id == ID_ATOM) {
    Atom a;
    memset(&a, 0, sizeof a);
    a.e = -1;
    a.on = 1;
    Ctx k = *c;
    k.x = &a;
    each(c->b, c->n, d, d + (long)sz, each_atom, &k);
    if (!a.hidden && a.on && e->n < 64) {
      e->l[e->n].s = a.s;
      e->l[e->n].e = a.e;
      snprintf(e->l[e->n].name, sizeof e->l[e->n].name, "%s", a.name);
      e->n++;
    }
  }
  return 0;
}
typedef struct {
  Edition ed[8];
  int n;
} Editions;
static int each_chapters(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  Editions *E = c->x;
  (void)at;
  if (id != ID_EDITION || sz < 0 || E->n >= 8)
    return 0;
  Edition *e = &E->ed[E->n];
  memset(e, 0, sizeof *e);
  Ctx k = *c;
  k.x = e;
  each(c->b, c->n, d, d + (long)sz, each_edition, &k);
  if (!e->hidden && e->n)
    E->n++;
  return 0;
}
static int cmp_ch(const void *a, const void *b) {
  double x = ((const MkvChapter *)a)->s, y = ((const MkvChapter *)b)->s;
  return x < y ? -1 : x > y;
}
/* the default (else first visible) edition, sorted; a missing end is the next chapter's start */
static void parse_chapters(Info *info, cu8 *b, long n, long d, long long sz) {
  Editions *E = calloc(1, sizeof *E);
  Ctx c = { b, n, info, NULL, E, 0, 0 };
  each(b, n, d, d + (long)sz, each_chapters, &c);
  Edition *pick = NULL;
  for (int i = 0; i < E->n; i++)
    if (E->ed[i].def) {
      pick = &E->ed[i];
      break;
    }
  if (!pick && E->n)
    pick = &E->ed[0];
  info->nch = 0;
  if (pick) {
    memcpy(info->ch, pick->l, pick->n * sizeof *pick->l);
    info->nch = pick->n;
    qsort(info->ch, info->nch, sizeof *info->ch, cmp_ch);
    for (int j = 0; j + 1 < info->nch; j++)
      if (info->ch[j].e < 0)
        info->ch[j].e = info->ch[j + 1].s;
  }
  info->haveChapters = 1;
  free(E);
}
static int each_seek(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (sz < 0)
    return 0;
  if (id == ID_SEEKID)
    c->which = (int)read_uint(c->b, d, sz);
  else if (id == ID_SEEKPOS)
    c->pos = (long long)read_uint(c->b, d, sz);
  return 0;
}
/* #81: one SeekHead read strictly: every child complete, each Seek a SeekID (a valid EBML ID of 1-4 bytes) and a
   SeekPosition (unsigned, 1-8 bytes, inside the Segment and the file). *cues / *link: the absolute places it names for
   Cues and for another SeekHead (not itself; -1 none). 0 = malformed */
static int span_ok(const Info *i, long long abs, long long end);
static int seekhead_strict(cu8 *b, long n, long d, long long sz, const Info *i, long long selfAt, long long *cues,
                           long long *link) {
  *cues = *link = -1;
  long long segLen = i->segEnd >= 0 ? i->segEnd - i->segStart : -1;
  if (i->size > 0 && (segLen < 0 || i->segStart + segLen > i->size))
    segLen = i->size - i->segStart;
  if (sz < 0 || sz > n - d)
    return 0; /* (tested before it is a long: a 32-bit long would cut a big size short) */
  long end = d + (long)sz;
  for (long o = d; o < end;) {
    unsigned id;
    long long esz;
    int il = read_id(b, end, o, &id), sl = il ? read_size(b, end, o + il, &esz) : 0;
    if (!il || !sl || esz < 0 || o + il + sl + esz > end)
      return 0;
    long ed = o + il + sl;
    o = ed + (long)esz;
    if (id != ID_SEEK)
      continue; /* (Void, CRC-32) */
    long long which = -1, pos = -1;
    for (long q = ed; q < ed + (long)esz;) {
      unsigned cid;
      long long csz;
      int cil = read_id(b, ed + (long)esz, q, &cid), csl = cil ? read_size(b, ed + (long)esz, q + cil, &csz) : 0;
      if (!cil || !csl || csz < 0 || q + cil + csl + csz > ed + esz)
        return 0;
      long cd = q + cil + csl;
      q = cd + (long)csz;
      if (cid == ID_SEEKID) {
        if (csz < 1 || csz > 4 || which >= 0)
          return 0;
        unsigned c0 = b[cd];
        int l = c0 & 0x80 ? 1 : c0 & 0x40 ? 2 : c0 & 0x20 ? 3 : c0 & 0x10 ? 4 : 0;
        if (l != csz)
          return 0; /* not an EBML ID */
        which = (long long)read_uint(b, cd, (long)csz);
        unsigned long long bits = (1ull << (7 * l)) - 1, v = (unsigned long long)which & bits;
        if (v == 0 || v == bits)
          return 0; /* reserved: all value bits 0 or 1 */
      } else if (cid == ID_SEEKPOS) {
        if (csz < 1 || csz > 8 || pos >= 0)
          return 0;
        unsigned long long u = read_uint(b, cd, (long)csz);
        if (u > (unsigned long long)LLONG_MAX - (unsigned long long)i->segStart)
          return 0;
        pos = (long long)u;
      }
    }
    if (which < 0 || pos < 0)
      return 0;
    if (segLen >= 0 && pos >= segLen)
      return 0; /* past the Segment or the file */
    long long abs = i->segStart + pos;
    if ((unsigned)which == ID_CUES && *cues < 0)
      *cues = abs;
    else if ((unsigned)which == ID_SEEKHEAD && *link < 0) {
      if (abs == selfAt)
        return 0;
      *link = abs;
    }
  }
  return 1;
}
static int each_seekhead(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (id != ID_SEEK || sz < 0)
    return 0;
  Ctx k = *c;
  k.which = 0;
  k.pos = -1;
  each(c->b, c->n, d, d + (long)sz, each_seek, &k);
  Info *i = c->info;
  if (k.pos < 0 || k.pos > LLONG_MAX - i->segStart || (i->size > 0 && i->segStart + k.pos >= i->size))
    return 0; /* a place past the file's end (or past any file): not believed */
  long long abs = i->segStart + k.pos;
  if ((unsigned)k.which == ID_CUES)
    i->cuesPos = abs;
  else if ((unsigned)k.which == ID_TRACKS && i->tracksPos < 0)
    i->tracksPos = abs;
  else if ((unsigned)k.which == ID_CHAPTERS && i->chapPos < 0)
    i->chapPos = abs;
  else if ((unsigned)k.which == ID_ATTACHMENTS && i->attachPos < 0)
    i->attachPos = abs;
  return 0;
}
static int each_info(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (sz < 0)
    return 0;
  if (id == ID_TSCALE) {
    c->info->tscale = (double)read_uint(c->b, d, sz);
    if (c->info->tscale <= 0)
      c->info->tscale = 1000000;
  } else if (id == ID_DURATION)
    c->info->duration = read_float(c->b, d, sz);
  return 0;
}
static int each_segment(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  Info *i = c->info;
  if (id == ID_CLUSTER) {
    i->firstCluster = at;
    i->clusterIn = at >= i->segStart && d > at && (i->segEnd < 0 || d <= i->segEnd) && (i->size <= 0 || d <= i->size);
    /* (#81: its whole header, ID and size, inside the Segment and the file) */
    return 1;
  }
  if (sz < 0) {
    if (id == ID_TRACKS && i->tracksPos < 0)
      i->tracksPos = at;
    return 1;
  }
  if (id == ID_SEEKHEAD) {
    if (!i->h1Seen) {
      i->h1Seen = 1;
      if (!span_ok(i, at, d + sz) || !seekhead_strict(c->b, c->n, d, sz, i, at, &i->h1Cues, &i->h1Link))
        i->h1Bad = 1;
    } else if (i->h1Link >= 0 && at == i->h1Link && !i->linkSeen) {
      long long dummy;
      i->linkSeen = 1;
      if (!span_ok(i, at, d + sz) || !seekhead_strict(c->b, c->n, d, sz, i, at, &i->linkCues, &dummy))
        i->linkBad = 1;
    } /* #81 */
    each(c->b, c->n, d, d + (long)sz, each_seekhead, c);
  } else if (id == ID_INFO)
    each(c->b, c->n, d, d + (long)sz, each_info, c);
  else if (id == ID_TRACKS)
    parse_tracks(i, c->b, c->n, d, sz);
  else if (id == ID_CHAPTERS)
    parse_chapters(i, c->b, c->n, d, sz);
  else if (id == ID_CUES && i->cuesPos < 0)
    i->cuesPos = at; /* the index written at the front */
  if (id == ID_CUES)
    i->frontCues = 1; /* #81 */
  else if (id == ID_ATTACHMENTS && i->attachPos < 0)
    i->attachPos = at;
  return 0;
}
static int parse_head(Info *i, cu8 *b, long n) {
  unsigned id;
  long long sz;
  int il = read_id(b, n, 0, &id);
  if (!il || id != ID_EBML)
    return 0;
  int sl = read_size(b, n, il, &sz);
  if (!sl || sz < 0 || sz > n - (il + sl))
    return 0; /* (the EBML header lies inside the first read; tested before it is a long) */
  long o = il + sl + (long)sz;
  il = read_id(b, n, o, &id);
  if (!il || id != ID_SEGMENT)
    return 0;
  sl = read_size(b, n, o + il, &sz);
  if (!sl)
    return 0;
  i->segStart = o + il + sl;
  i->segEnd = sz < 0 ? -1 : i->segStart + sz;
  i->tscale = 1000000;
  i->cuesPos = i->tracksPos = i->chapPos = i->firstCluster = i->attachPos = -1;
  i->h1Cues = i->h1Link = i->linkCues = -1;
  Ctx c = { b, n, i, NULL, NULL, 0, 0 };
  each(b, n, (long)i->segStart, n, each_segment, &c);
  i->duration = i->duration * i->tscale / 1e9;
  return 1;
}

/* ---- Cues ---- */
typedef struct {
  Ctx c;
  long long time;
  struct {
    int trk;
    long long cl;
    long rel;
    long long dur;
  } p[8];
  int np;
  Point *pts;
  int npts, cap;
  ClusterT *cls;
  int ncls, capc;
  const unsigned char *want;
  int oom; /* a list could not grow: the index is incomplete */
} CueCtx;
static int each_ctp(void *c_, unsigned id, long d, long long sz, long at) {
  CueCtx *q = c_;
  (void)at;
  if (sz < 0)
    return 0;
  int k = q->np - 1;
  if (id == ID_CUETRACK)
    q->p[k].trk = (int)read_uint(q->c.b, d, sz);
  else if (id == ID_CUECLUSTER) {
    const Info *i = q->c.info;
    unsigned long long u = read_uint(q->c.b, d, sz);
    long long room = i->size > 0 ? i->size - i->segStart : LLONG_MAX - i->segStart;
    q->p[k].cl = room > 0 && u < (unsigned long long)room ? (long long)u : -1; /* (a Cluster past the file's end: none) */
  }
  else if (id == ID_CUEREL)
    q->p[k].rel = (long)read_uint(q->c.b, d, sz);
  else if (id == ID_CUEDUR)
    q->p[k].dur = (long long)read_uint(q->c.b, d, sz);
  return 0;
}
static int each_cp(void *c_, unsigned id, long d, long long sz, long at) {
  CueCtx *q = c_;
  (void)at;
  if (sz < 0)
    return 0;
  if (id == ID_CUETIME)
    q->time = (long long)read_uint(q->c.b, d, sz);
  else if (id == ID_CUETRACKPOS && q->np < 8) {
    q->np++;
    q->p[q->np - 1].trk = 0;
    q->p[q->np - 1].cl = -1;
    q->p[q->np - 1].rel = -1;
    q->p[q->np - 1].dur = -1;
    each(q->c.b, q->c.n, d, d + (long)sz, each_ctp, q);
  }
  return 0;
}
static int each_cues(void *c_, unsigned id, long d, long long sz, long at) {
  CueCtx *q = c_;
  (void)at;
  if (id != ID_CUEPOINT || sz < 0)
    return 0;
  q->time = -1;
  q->np = 0;
  each(q->c.b, q->c.n, d, d + (long)sz, each_cp, q);
  if (q->time < 0)
    return 0;
  double scale = q->c.info->tscale / 1e9;
  for (int j = 0; j < q->np; j++) {
    if (q->p[j].cl >= 0) { /* every Cluster's time, for scan mode */
      if (!q->ncls || q->cls[q->ncls - 1].cl != q->c.info->segStart + q->p[j].cl) {
        if (q->ncls == q->capc) {
          ClusterT *g = realloc(q->cls, (q->capc ? q->capc * 2 : 1024) * sizeof *q->cls);
          if (!g) {
            q->oom = 1;
            return 1; /* (no memory: the walk stops, and load_cues drops the index) */
          }
          q->cls = g;
          q->capc = q->capc ? q->capc * 2 : 1024;
        }
        q->cls[q->ncls].cl = q->c.info->segStart + q->p[j].cl;
        q->cls[q->ncls].t = q->time * scale;
        q->ncls++;
      }
    }
    if (q->p[j].trk <= 0 || q->p[j].trk > 255 || !q->want[q->p[j].trk] || q->p[j].cl < 0)
      continue;
    if (q->npts == q->cap) {
      Point *g = realloc(q->pts, (q->cap ? q->cap * 2 : 1024) * sizeof *q->pts);
      if (!g) {
        q->oom = 1;
        return 1; /* (no memory: as above) */
      }
      q->pts = g;
      q->cap = q->cap ? q->cap * 2 : 1024;
    }
    Point *p = &q->pts[q->npts++];
    p->t = q->time * scale;
    p->d = q->p[j].dur >= 0 ? q->p[j].dur * scale : -1;
    p->cl = q->c.info->segStart + q->p[j].cl;
    p->rel = q->p[j].rel;
    p->num = q->p[j].trk;
  }
  return 0;
}
static int cmp_pt(const void *a, const void *b) {
  const Point *x = a, *y = b;
  if (x->t != y->t)
    return x->t < y->t ? -1 : 1;
  if (x->cl != y->cl)
    return x->cl < y->cl ? -1 : 1;
  return x->rel < y->rel ? -1 : x->rel > y->rel;
}
static int cmp_cl(const void *a, const void *b) {
  const ClusterT *x = a, *y = b;
  return x->cl < y->cl ? -1 : x->cl > y->cl;
}
/* NR_OK with info->pts filled (may be 0 points), 1 = no usable index, or a net error */
static int load_cues(MkvSession *s) {
  Info *i = &s->info;
  if (i->cuesPos < 0 || getenv("SB_MKV_NOCUES"))
    return 1; /* SB_MKV_NOCUES: development, try the scan path */
  long first = CUES_FIRST;
  if (i->size > 0 && i->cuesPos + first > i->size)
    first = (long)(i->size - i->cuesPos);
  unsigned char *b;
  long n;
  int e = range_full(s, i->cuesPos, first, &b, &n, NULL);
  if (e)
    return e;
  unsigned id;
  long long sz;
  int il = read_id(b, n, 0, &id);
  if (!il || id != ID_CUES) {
    free(b);
    return il && id == ID_EBML ? NR_NORANGE : 1;
  }
  int sl = read_size(b, n, il, &sz);
  if (!sl || sz <= 0 || sz > CUES_MAX) {
    free(b);
    return 1;
  }
  long d = il + sl;
  if (d + sz > n) {
    free(b);
    e = range_full(s, i->cuesPos, d + (long)sz, &b, &n, NULL);
    if (e)
      return e;
    if (n < d + sz) {
      free(b);
      return 1;
    }
  }
  unsigned char want[256] = { 0 };
  for (int k = 0; k < i->ntr; k++)
    if (i->tr[k].type == 17 && i->tr[k].kind && i->tr[k].num > 0 && i->tr[k].num < 256)
      want[i->tr[k].num] = 1;
  CueCtx q;
  memset(&q, 0, sizeof q);
  q.c.b = b;
  q.c.n = n;
  q.c.info = i;
  q.want = want;
  each(b, n, d, d + (long)sz, each_cues, &q);
  free(b);
  if (q.oom) {
    free(q.pts);
    free(q.cls);
    return 1; /* part of an index would hide the lines it lost behind "ready": none, so the scan reads them */
  }
  qsort(q.pts, q.npts, sizeof *q.pts, cmp_pt);
  qsort(q.cls, q.ncls, sizeof *q.cls, cmp_cl);
  /* one entry per Cluster (the first time seen wins, as the points come in time order per Cluster) */
  int w = 0;
  for (int k = 0; k < q.ncls; k++)
    if (!w || q.cls[w - 1].cl != q.cls[k].cl)
      q.cls[w++] = q.cls[k];
  q.ncls = w;
  i->pts = q.pts;
  i->npts = q.npts;
  i->cls = q.cls;
  i->ncls = q.ncls;
  return NR_OK;
}

/* ---- ASS ---- */
static void parse_ass_header(AssHdr *h, const char *priv) {
  memset(h, 0, sizeof *h);
  if (!priv)
    goto defaults;
  char sec[64] = "";
  char fmt[24][24];
  int nf = 0;
  const char *p = priv;
  while (*p) {
    const char *e = p;
    while (*e && *e != '\n')
      e++;
    char line[1024];
    int l = (int)(e - p);
    if (l > 1023)
      l = 1023;
    memcpy(line, p, l);
    line[l] = 0;
    p = *e ? e + 1 : e;
    char *t = line;
    while (isspace((unsigned char)*t))
      t++;
    int tl = (int)strlen(t);
    while (tl && isspace((unsigned char)t[tl - 1]))
      t[--tl] = 0;
    if (t[0] == '[' && tl && t[tl - 1] == ']') {
      snprintf(sec, sizeof sec, "%s", t);
      for (char *q = sec; *q; q++)
        *q = (char)tolower((unsigned char)*q);
      continue;
    }
    if (!strncasecmp(t, "PlayResX", 8)) {
      char *c = strchr(t, ':');
      if (c)
        h->resX = atoi(c + 1);
    } else if (!strncasecmp(t, "PlayResY", 8)) {
      char *c = strchr(t, ':');
      if (c)
        h->resY = atoi(c + 1);
    } else if (strstr(sec, "styles") && !strncasecmp(t, "Format", 6)) {
      char *c = strchr(t, ':');
      nf = 0;
      if (c) {
        char *tokenState = NULL;
        char *tok = strtok_r(c + 1, ",", &tokenState);
        while (tok && nf < 24) {
          while (isspace((unsigned char)*tok))
            tok++;
          snprintf(fmt[nf], 24, "%s", tok);
          for (char *q = fmt[nf]; *q; q++)
            *q = (char)tolower((unsigned char)*q);
          int fl = (int)strlen(fmt[nf]);
          while (fl && isspace((unsigned char)fmt[nf][fl - 1]))
            fmt[nf][--fl] = 0;
          nf++;
          tok = strtok_r(NULL, ",", &tokenState);
        }
      }
    } else if (strstr(sec, "styles") && !strncasecmp(t, "Style", 5) && nf && h->nst < 48) {
      char *c = strchr(t, ':');
      if (!c)
        continue;
      AssStyle *st = &h->st[h->nst];
      memset(st, 0, sizeof *st);
      int align = 2, k = 0;
      char *q = c + 1;
      while (q && k < nf) {
        char *comma = strchr(q, ',');
        if (comma && k < nf - 1)
          *comma = 0;
        while (isspace((unsigned char)*q))
          q++;
        if (!strcmp(fmt[k], "name")) {
          snprintf(st->name, sizeof st->name, "%s", q);
          for (char *z = st->name; *z; z++)
            *z = (char)tolower((unsigned char)*z);
        } else if (!strcmp(fmt[k], "alignment"))
          align = atoi(q);
        else if (!strcmp(fmt[k], "bold"))
          st->b = atoi(q) != 0;
        else if (!strcmp(fmt[k], "italic"))
          st->i = atoi(q) != 0;
        else if (!strcmp(fmt[k], "primarycolour") || !strcmp(fmt[k], "primarycolor"))
          st->c = ass_color(q);
        k++;
        q = comma && k < nf ? comma + 1 : NULL;
      }
      if (!strstr(sec, "v4+"))
        align = legacy_align(align); /* SSA v4 numbering */
      st->an = align >= 1 && align <= 9 ? align : 2;
      if (!h->main[0])
        snprintf(h->main, sizeof h->main, "%s", st->name);
      h->nst++;
    }
  }
defaults: /* libass defaults when only one or neither is given */
  if (!h->resX && !h->resY) {
    h->resX = 384;
    h->resY = 288;
  } else if (!h->resY)
    h->resY = h->resX == 1280 ? 1024 : h->resX * 3 / 4;
  else if (!h->resX)
    h->resX = h->resY == 1024 ? 1280 : h->resY * 4 / 3;
}
static const AssStyle *ass_style(const AssHdr *h, const char *name) {
  static const AssStyle def = { "", 2, 0, 0, 0 };
  for (int i = 0; i < h->nst; i++)
    if (!strcmp(h->st[i].name, name))
      return &h->st[i];
  for (int i = 0; i < h->nst; i++)
    if (!strcmp(h->st[i].name, "default"))
      return &h->st[i];
  return &def;
}
/* one ASS event (ReadOrder,Layer,Style,Name,MarginL,MarginR,MarginV,Effect,Text) -> a line: plain text, alignment,
   position, and the colour/italic/bold that hold for the whole line (the dialogue style follows the viewer's colour;
   signs keep theirs) */
static int ass_line(const char *payload, double s, double e, const AssHdr *h, Line *out) {
  const char *f[9];
  int nf = 0;
  const char *p = payload;
  f[nf++] = p;
  while (*p && nf < 9) {
    if (*p == ',')
      f[nf++] = p + 1;
    p++;
  }
  if (nf < 9)
    return 0;
  char sname[64];
  {
    const char *a = f[2], *b = f[3] - 1;
    while (a < b && isspace((unsigned char)*a))
      a++;
    while (b > a && isspace((unsigned char)b[-1]))
      b--;
    int l = (int)(b - a);
    if (l > 63)
      l = 63;
    memcpy(sname, a, l);
    sname[l] = 0;
    for (char *z = sname; *z; z++)
      *z = (char)tolower((unsigned char)*z);
  }
  const AssStyle *st = ass_style(h, sname);
  uint32_t baseCol =
      sname[0] && strcmp(sname, "default") && strcmp(sname, h->main) && st->c && (st->c & 0xffffff) != 0xffffff ? st->c
                                                                                                                : 0;
  int an = st->an, it = st->i, bd = st->b, drawing = 0, anyStyleChange = 0;
  uint32_t col = baseCol;
  float x = -1, y = -1;
  const char *text = f[8];
  size_t tl = strlen(text);
  char *plain = malloc(tl + 2);
  size_t o = 0;
  for (size_t i = 0; i < tl;) {
    char ch = text[i];
    if (ch == '{') {
      const char *j = strchr(text + i, '}');
      size_t end = j ? (size_t)(j - text) : tl;
      for (size_t k = i + 1; k < end; k++) {
        if (text[k] != '\\')
          continue;
        const char *t = text + k + 1;
        if (!strncmp(t, "an", 2) && isdigit((unsigned char)t[2])) {
          int n = t[2] - '0';
          if (n >= 1 && n <= 9)
            an = n;
        } else if (t[0] == 'a' && isdigit((unsigned char)t[1])) {
          int n = atoi(t + 1);
          if (n > 0)
            an = legacy_align(n);
        } else if (!strncmp(t, "pos(", 4) || !strncmp(t, "move(", 5)) {
          const char *q = strchr(t, '(') + 1;
          float a, b;
          if (sscanf(q, "%f , %f", &a, &b) == 2 || sscanf(q, "%f,%f", &a, &b) == 2) {
            x = a;
            y = b;
          }
        } else if (t[0] == 'i' && (t[1] == '0' || t[1] == '1')) {
          it = t[1] == '1';
          anyStyleChange = 1;
        } else if (t[0] == 'b' && isdigit((unsigned char)t[1])) {
          int w = atoi(t + 1);
          bd = w == 1 || w >= 700;
          anyStyleChange = 1;
        } else if ((t[0] == 'c' && (t[1] == '&' || t[1] == 'H')) ||
                   (!strncmp(t, "1c", 2) && (t[2] == '&' || t[2] == 'H'))) {
          col = ass_color(t + (t[0] == '1' ? 2 : 1));
          anyStyleChange = 1;
        } else if (t[0] == 'p' && isdigit((unsigned char)t[1]))
          drawing = atoi(t + 1) > 0;
        else if (t[0] == 'r') {
          it = st->i;
          bd = st->b;
          col = baseCol;
          anyStyleChange = 1;
        }
      }
      i = end + 1;
      continue;
    }
    if (drawing) {
      i++;
      continue;
    } /* vector drawing commands, not text */
    if (ch == '\\' && i + 1 < tl) {
      char nx = text[i + 1];
      if (nx == 'N' || nx == 'n') {
        while (o && plain[o - 1] == ' ')
          o--;
        plain[o++] = '\n';
        i += 2;
        continue;
      }
      if (nx == 'h') {
        plain[o++] = ' ';
        i += 2;
        continue;
      }
    }
    plain[o++] = ch;
    i++;
  }
  plain[o] = 0;
  /* trim */
  char *a = plain;
  while (*a && isspace((unsigned char)*a))
    a++;
  size_t l = strlen(a);
  while (l && isspace((unsigned char)a[l - 1]))
    a[--l] = 0;
  if (!*a) {
    free(plain);
    return 0;
  }
  memset(out, 0, sizeof *out);
  out->s = s;
  out->e = e;
  out->t = strdup(a);
  free(plain);
  out->layer = atoi(f[1]);
  out->italic = (unsigned char)it;
  out->bold = (unsigned char)bd;
  out->color = col;
  out->x = out->y = -1;
  (void)anyStyleChange;
  if (x >= 0 && y >= 0 && h->resX && h->resY) {
    out->x = roundf(x / h->resX * 1000) / 10;
    out->y = roundf(y / h->resY * 1000) / 10;
    out->an = an;
  } else if (an != 2)
    out->an = an;
  return 1;
}
/* S_TEXT/UTF8 (a SubRip body with <i>/<b>/<font color>, sometimes ASS override blocks) -> a line */
static int text_line(const char *payload, double s, double e, Line *out) {
  size_t n = strlen(payload);
  char *body = malloc(n + 1);
  size_t o = 0;
  int an = 0, italicAll = 0;
  uint32_t col = 0;
  const char *am = strstr(payload, "{\\an");
  if (am && isdigit((unsigned char)am[4]))
    an = am[4] - '0';
  {
    const char *t = payload;
    while (isspace((unsigned char)*t))
      t++;
    if (!strncasecmp(t, "<i>", 3)) {
      const char *z = payload + n;
      while (z > payload && isspace((unsigned char)z[-1]))
        z--;
      if (z - payload >= 4 && !strncasecmp(z - 4, "</i>", 4))
        italicAll = 1;
    }
    const char *fc = strcasestr(payload, "<font");
    if (fc && fc - t < 2) {
      const char *c = strcasestr(fc, "color");
      if (c) {
        c = strchr(c, '=');
        if (c) {
          c++;
          while (*c == '"' || *c == '\'' || *c == ' ')
            c++;
          if (*c == '#')
            c++;
          char hex[7];
          int k = 0;
          while (isxdigit((unsigned char)c[k]) && k < 6) {
            hex[k] = c[k];
            k++;
          }
          hex[k] = 0;
          if (k == 6)
            col = 0xff000000u | (uint32_t)strtoul(hex, NULL, 16);
        }
      }
    }
  }
  for (size_t i = 0; i < n;) {
    if (payload[i] == '\r') {
      i++;
      continue;
    }
    if (payload[i] == '{' && payload[i + 1] == '\\') {
      const char *z = strchr(payload + i, '}');
      if (z) {
        i = (size_t)(z - payload) + 1;
        continue;
      }
    }
    if (payload[i] == '<') {
      const char *z = strchr(payload + i, '>');
      if (z) {
        i = (size_t)(z - payload) + 1;
        continue;
      }
    }
    body[o++] = payload[i++];
  }
  body[o] = 0;
  char *a = body;
  while (*a && isspace((unsigned char)*a))
    a++;
  size_t l = strlen(a);
  while (l && isspace((unsigned char)a[l - 1]))
    a[--l] = 0;
  if (!*a) {
    free(body);
    return 0;
  }
  memset(out, 0, sizeof *out);
  out->s = s;
  out->e = e;
  out->t = strdup(a);
  free(body);
  out->x = out->y = -1;
  out->italic = (unsigned char)italicAll;
  out->color = col;
  if (an && an != 2)
    out->an = an;
  return 1;
}

/* ---- blocks ---- */
#define PAYLOAD_MAX (1024 * 1024) /* one subtitle event unpacked: a bigger one is dropped as undecodable */
static unsigned char *decode_payload(const Track *t, cu8 *data, long n, long *outLen) {
  if (n < 0 || n > PAYLOAD_MAX)
    return NULL;
  if (!t->hasComp) {
    unsigned char *c = malloc(n + 1);
    if (!c)
      return NULL;
    memcpy(c, data, n);
    c[n] = 0;
    *outLen = n;
    return c;
  }
  if (t->compAlgo == 3) {
    long m = t->compSetLen + n;
    if (m > PAYLOAD_MAX)
      return NULL;
    unsigned char *c = malloc(m + 1);
    if (!c)
      return NULL;
    if (t->compSetLen)
      memcpy(c, t->compSet, t->compSetLen);
    memcpy(c + t->compSetLen, data, n);
    c[m] = 0;
    *outLen = m;
    return c;
  } /* header stripping */
  if (t->compAlgo == 0) { /* zlib */
    uLongf cap = (uLongf)n * 8 + 1024 < PAYLOAD_MAX ? (uLongf)n * 8 + 1024 : PAYLOAD_MAX;
    for (int tries = 0; tries < 4; tries++) {
      unsigned char *c = malloc(cap + 1);
      if (!c)
        break;
      uLongf got = cap;
      int r = uncompress(c, &got, data, (uLong)n);
      if (r == Z_OK) {
        c[got] = 0;
        *outLen = (long)got;
        return c;
      }
      free(c);
      if (r != Z_BUF_ERROR || cap >= PAYLOAD_MAX)
        break;
      cap = cap * 4 < PAYLOAD_MAX ? cap * 4 : PAYLOAD_MAX;
    }
  }
  return NULL;
}
typedef struct {
  long len, total;
  cu8 *payload;
  long plen;
  long long dur;
  int ts;
} Block;
static int block_dur_cb(void *c_, unsigned id, long d, long long sz, long at) {
  Ctx *c = c_;
  (void)at;
  if (sz < 0)
    return 0;
  long long *v = c->x;
  if (id == ID_BLOCK) {
    v[0] = d;
    v[1] = sz;
  } else if (id == ID_BLOCKDUR)
    v[2] = (long long)read_uint(c->b, d, sz);
  return 0;
}
/* the BlockGroup/SimpleBlock at b[o]: 1 = a block of this track (len < 0: it needs `total` bytes from o), 0 = not one
 */
static int read_block(cu8 *b, long n, long o, int trackNum, Block *out) {
  unsigned id;
  int il = read_id(b, n, o, &id);
  if (!il || (id != ID_BLOCKGROUP && id != ID_SIMPLEBLOCK))
    return 0;
  long long sz;
  int sl = read_size(b, n, o + il, &sz);
  if (!sl || sz <= 0 || sz > 4 * 1024 * 1024)
    return 0;
  long d = o + il + sl, end = d + (long)sz;
  memset(out, 0, sizeof *out);
  if (end > n) {
    out->len = -1;
    out->total = end - o;
    return 1;
  }
  long long v[3] = { -1, 0, -1 };
  if (id == ID_BLOCKGROUP) {
    Ctx c = { b, n, NULL, NULL, v, 0, 0 };
    each(b, n, d, end, block_dur_cb, &c);
  } else {
    v[0] = d;
    v[1] = sz;
  }
  long bl = (long)v[0], blN = (long)v[1];
  if (bl < 0 || blN < 4)
    return 0;
  long long tn;
  int tl = read_size(b, bl + blN < end ? bl + blN : end, bl, &tn); /* (read inside the Block itself) */
  if (!tl || tn != trackNum || blN < tl + 3 || bl + tl + 3 > end)
    return 0; /* the track number (1-8 bytes), the time (2) and the flags (1) must fit in the Block */
  int flags = b[bl + tl + 2];
  out->len = end - o;
  out->dur = v[2];
  if (flags & 0x06) {
    out->payload = NULL;
    return 1;
  } /* laced subtitle blocks: not seen in practice */
  out->ts = (int16_t)((b[bl + tl] << 8) | b[bl + tl + 1]);
  long pe = end > bl + blN ? bl + blN : end;
  out->payload = b + bl + tl + 3;
  out->plen = pe - (bl + tl + 3);
  return 1;
}

/* ---- the session ---- */
static void lock(MkvSession *s) {
  pthread_mutex_lock(&s->mu);
}
static void unlock(MkvSession *s) {
  pthread_mutex_unlock(&s->mu);
}
static void note_first(MkvSession *s, long long total, int status) {
  lock(s);
  if (!s->firstDone) {
    s->firstSt = status;
    if (total > 0 || !s->haveFirst)
      s->firstTotal = total;
    s->haveFirst = 1;
    s->firstDone = status >= 200 && status < 300;
  }
  unlock(s);
}
static double now_pos(MkvSession *s) {
  if (!s->moving)
    return s->pos;
  double el = mono() - s->posAt;
  if (el > 30)
    el = 30;
  return s->pos + el;
} /* the playhead between the player's reports (still while paused or loading) */
static double pic_pos(MkvSession *s) { /* ...for the pictures: those that show now with the subtitle delay */
  return now_pos(s) - s->picDelay;
}
static TState *ts_of(MkvSession *s, int num) {
  for (int i = 0; i < s->nts; i++)
    if (s->ts[i].tr->num == num)
      return &s->ts[i];
  return NULL;
}
static TState *ts_by_n(MkvSession *s, int n) {
  for (int i = 0; i < s->nts; i++)
    if (s->ts[i].tr->n == n)
      return &s->ts[i];
  return NULL;
}
/* lines are kept sorted by start (the player looks them up by time) */
static void raw_fit(TState *t) {
  if (t->rawOn) {
    t->raw = realloc(t->raw, (t->cap ? t->cap : 1) * sizeof *t->raw);
    t->rser = realloc(t->rser, (t->cap ? t->cap : 1) * sizeof *t->rser);
  }
}
static void ts_add(TState *t, Line *ln, int pidx, long long skey, char *raw) {
  if (t->n == t->cap) {
    t->cap = t->cap ? t->cap * 2 : 256;
    t->l = realloc(t->l, t->cap * sizeof *t->l);
    t->pidx = realloc(t->pidx, t->cap * sizeof *t->pidx);
    t->skey = realloc(t->skey, t->cap * sizeof *t->skey);
    raw_fit(t);
  }
  int a = 0, z = t->n;
  while (a < z) {
    int m = (a + z) / 2;
    if (t->l[m].s <= ln->s)
      a = m + 1;
    else
      z = m;
  }
  memmove(t->l + a + 1, t->l + a, (t->n - a) * sizeof *t->l);
  memmove(t->pidx + a + 1, t->pidx + a, (t->n - a) * sizeof *t->pidx);
  memmove(t->skey + a + 1, t->skey + a, (t->n - a) * sizeof *t->skey);
  t->l[a] = *ln;
  t->pidx[a] = pidx;
  t->skey[a] = skey;
  if (t->rawOn) {
    memmove(t->raw + a + 1, t->raw + a, (t->n - a) * sizeof *t->raw);
    memmove(t->rser + a + 1, t->rser + a, (t->n - a) * sizeof *t->rser);
    t->raw[a] = raw;
    t->rser[a] = ++t->nser;
    raw = NULL;
  }
  free(raw);
  t->n++;
}
static int make_line(MkvSession *s, TState *t, const Block *blk, double st, double cueDur, Line *out, char **raw) {
  double scale = s->info.tscale / 1e9;
  long n;
  unsigned char *data = decode_payload(t->tr, blk->payload, blk->plen, &n);
  *raw = NULL;
  if (!data)
    return 0;
  double dur = blk->dur >= 0 ? blk->dur * scale : (cueDur >= 0 ? cueDur : DEFAULT_DUR_S);
  double e = st + (dur > 0 ? dur : 0.5);
  int ok =
      t->tr->kind == 2 ? ass_line((const char *)data, st, e, t->hdr, out) : text_line((const char *)data, st, e, out);
  if (t->rawOn && t->tr->kind == 2) { /* the styled renderer takes the event as it is, signs without text too */
    if (!ok) {
      memset(out, 0, sizeof *out);
      out->s = st;
      out->e = e;
      out->t = strdup("");
      out->x = out->y = -1;
      out->hidden = 1;
      ok = 1;
    }
    *raw = (char *)data;
    data = NULL;
  }
  free(data);
  if (ok) {
    out->s = round(out->s * 1000) / 1000;
    out->e = round(out->e * 1000) / 1000;
  }
  return ok;
}
/* a point read: its line kept (2), or not found in what came back (a short read, a P2P stream piece not there yet):
   read again up to twice later (0) before it counts as empty (3); an empty one is never taken as covered (see
   track_status) */
static void mark_done(MkvSession *s, int i, int got) {
  if (s->status[i] >= 2)
    return;
  if (!got && s->tries && s->tries[i] < 2) {
    s->tries[i]++;
    s->status[i] = 0;
    return;
  }
  s->status[i] = got ? 2 : 3;
  TState *t = ts_of(s, s->all[i].num);
  if (t)
    t->done++;
}
static void add_line(MkvSession *s, int i, const Block *blk) {
  Point *p = &s->all[i];
  TState *t = ts_of(s, p->num);
  Line ln;
  char *raw = NULL;
  int ok = t && blk->payload && make_line(s, t, blk, p->t, p->d, &ln, &raw);
  mark_done(s, i, ok);
  if (ok)
    ts_add(t, &ln, i, 0, raw);
  else
    free(raw);
}
/* drops lines far from the playhead: their index points become pending again, scan keys are forgotten */
static int seen_has(MkvSession *s, long long k) {
  for (int i = 0; i < s->nseen; i++)
    if (s->seen[i] == k)
      return 1;
  return 0;
}
static void seen_add(MkvSession *s, long long k) {
  if (s->nseen == s->capseen) {
    long long *g = realloc(s->seen, (s->capseen ? s->capseen * 2 : 1024) * sizeof *s->seen);
    if (!g)
      return; /* (no memory: the line is not remembered, so a later read may add it again) */
    s->seen = g;
    s->capseen = s->capseen ? s->capseen * 2 : 1024;
  }
  s->seen[s->nseen++] = k;
}
static void pic_prune(MkvSession *s);
static void prune(MkvSession *s) {
  s->prunedAt = mono();
  pic_prune(s);
  double now = now_pos(s);
  s->nseen = 0;
  for (int k = 0; k < s->nts; k++) {
    TState *t = &s->ts[k];
    int sel = t->tr->num == s->sel;
    double lo, hi;
    if (sel) {
      if (t->n <= SEL_MAX) {
        for (int a = 0; a < t->n; a++)
          if (t->skey[a])
            seen_add(s, t->skey[a]);
        continue;
      }
      lo = now - SEL_BEHIND_S;
      hi = now + SEL_AHEAD_S;
    } else {
      lo = now - KEEP_BEHIND_S;
      hi = now + KEEP_AHEAD_S;
    }
    int w = 0, dropped = 0;
    for (int a = 0; a < t->n; a++) {
      Line *c = &t->l[a];
      if (c->e >= lo && c->s <= hi) {
        t->l[w] = *c;
        t->pidx[w] = t->pidx[a];
        t->skey[w] = t->skey[a];
        if (t->rawOn) {
          t->raw[w] = t->raw[a];
          t->rser[w] = t->rser[a];
        }
        if (t->skey[w])
          seen_add(s, t->skey[w]);
        w++;
        continue;
      }
      dropped++;
      free(c->t);
      if (t->rawOn)
        free(t->raw[a]);
      int i = t->pidx[a];
      if (i >= 0 && s->status[i] == 2) {
        s->status[i] = 0;
        t->done--;
      }
    }
    t->n = w;
    if (dropped && t->state == 2)
      t->state = 1;
  }
  if (s->hasScan || s->nscanned) { /* Clusters whose lines went must be read again when the playhead returns */
    double klo = now - KEEP_BEHIND_S, khi = now + KEEP_AHEAD_S;
    int w = 0;
    if (s->nscanned <= SCANNED_MAX)
      for (int i = 0; i < s->nscanned; i++)
        if (s->scanned[i].t >= klo && s->scanned[i].t <= khi)
          s->scanned[w++] = s->scanned[i];
    s->nscanned = w;
  }
}
/* the next pending point: the window around the playhead for every text track; then (not on P2P streams) the rest of
 * the chosen one, ahead first */
static int pick(MkvSession *s, int *urgent) {
  double now = now_pos(s), lo = now - BEHIND_S, hi = now + (s->p2p ? P2P_AHEAD_S : AHEAD_S);
  if (s->p2p && s->buffered >= 0)
    hi = now + fmin(P2P_AHEAD_S, s->buffered + P2P_MIN_AHEAD_S); /* a piece not downloaded yet blocks the read (and
                                                                    pulls the engine away from the playhead) */
  int a = 0, z = s->nall;
  while (a < z) {
    int m = (a + z) >> 1;
    if (s->all[m].t < lo)
      a = m + 1;
    else
      z = m;
  }
  int i;
  for (i = a; i < s->nall && s->all[i].t <= hi; i++)
    if (!s->status[i]) {
      *urgent = 1;
      return i;
    }
  *urgent = 0;
  if (s->p2p || s->sel < 0)
    return -1;
  TState *sel = ts_of(s, s->sel);
  if (!sel || sel->total > FULL_TRACK_MAX)
    return -1;
  for (; i < s->nall; i++)
    if (!s->status[i] && s->all[i].num == s->sel)
      return i;
  for (i = a - 1; i >= 0; i--)
    if (!s->status[i] && s->all[i].num == s->sel)
      return i;
  return -1;
}
/* points sharing the Range of point i: the same Cluster, any track, within MERGE_BYTES */
static int group(MkvSession *s, int i, int *g) {
  int n = 0;
  g[n++] = i;
  Point *p0 = &s->all[i];
  for (int dir = -1; dir <= 1; dir += 2)
    for (int j = i + dir; j >= 0 && j < s->nall && n < 96; j += dir) {
      Point *p = &s->all[j];
      if (fabs(p->t - p0->t) > 30)
        break;
      if (s->status[j] || p->cl != p0->cl)
        continue;
      if (p0->rel < 0 || p->rel < 0) {
        if (p0->rel < 0 && p->rel < 0)
          g[n++] = j;
        continue;
      }
      if (labs(p->rel - p0->rel) <= MERGE_BYTES)
        g[n++] = j;
    }
  return n;
}
static double rate_wait(double *sent, int *n, int lim) {
  double now = mono();
  int w = 0;
  for (int i = 0; i < *n; i++)
    if (now - sent[i] <= 1.0)
      sent[w++] = sent[i];
  *n = w;
  return *n < lim ? 0 : 1.0 - (now - sent[0]) + 0.005;
}
static void sent_push(double *sent, int *n) {
  if (*n < 16)
    sent[(*n)++] = mono();
}
/* the block of a point begins at buf[base + h - 5] for the file's Cluster header length h (5..12): the learned length
 * first */
static int find_block(MkvSession *s, cu8 *b, long n, long base, int num, long *offOut, Block *blk) {
  int order[9], no = 0;
  if (s->hdrLenBest)
    order[no++] = s->hdrLenBest;
  for (int h = 5; h <= 12; h++)
    if (h != s->hdrLenBest)
      order[no++] = h;
  for (int k = 0; k < no; k++) {
    int h = order[k];
    long off = base + (h - 5);
    if (off < 0)
      continue;
    if (read_block(b, n, off, num, blk)) {
      s->hdrLen[h]++;
      if (!s->hdrLenBest || s->hdrLen[h] > s->hdrLen[s->hdrLenBest])
        s->hdrLenBest = h;
      *offOut = off;
      return 1;
    }
  }
  return 0;
}
/* no CueRelativePosition: read the Cluster (bounded) and take the text blocks matching the points */
typedef struct {
  MkvSession *s;
  int *g, ng;
  cu8 *b;
  long n;
  long long clTs;
} ClCtx;
static int each_cluster(void *c_, unsigned id, long d, long long sz, long at) {
  ClCtx *c = c_;
  MkvSession *s = c->s;
  if (sz < 0)
    return 1;
  if (id == ID_TIMESTAMP) {
    c->clTs = (long long)read_uint(c->b, d, sz);
    return 0;
  }
  if (id != ID_BLOCKGROUP && id != ID_SIMPLEBLOCK)
    return 0;
  double scale = s->info.tscale / 1e9;
  for (int j = 0; j < c->ng; j++) {
    int i = c->g[j];
    if (s->status[i] != 1)
      continue;
    Block b;
    if (!read_block(c->b, c->n, at, s->all[i].num, &b) || !b.payload)
      continue;
    if (fabs((c->clTs + b.ts) * scale - s->all[i].t) < 0.002) {
      lock(s);
      add_line(s, i, &b);
      unlock(s);
      break;
    }
  }
  return 0;
}
static int fetch_cluster(MkvSession *s, int *g, int ng) {
  long long cl = s->all[g[0]].cl;
  unsigned char *h;
  long hn;
  int e = subtitle_range(s, cl, 16, &h, &hn);
  if (e)
    return e;
  unsigned id;
  long long sz;
  int il = read_id(h, hn, 0, &id), sl = il ? read_size(h, hn, il, &sz) : 0;
  free(h);
  if (!il || id != ID_CLUSTER || !sl || sz < 0 || sz > 16 * 1024 * 1024) {
    lock(s);
    for (int k = 0; k < ng; k++)
      mark_done(s, g[k], 0);
    unlock(s);
    return NR_OK;
  }
  long d = il + sl;
  unsigned char *b;
  long n;
  e = subtitle_range(s, cl, d + (long)sz, &b, &n);
  if (e)
    return e;
  /* (n < d + sz here only where the file ends inside this Cluster: read_bytes fails any other short read. Its lines are
   * read as far as it goes, as before) */
  ClCtx c = { s, g, ng, b, n, 0 };
  each(b, n, d, n, each_cluster, &c);
  free(b);
  lock(s);
  for (int j = 0; j < ng; j++)
    if (s->status[g[j]] == 1)
      mark_done(s, g[j], 0);
  unlock(s);
  return NR_OK;
}
static int fetch_group(MkvSession *s, int *g, int ng) {
  Point *p0 = &s->all[g[0]];
  if (p0->rel < 0)
    return fetch_cluster(s, g, ng);
  long lo = p0->rel, hi = p0->rel;
  for (int k = 1; k < ng; k++) {
    if (s->all[g[k]].rel < lo)
      lo = s->all[g[k]].rel;
    if (s->all[g[k]].rel > hi)
      hi = s->all[g[k]].rel;
  }
  /* CueRelativePosition counts from the Cluster's data start (ID 4 + size 1-8): read from 7 bytes early and find the
   * header length */
  long long start = p0->cl + 5 + lo;
  long slack = 7;
  unsigned char *b;
  long n;
  int e = subtitle_range(s, start, (hi - lo) + slack + BLOCK_BYTES, &b, &n);
  if (e)
    return e; /* a CDN that ends early would lose these lines for good */
  struct {
    int i;
    long long abs;
    long total;
  } pend[96];
  int np = 0;
  lock(s);
  for (int k = 0; k < ng; k++) {
    int i = g[k];
    long off;
    Block blk;
    if (!find_block(s, b, n, s->all[i].rel - lo, s->all[i].num, &off, &blk)) {
      mark_done(s, i, 0);
      continue;
    }
    if (blk.len < 0) {
      pend[np].i = i;
      pend[np].abs = start + off;
      pend[np].total = blk.total;
      np++;
      continue;
    }
    add_line(s, i, &blk);
  }
  unlock(s);
  free(b);
  for (int j = 0; j < np && !s->dead;
       j++) { /* a long event (karaoke, vector sign) that didn't fit: one more read each */
    unsigned char *b2;
    long n2;
    Block blk;
    int ok = 0;
    int readErr = subtitle_range(s, pend[j].abs, pend[j].total, &b2, &n2);
    if (readErr)
      return readErr; /* keep unread events pending for the session retry */
    if (read_block(b2, n2, 0, s->all[pend[j].i].num, &blk) && blk.len > 0) {
      lock(s);
      add_line(s, pend[j].i, &blk);
      unlock(s);
      ok = 1;
    }
    free(b2);
    if (!ok) {
      lock(s);
      mark_done(s, pend[j].i, 0);
      unlock(s);
    }
  }
  return NR_OK;
}
static void check_complete(MkvSession *s) {
  for (int k = 0; k < s->nts; k++) {
    TState *t = &s->ts[k];
    if (t->state == 1 && t->total && t->done >= t->total)
      t->state = 2;
  }
}

/* ---- a disc's pictures (core/picsub.h) ----
   One small read a block, from its place in the index (mkvmerge and FFmpeg index every block of a subtitle track). A
   track without such places is found by reading the file near the playhead, as the text tracks are (scan_read), only
   while it is the chosen one: that takes about as much from the network as the film itself */
static int cmp_pic(const void *a, const void *b) {
  const Point *x = a, *y = b;
  return x->num != y->num ? (x->num < y->num ? -1 : 1) : cmp_pt(a, b);
}
static void pic_drop(MkvSession *s, PicBlock *b) {
  s->picBytes -= b->n;
  free(b->b);
  *b = (PicBlock){ 0 };
}
/* room for one more place (and block, for a chosen track without index); 0: no memory */
static int pic_room(MkvSession *s) {
  if (s->npic < s->picCap)
    return 1;
  int cap = s->npic + 256;
  Point *p = cap < 900000 ? realloc(s->pic, (size_t)cap * sizeof *p) : NULL;
  if (!p)
    return 0;
  s->pic = p;
  if (s->pb) {
    PicBlock *b = realloc(s->pb, (size_t)cap * sizeof *b);
    if (!b)
      return 0;
    s->pb = b;
  }
  s->picCap = cap;
  return 1;
}
static void pass_chosen(MkvSession *s);
static void pass_indexed(MkvSession *s);
static double pass_time(const MkvSession *s, long long ticks);
/* num: the track, 0 none (under mu) */
static void pic_choose(MkvSession *s, int num) {
  if (num == s->picSel)
    return;
  for (int i = 0; i < s->picN; i++)
    free(s->pb[i].b);
  free(s->pb);
  s->pb = NULL;
  s->picBytes = 0;
  s->picGen++;
  s->picSel = s->picN = s->picAt = s->picGot = s->picBad = 0;
  s->picFrom = s->picTo = -1;
  s->picRead = 4 * PIC_READ_MIN;
  int n = 0, scan = 0;
  for (int k = 0; k < s->info.ntr; k++)
    scan |= num && s->info.tr[k].num == num && s->info.tr[k].unindexed;
  if (scan && !pic_room(s))
    return;
  for (int i = 0; i < s->npic && num; i++) {
    if (s->pic[i].num < num)
      s->picAt = i + 1;
    if (s->pic[i].num == num && !n++)
      s->picAt = i;
  }
  s->pb = n || scan ? calloc((size_t)(scan ? s->picCap : n), sizeof *s->pb) : NULL;
  if (!s->pb)
    return;
  s->picSel = num;
  s->picN = n;
  if (scan) { /* the Clusters read for other tracks have not been looked through for this one */
    s->nscanned = 0;
    s->cur.on = 0;
    s->scanEnd = 0;
    pass_chosen(s);
  }
}
/* the chosen track is one the file's index does not name (under mu) */
static int pic_scans(const MkvSession *s) {
  for (int k = 0; k < s->info.ntr && s->picSel; k++)
    if (s->info.tr[k].num == s->picSel)
      return s->info.tr[k].unindexed;
  return 0;
}
/* how much of the film the player keeps while its pictures are read: PIC_SCAN_MIN_BUFFER_S, or three of the reads if
   that is less. An LG C5 holds some 30 MB, so 7 s of a film at 34 Mbit/s but only 3.4 s of one at 64 (under mu) */
static double pic_min_buffer(const MkvSession *s) {
  double rate = s->info.size > 0 && s->info.duration > 0 ? (double)s->info.size / s->info.duration : 0;
  return rate > 0 ? fmin(PIC_SCAN_MIN_BUFFER_S, 3.0 * SCAN_CHUNK_PICTURES / rate) : PIC_SCAN_MIN_BUFFER_S;
}
/* a block of the chosen track is here (under mu). dur: how long the file says it shows, seconds, -1 it does not: for a
   DVD's picture, whose own end may be missing or far too late */
static void pic_here(MkvSession *s, const Track *t, PicBlock *o, unsigned char *b, long n, double dur) {
  int objects, kind = picsub_kind(t->codec), alone;
  double hold;
  alone = picsub_peek(kind, t->priv, t->privLen, b, n, &objects, &hold);
  if (kind == PICSUB_VOB && dur > 0 && (hold <= 0 || dur < hold))
    hold = dur;
  *o = (PicBlock){ .b = b, .n = n, .state = PIC_HERE, .alone = (signed char)alone, .hold = (float)hold };
  o->objects = (unsigned char)(objects > 255 ? 255 : objects);
  s->picBytes += n;
  s->picGot++;
}
/* its block at st, found at that place while the file is read: kept with its place, so that one let go is read again by
   it, as one from the index is. b: the block's sets, taken over */
static void pic_found(MkvSession *s, const Track *t, double st, double dur, long long cl, long rel, unsigned char *b,
                      long n) {
  int a = s->picAt, end = a + s->picN, num = t->num;
  if (num != s->picSel) {
    free(b);
    return;
  }
  while (a < end && (s->pic[a].t < st || (s->pic[a].t == st && (s->pic[a].cl != cl || s->pic[a].rel != rel))))
    a++;
  if (a == end || s->pic[a].t != st) {
    if (!pic_room(s)) {
      free(b);
      return;
    }
    if (a < end)
      s->picEpoch++;
    int i = a - s->picAt;
    memmove(s->pic + a + 1, s->pic + a, (size_t)(s->npic - a) * sizeof *s->pic);
    memmove(s->pb + i + 1, s->pb + i, (size_t)(s->picN - i) * sizeof *s->pb);
    s->pic[a] = (Point){ .t = st, .cl = cl, .rel = rel, .num = num };
    s->pb[i] = (PicBlock){ 0 };
    s->npic++;
    s->picN++;
  }
  PicBlock *o = &s->pb[a - s->picAt];
  if (o->state == PIC_HERE || s->picBytes >= PIC_KEEP) {
    free(b);
    return;
  }
  pic_here(s, t, o, b, n, dur);
}
/* the numbers others know the blocks by: new ones after a renumbering, so that none is taken for another */
static int pic_no(const MkvSession *s) {
  return (int)(s->picEpoch % 2000) * 1000000;
}
static Track *pic_track(MkvSession *s, int n) { /* the file's subtitle track n when it is one of pictures */
  for (int k = 0; k < s->info.ntr; k++)
    if (s->info.tr[k].type == 17 && s->info.tr[k].n == n)
      return s->info.tr[k].kind == 3 ? &s->info.tr[k] : NULL;
  return NULL;
}
/* the index is read: the pictures' places go to a list of their own (under mu) */
static void pic_points(MkvSession *s) {
  Info *f = &s->info;
  unsigned char pics[256] = { 0 }; /* by track number (load_cues keeps none above 255) */
  int left = 0, n = 0;
  for (int k = 0; k < f->ntr; k++)
    if (f->tr[k].type == 17 && f->tr[k].kind == 3 && f->tr[k].num > 0 && f->tr[k].num < 256)
      pics[f->tr[k].num] = 1;
  for (int i = 0; i < f->npts; i++)
    n += pics[f->pts[i].num];
  s->pic = n ? malloc((size_t)n * sizeof *s->pic) : NULL;
  for (int i = 0; i < f->npts; i++) {
    const Point p = f->pts[i];
    if (!pics[p.num])
      f->pts[left++] = p;
    else if (s->pic && p.rel >= 0 && p.rel < 1 << 30 && p.cl < LLONG_MAX / 2)
      s->pic[s->npic++] = p;
  }
  f->npts = left;
  s->picCap = s->npic;
  if (s->npic)
    qsort(s->pic, (size_t)s->npic, sizeof *s->pic, cmp_pic);
  for (int k = 0; k < f->ntr; k++) {
    Track *t = &f->tr[k];
    if (t->kind != 3)
      continue;
    int has = 0;
    for (int i = 0; i < s->npic && !has; i++)
      has = s->pic[i].num == t->num;
    t->unindexed = !has;
  }
  pass_indexed(s);
  for (int k = 0; k < f->ntr; k++)
    if (f->tr[k].kind == 3 && f->tr[k].n == s->wantN)
      pic_choose(s, f->tr[k].num);
}
/* the last block of the chosen track at or before t, -1 none */
static int pic_index(const MkvSession *s, double t) {
  int a = 0, z = s->picN;
  while (a < z) {
    int m = (a + z) / 2;
    if (s->pic[s->picAt + m].t <= t)
      a = m + 1;
    else
      z = m;
  }
  return a - 1;
}
/* where the decoder begins to show block i (without an index: no further back than the film is read without a gap).
   *miss: the nearest one on the way there that is not read yet, -1 none */
static int pic_from(const MkvSession *s, int i, int *miss) {
  *miss = -1;
  for (int j = i;; j--) {
    const PicBlock *b = &s->pb[j];
    if (b->state < PIC_HERE)
      *miss = j;
    if (b->state < PIC_HERE || (b->state == PIC_HERE && (b->alone == 1 || (!b->alone && !b->objects && j == i))) ||
        !j || i - j >= PIC_CHAIN || (s->pic[s->picAt + j].t >= s->picFrom && s->pic[s->picAt + j - 1].t < s->picFrom))
      return j;
  }
}
/* lets go of the blocks far from the playhead (under mu) */
static void pic_prune(MkvSession *s) {
  if (!s->picN)
    return;
  double now = pic_pos(s);
  int a = pic_index(s, now), miss, keep = a < 0 ? 0 : pic_from(s, a, &miss);
  for (int i = 0; i < s->picN; i++) {
    double t = s->pic[s->picAt + i].t;
    if (s->pb[i].state == PIC_HERE && ((i < keep && t < now - PIC_BEHIND_S) || t > now + PIC_AHEAD_S + 30))
      pic_drop(s, &s->pb[i]);
  }
}
/* the next block to read (under mu): what shows now, then what comes; -1 none */
static int pic_pick(MkvSession *s, int *urgent) {
  if (!s->picN)
    return -1;
  double now = pic_pos(s), hi = now + PIC_AHEAD_S;
  if (s->p2p && s->buffered >= 0)
    hi = now + fmin(PIC_AHEAD_S, s->buffered + P2P_MIN_AHEAD_S); /* (as pick) */
  if (pic_scans(s) && !s->scanEnd) { /* (no index: what is known of another part of the film does not show here) */
    if (now < s->picFrom || now > s->picTo)
      return -1;
    hi = fmin(hi, s->picTo);
  }
  int a = pic_index(s, now), miss = -1;
  *urgent = 1;
  if (a >= 0)
    pic_from(s, a, &miss);
  for (int i = a + 1; miss < 0 && i < s->picN && s->pic[s->picAt + i].t <= hi; i++) {
    *urgent = s->pic[s->picAt + i].t < now + 10;
    pic_from(s, i, &miss);
  }
  if (miss < 0 || s->picBytes < PIC_KEEP)
    return miss;
  pic_prune(s);
  if (s->picBytes < PIC_KEEP)
    return miss;
  if (*urgent) /* (sets as large as no disc has them: what shows here is given up, not waited for) */
    s->pb[miss].state = PIC_LOST;
  return -1;
}
static int pic_fetch(MkvSession *s, int i) {
  lock(s);
  if (i >= s->picN || s->pb[i].state >= PIC_HERE) { /* (it passed since it was picked) */
    unlock(s);
    return NR_OK;
  }
  unsigned gen = s->picGen;
  Point p = s->pic[s->picAt + i];
  const PicBlock *was = i ? &s->pb[i - 1] : NULL;
  const Track *t = NULL;
  for (int k = 0; k < s->info.ntr && !t; k++)
    if (s->info.tr[k].kind == 3 && s->info.tr[k].num == p.num)
      t = &s->info.tr[k];
  int clears = was && was->state == PIC_HERE && was->objects && t && picsub_kind(t->codec) != PICSUB_VOB;
  long first = clears ? PIC_CLEAR_BYTES : s->picRead; /* (a DVD's pictures end by themselves) */
  s->pb[i].state = PIC_READING;
  unlock(s);
  unsigned char *b, *set = NULL;
  long n, len = 0, off, size = 0;
  double dur = -1;
  Block k;
  long long start = p.cl + 5 + p.rel; /* (as fetch_group: the Cluster's header may be 5 to 12 bytes long) */
  int e = subtitle_range(s, start, first, &b, &n);
  if (!e && t && find_block(s, b, n, 0, p.num, &off, &k)) {
    if (k.len < 0 && k.total <= PAYLOAD_MAX) {
      long total = k.total;
      free(b);
      k.len = 0;
      e = subtitle_range(s, start + off, total, &b, &n); /* (its beginning is at hand: only the rest is asked for) */
      if (!e && !read_block(b, n, 0, p.num, &k))
        k.len = 0;
    }
    if (!e && k.len > 0 && k.payload) {
      size = k.len;
      dur = k.dur >= 0 ? pass_time(s, k.dur) : -1;
      set = decode_payload(t, k.payload, k.plen, &len);
    }
  }
  free(b);
  lock(s);
  /* (others may have passed meanwhile and stand before it now, or this very one) */
  for (i = 0; gen == s->picGen && i < s->picN; i++)
    if (s->pic[s->picAt + i].cl == p.cl && s->pic[s->picAt + i].rel == p.rel && s->pic[s->picAt + i].t == p.t)
      break;
  if (gen == s->picGen && i < s->picN && s->pb[i].state < PIC_HERE) {
    PicBlock *o = &s->pb[i];
    o->state = PIC_WANTED;
    if (set) {
      pic_here(s, t, o, set, len, dur);
      set = NULL;
      if (o->objects) { /* about what a picture of this track takes */
        s->picRead = (int)((s->picRead * 3L + size + size / 4) / 4);
        s->picRead = s->picRead < PIC_READ_MIN ? PIC_READ_MIN : s->picRead > PIC_READ_MAX ? PIC_READ_MAX : s->picRead;
      }
    } else if (!e && ++o->tries > 2) {
      o->state = PIC_LOST;
      s->picBad++;
    }
  }
  unlock(s);
  free(set);
  return e;
}
/* the file has been read for the track's blocks up to t (one with an index: they are known) */
static int pic_covers(const MkvSession *s, const Track *tr, double t) {
  return !tr->unindexed || (s->picFrom >= 0 && t >= s->picFrom && (s->scanEnd || t < s->picTo));
}
int mkv_picture_at(MkvSession *s, int n, double t, MkvPictureAt *out) {
  *out = (MkvPictureAt){ -1, -1, -1, 0, 1e12 };
  if (!s)
    return -1;
  lock(s);
  const Track *tr = pic_track(s, n);
  int r = -1;
  if (tr && s->pb && tr->num == s->picSel && s->state == MKV_HARVESTING) {
    int i = pic_index(s, t), miss = -1;
    out->e = i + 1 < s->picN ? s->pic[s->picAt + i + 1].t : 1e12;
    if (tr->unindexed && i >= 0 && s->pic[s->picAt + i].t < s->picFrom)
      i = -1; /* (known from another place in the film: what came after it is not) */
    out->i = i;
    if (i >= 0) {
      out->from = pic_from(s, i, &miss) + pic_no(s);
      out->s = s->pic[s->picAt + i].t;
      out->i += pic_no(s);
      if (s->pb[i].state == PIC_HERE && s->pb[i].hold > 0)
        out->shows = out->s + s->pb[i].hold;
    }
    r = miss < 0 && pic_covers(s, tr, t);
  }
  unlock(s);
  return r;
}
int mkv_picture_kind(MkvSession *s, int n, unsigned char **priv, long *len) {
  cu8 *b = NULL;
  *priv = NULL;
  *len = 0;
  lock(s);
  const Track *t = pic_track(s, n);
  int kind = t ? picsub_kind(t->codec) : PICSUB_NONE;
  if (t) {
    b = t->priv;
    *len = t->privLen;
  }
  if (b && (*priv = malloc((size_t)*len + 1)))
    memcpy(*priv, b, (size_t)*len);
  else
    *len = 0;
  unlock(s);
  return kind;
}
unsigned char *mkv_picture_block(MkvSession *s, int n, int i, long *len) {
  unsigned char *c = NULL;
  lock(s);
  const Track *tr = pic_track(s, n);
  i -= pic_no(s);
  if (tr && tr->num == s->picSel && i >= 0 && i < s->picN && s->pb[i].state == PIC_HERE) {
    *len = s->pb[i].n;
    c = malloc((size_t)*len + 1);
    if (c)
      memcpy(c, s->pb[i].b, (size_t)*len);
  }
  unlock(s);
  return c;
}
/* mkv_track_status for the chosen track of pictures (under mu): ready once what shows now and in the next 2 s is read
 */
static int pic_status(MkvSession *s, const Track *t) {
  if (t->num != s->picSel)
    return -1;
  if (s->picBad > 4 && !s->picGot)
    return -1; /* (none of its blocks is where the index says) */
  double now = pic_pos(s);
  int a = pic_index(s, now), miss = -1;
  if (a >= 0)
    pic_from(s, a, &miss);
  for (int i = a + 1; miss < 0 && i < s->picN && s->pic[s->picAt + i].t <= now + 2; i++)
    pic_from(s, i, &miss);
  return miss < 0 && pic_covers(s, t, now) && pic_covers(s, t, now + 2);
}

/* ---- scan mode (no index for a text track, or none at all) ---- */
static int find_cluster_in(cu8 *b,
                           long n) { /* a plausible Cluster start: ID, a size, then a Timestamp (or CRC-32) child */
  for (long i = 0; i + 12 < n; i++) {
    if (b[i] != 0x1F || b[i + 1] != 0x43 || b[i + 2] != 0xB6 || b[i + 3] != 0x75)
      continue;
    long long sz;
    int sl = read_size(b, n, i + 4, &sz);
    if (!sl)
      continue;
    unsigned id;
    if (read_id(b, n, i + 4 + sl, &id) && (id == ID_TIMESTAMP || id == 0xBF))
      return (int)i;
  }
  return -1;
}
static int scanned_has(MkvSession *s, long long cl) {
  for (int i = 0; i < s->nscanned; i++)
    if (s->scanned[i].cl == cl)
      return 1;
  return 0;
}
static void scanned_add(MkvSession *s, long long cl, long long end, double t) {
  if (scanned_has(s, cl))
    return;
  if (s->nscanned == s->capscanned) {
    void *g = realloc(s->scanned, (s->capscanned ? s->capscanned * 2 : 512) * sizeof *s->scanned);
    if (!g)
      return; /* (no memory: the Cluster is not remembered, so it may be read again) */
    s->scanned = g;
    s->capscanned = s->capscanned ? s->capscanned * 2 : 512;
  }
  s->scanned[s->nscanned].cl = cl;
  s->scanned[s->nscanned].end = end;
  s->scanned[s->nscanned].t = t;
  s->nscanned++;
}
static int block_track(cu8 *b, long n, long o, unsigned id, int il, int sl) {
  long d = o + il + sl;
  if (id == ID_BLOCKGROUP) {
    unsigned c;
    int cl = read_id(b, n, d, &c);
    long long cs;
    int csl = cl ? read_size(b, n, d + cl, &cs) : 0;
    if (!cl || c != ID_BLOCK || !csl)
      return -1;
    d += cl + csl;
  }
  long long tv;
  int tl = read_size(b, n, d, &tv);
  return tl ? (int)tv : -1;
}
static int scan_locate(MkvSession *s, double target, double back) { /* back: the most it may lie before target */
  Info *i = &s->info;
  if (i->ncls) {
    int a = 0, z = i->ncls;
    while (a < z) {
      int m = (a + z) >> 1;
      if (i->cls[m].t <= target)
        a = m + 1;
      else
        z = m;
    }
    ClusterT *c = &i->cls[a > 0 ? a - 1 : 0];
    s->cur.on = 1;
    s->cur.pos = c->cl;
    s->cur.inCl = 0;
    s->cur.ts = c->t;
    return NR_OK;
  }
  long long segEnd = i->segEnd > 0 ? i->segEnd : i->size, first = i->firstCluster;
  if (first < 0) { /* the head was all attachments (fonts): walk the top-level elements to the first Cluster */
    long long o = i->segStart;
    for (int steps = 0; steps < 32 && !s->dead; steps++) {
      unsigned char *b;
      long n;
      int e = range_once(s, o, 16, &b, &n);
      if (e)
        return e;
      unsigned id;
      long long sz;
      int il = read_id(b, n, 0, &id), sl = il ? read_size(b, n, il, &sz) : 0;
      free(b);
      if (!il || !sl || sz < 0)
        return NR_NET;
      if (id == ID_CLUSTER) {
        first = i->firstCluster = o;
        break;
      }
      o += il + sl + sz;
    }
    if (first < 0)
      return NR_NET;
  }
  if (!(i->duration > 0) || !(segEnd > first) || target < 30) {
    s->cur.on = 1;
    s->cur.pos = first;
    s->cur.inCl = 0;
    s->cur.ts = -1;
    return NR_OK;
  }
  double rate = (double)(segEnd - first) / i->duration;
  long long byte = first + (long long)((target - 10) * rate);
  for (int tries = 0; tries < 6 && !s->dead; tries++) { /* jump by bitrate, then find the next Cluster in the bytes */
    if (byte < first)
      byte = first;
    if (byte > segEnd - 1024)
      byte = segEnd - 1024;
    unsigned char *b;
    long n;
    int e = range_once(s, byte, 256 * 1024, &b, &n);
    if (e)
      return e;
    int hit = find_cluster_in(b, n);
    if (hit < 0) {
      byte += n - 16;
      free(b);
      continue;
    }
    long long sz;
    int sl = read_size(b, n, hit + 4, &sz);
    double ts = -1;
    long o = hit + 4 + sl;
    unsigned id;
    int il = read_id(b, n, o, &id);
    long long csz;
    int csl = il ? read_size(b, n, o + il, &csz) : 0;
    if (il && csl && id == ID_TIMESTAMP && csz > 0 && o + il + csl + csz <= n)
      ts = read_uint(b, o + il + csl, csz) * i->tscale / 1e9;
    free(b);
    long long pos = byte + hit;
    if (ts < 0 || tries >= 4) {
      s->cur.on = 1;
      s->cur.pos = pos;
      s->cur.inCl = 0;
      s->cur.ts = -1;
      return NR_OK;
    }
    if (ts > target + 1) {
      byte = pos - (long long)((ts - target) * rate) - 512 * 1024;
      continue;
    }
    if (ts < target - back) {
      byte = pos + (long long)((target - ts) * rate) - 256 * 1024;
      continue;
    }
    s->cur.on = 1;
    s->cur.pos = pos;
    s->cur.inCl = 0;
    s->cur.ts = ts;
    return NR_OK;
  }
  s->cur.on = 1;
  s->cur.pos = first;
  s->cur.inCl = 0;
  s->cur.ts = -1;
  return NR_OK;
}
static void pic_scanned(MkvSession *s, double t) { /* the chosen track without index: every block before t is found */
  lock(s);
  if (t > s->picTo)
    s->picTo = t;
  unlock(s);
}
/* one chunk from the cursor: the blocks of the scanned tracks, through as many Clusters as it holds */
static int scan_read(MkvSession *s, double hi, long chunk) {
  Info *i = &s->info;
  double scale = i->tscale / 1e9;
  for (int k = 0; !s->cur.inCl && k < s->nscanned; k++) /* Clusters read before: passed without reading them again */
    if (s->scanned[k].cl == s->cur.pos) {
      s->cur.pos = s->scanned[k].end;
      s->cur.ts = s->scanned[k].t;
      s->cur.need = 0;
      pic_scanned(s, s->cur.ts);
      if (s->cur.ts > hi)
        return NR_OK;
      k = -1;
    }
  long long start = s->cur.pos;
  long len = s->cur.need ? (long)s->cur.need : chunk;
  s->cur.need = 0;
  if (i->size > 0 && len > i->size - start)
    len = start < i->size ? (long)(i->size - start) : 0; /* (a cursor past the end, from a size the file declared: no
                                                            gigabytes between them to narrow into a 32-bit long) */
  if (len <= 0) { /* the end of the file */
    lock(s);
    s->cur.on = 0;
    s->scanEnd = 1;
    unlock(s);
    return NR_OK;
  }
  unsigned char *b;
  long n;
  int e = range_once(s, start, len, &b, &n);
  if (e)
    return e;
  long o = 0;
  while (o < n) {
    long long abs = start + o;
    if (s->cur.inCl && abs >= s->cur.end) {
      lock(s);
      if (s->cur.gen == s->picGen) /* (else its first part was not looked through for the track chosen since) */
        scanned_add(s, s->cur.clStart, s->cur.end, s->cur.ts);
      unlock(s);
      s->cur.inCl = 0;
      s->cur.ts = -1;
      continue;
    }
    unsigned id;
    long long sz;
    int il = read_id(b, n, o, &id), sl = il ? read_size(b, n, o + il, &sz) : 0;
    if (!il || !sl)
      break; /* a header cut by the chunk: the next read starts here */
    long hdr = il + sl;
    long long total = hdr + sz;
    long d = o + hdr;
    if (!s->cur.inCl) {
      if (id == ID_CLUSTER && sz >= 0) {
        if (scanned_has(s, abs))
          goto step; /* read before: skip it */
        s->cur.inCl = 1;
        lock(s);
        s->cur.gen = s->picGen;
        unlock(s);
        s->cur.clStart = abs;
        s->cur.hdr = hdr;
        s->cur.end = abs + total;
        s->cur.raw = -1;
        s->cur.ts = -1;
        o = d;
        continue;
      }
      if (sz < 0 || id == ID_EBML || id == ID_SEGMENT) {
        s->cur.on = 0;
        free(b);
        return NR_OK;
      } /* lost: locate again */
      goto step; /* Cues, Tags, Void... between Clusters */
    }
    if (sz < 0) {
      s->cur.on = 0;
      free(b);
      return NR_OK;
    }
    if (id == ID_TIMESTAMP) {
      if (d + sz > n)
        break;
      s->cur.raw = (long long)read_uint(b, d, sz);
      s->cur.ts = s->cur.raw * scale;
      pic_scanned(s, s->cur.ts);
      if (s->cur.ts > hi) {
        s->cur.pos = s->cur.clStart;
        s->cur.inCl = 0;
        free(b);
        return NR_OK;
      } /* past the window: wait at this Cluster */
    } else if (id == ID_BLOCKGROUP || id == ID_SIMPLEBLOCK) {
      int num = block_track(b, n, o, id, il, sl);
      TState *t = num > 0 ? ts_of(s, num) : NULL;
      const Track *pt = NULL;
      for (int k = 0; k < i->ntr && num > 0 && num == s->picSel; k++)
        if (i->tr[k].num == num && i->tr[k].unindexed)
          pt = &i->tr[k];
      if ((t && t->scan) || pt) {
        if (o + total > n) {
          if (total <= 1024 * 1024 && !(i->size > 0 && abs + total > i->size)) {
            s->cur.pos = abs;
            s->cur.need = total;
            free(b);
            return NR_OK;
          }
        } /* a text block cut by the chunk: read exactly it next (not one the file's own end cuts: it never comes whole) */
        else {
          Block blk;
          int got = read_block(b, n, o, num, &blk) && blk.payload && s->cur.raw >= 0;
          double st = got ? (s->cur.raw + blk.ts) * scale : 0;
          long setLen = 0;
          unsigned char *set = got && pt ? decode_payload(pt, blk.payload, blk.plen, &setLen) : NULL;
          if (set) {
            lock(s);
            pic_found(s, pt, st, blk.dur >= 0 ? blk.dur * scale : -1, s->cur.clStart,
                      (long)(abs - s->cur.clStart - s->cur.hdr), set, setLen);
            unlock(s);
          } else if (got && t) {
            unsigned hh = 2166136261u;
            for (long q = 0; q < blk.plen; q++) {
              hh ^= blk.payload[q];
              hh *= 16777619u;
            }
            long long key = (((long long)num * 100000000LL + (long long)llround(st * 1000)) << 16) |
                            (hh & 0xffff); /* track, start and content: two lines starting together are both kept */
            lock(s);
            if (!seen_has(s, key)) {
              seen_add(s, key);
              Line ln;
              char *raw = NULL;
              if (make_line(s, t, &blk, st, -1, &ln, &raw))
                ts_add(t, &ln, -1, key, raw);
              else
                free(raw);
            }
            unlock(s);
          }
        }
      }
    }
  step:
    if (total >= n - o) {
      s->cur.pos = abs + total;
      free(b);
      return NR_OK;
    } /* to or past the chunk's end (a video/audio block running past it is skipped): the next read starts after it,
         counted in 64 bits, as a 32-bit long could not hold the step */
    o += (long)total;
  }
  s->cur.pos = start + o;
  if (o < n && i->size > 0 && start + n >= i->size)
    s->cur.pos = i->size; /* stopped at an element the file's own end cuts: it never comes whole, so the scan ends */
  free(b);
  return NR_OK;
}

/* ---- the film as it passes ----
   With Settings > Playback > Open streams with the app's connection the player reads the film through this app
   (core/hproxy.c), and each piece is shown to the session on its way there (mkv_passed). The blocks of the tracks of
   pictures that the index does not name are kept, all such tracks', as which one is chosen is known later, and the
   Clusters that went by whole count as read. So the film is not read a second time for them, and what the player has
   ahead is here before it shows. All under mu */
static void pass_forget(Pass *c) { /* the element being kept */
  free(c->b);
  c->b = NULL;
  c->hn = 0;
}
static void pass_lost(Pass *c) { /* not where an element begins after all: on from the next Cluster */
  pass_forget(c);
  c->sync = 0;
  c->cl = -1;
  c->skip = 0;
}
static void pass_drop(MkvSession *s, int k) { /* the Cluster k and its blocks */
  long long cl = s->pc[k].cl;
  int w = 0;
  for (int i = 0; i < s->npk; i++)
    if (s->pk[i].cl == cl) {
      s->pkBytes -= s->pk[i].n;
      free(s->pk[i].b);
    } else
      s->pk[w++] = s->pk[i];
  s->npk = w;
  memmove(s->pc + k, s->pc + k + 1, (size_t)(s->npc - k - 1) * sizeof *s->pc);
  s->npc--;
}
/* room for one more block of n bytes in c's Cluster: the oldest Clusters go, then what is left of requests that broke
   off. 0: there is none (that Cluster alone has too much) */
static int pass_room(MkvSession *s, const Pass *c, long n) {
  while ((s->pkBytes + n > PASS_KEEP || s->npk >= PASS_BLOCKS) && s->npc)
    pass_drop(s, 0);
  if (s->pkBytes + n <= PASS_KEEP && s->npk < PASS_BLOCKS)
    return 1;
  int w = 0;
  for (int i = 0; i < s->npk; i++)
    if (s->pk[i].cl != c->cl) {
      s->pkBytes -= s->pk[i].n;
      free(s->pk[i].b);
    } else
      s->pk[w++] = s->pk[i];
  s->npk = w;
  for (int i = 0; i < PASS_CONNS; i++) /* (another request's Cluster lost its blocks with them) */
    if (&s->pass[i] != c)
      s->pass[i].whole = 0;
  return s->pkBytes + n <= PASS_KEEP && s->npk < PASS_BLOCKS;
}
static void pass_free(MkvSession *s) {
  for (int i = 0; i < PASS_CONNS; i++) {
    pass_forget(&s->pass[i]);
    s->pass[i] = (Pass){ 0 };
  }
  for (int i = 0; i < s->npk; i++)
    free(s->pk[i].b);
  free(s->pk);
  free(s->pc);
  s->pk = NULL;
  s->pc = NULL;
  s->npk = s->capPk = s->npc = s->capPc = 0;
  s->pkBytes = 0;
}
static double pass_time(const MkvSession *s, long long ticks) {
  return ticks * (s->info.tscale / 1e9);
}
/* which tracks have pictures, from the head: the session's own once it is read, or the one that passes */
static void pass_tracks(MkvSession *s, const Info *f) {
  int any = 0;
  for (int k = 0; k < f->ntr; k++) {
    const Track *t = &f->tr[k];
    if (t->type == 17 && t->num > 0 && t->num < 256 && !t->encrypted && picsub_kind(t->codec))
      any = s->passNum[t->num] = 1;
  }
  s->passKnown = 1;
  if (!any) {
    s->passOff = 1;
    pass_free(s);
  }
}
static void pass_head_tracks(MkvSession *s, cu8 *b, long n) { /* the Tracks element that passed */
  Info *f = calloc(1, sizeof *f);
  unsigned id;
  long long sz;
  int il = read_id(b, n, 0, &id), sl = il ? read_size(b, n, il, &sz) : 0;
  if (f && sl && sz >= 0 && il + sl + sz <= n) {
    parse_tracks(f, b, n, il + sl, sz);
    pass_tracks(s, f);
    for (int k = 0; k < f->ntr; k++) {
      free(f->tr[k].priv);
      free(f->tr[k].compSet);
    }
  }
  free(f);
}
/* the index is read: the tracks it names are read by it */
static void pass_indexed(MkvSession *s) {
  int left = 0;
  for (int k = 0; k < s->info.ntr; k++) {
    const Track *t = &s->info.tr[k];
    if (t->kind != 3 || t->num <= 0 || t->num > 255)
      continue;
    left |= t->unindexed;
    if (t->unindexed)
      continue;
    s->passNum[t->num] = 0;
    int w = 0;
    for (int i = 0; i < s->npk; i++)
      if (s->pk[i].num == t->num) {
        s->pkBytes -= s->pk[i].n;
        free(s->pk[i].b);
      } else
        s->pk[w++] = s->pk[i];
    s->npk = w;
  }
  if (!left) {
    s->passOff = 1;
    pass_free(s);
  }
}
/* a block that passed, for the chosen track */
static void pass_give(MkvSession *s, const PassBlock *k) {
  const Track *t = NULL;
  for (int i = 0; i < s->info.ntr && !t; i++)
    if (s->info.tr[i].kind == 3 && s->info.tr[i].num == k->num)
      t = &s->info.tr[i];
  Block blk;
  long len = 0;
  if (!t || !read_block(k->b, k->n, 0, k->num, &blk) || blk.len < 0 || !blk.payload)
    return;
  unsigned char *set = decode_payload(t, blk.payload, blk.plen, &len);
  if (set)
    pic_found(s, t, pass_time(s, k->raw + blk.ts), blk.dur >= 0 ? pass_time(s, blk.dur) : -1, k->cl, k->rel, set, len);
}
static void pass_chosen(MkvSession *s) {
  for (int i = 0; i < s->npk; i++)
    if (s->pk[i].num == s->picSel)
      pass_give(s, &s->pk[i]);
}
static void pass_cluster(MkvSession *s, Pass *c) { /* its end has come */
  double now = mono(), at = now_pos(s);
  long long cl = c->cl;
  int whole = c->whole && c->raw >= 0, had = -1;
  c->cl = -1;
  for (int i = 0; i < s->npc; i++)
    if (s->pc[i].cl == cl)
      had = i;
  if (had >= 0)
    s->pc[had].at = now;
  else if (whole) {
    if (s->npc >= PASS_CLUSTERS)
      pass_drop(s, 0);
    if (s->npc == s->capPc) {
      PassCluster *g = realloc(s->pc, (size_t)(s->capPc + 128) * sizeof *g);
      if (!g)
        return;
      s->pc = g;
      s->capPc += 128;
    }
    s->pc[s->npc++] = (PassCluster){ cl, c->clEnd, c->raw, now };
  }
  if (!s->listed) /* (how long a tick is, is not known yet) */
    return;
  for (int i = 0; i < s->npc;) { /* (one just come may be of a place the player has yet to name) */
    double t = pass_time(s, s->pc[i].raw);
    if (now - s->pc[i].at > 15 && (t < at - PASS_BEHIND_S || t > at + PASS_AHEAD_S))
      pass_drop(s, i);
    else
      i++;
  }
}
static void pass_kept(MkvSession *s, Pass *c) { /* the element is here whole */
  unsigned char *b = c->b;
  c->b = NULL;
  if (c->num < 0) {
    pass_head_tracks(s, b, c->want);
    free(b);
    return;
  }
  PassBlock k = { c->num, c->cl, c->raw, (long)(c->at - c->want - c->cl - c->hdr), c->want, b };
  int had = 0;
  for (int i = s->npk - 1; i >= 0 && !had; i--)
    had = s->pk[i].cl == k.cl && s->pk[i].rel == k.rel;
  if (!had && s->npk == s->capPk) {
    PassBlock *g = realloc(s->pk, (size_t)(s->capPk + 256) * sizeof *g);
    if (g) {
      s->pk = g;
      s->capPk += 256;
    }
  }
  if (had || s->npk == s->capPk || !pass_room(s, c, k.n)) {
    c->whole &= had; /* (no memory: the Cluster is read again) */
    free(b);
    return;
  }
  s->pk[s->npk++] = k;
  s->pkBytes += k.n;
  if (s->picSel && k.num == s->picSel && pic_scans(s))
    pass_give(s, &k);
}
static void pass_keep(Pass *c, int num, long total) {
  c->b = malloc((size_t)total);
  if (!c->b) {
    c->whole = 0;
    c->skip = total - c->hn;
    c->hn = 0;
    return;
  }
  memcpy(c->b, c->h, (size_t)c->hn);
  c->bn = c->hn;
  c->want = total;
  c->num = num;
  c->hn = 0;
}
/* the track and the time of the block that begins at h: 1; 0 more of it is needed; -1 it is no block */
static int pass_block(cu8 *h, long n, unsigned id, long d, int *num, int *ts) {
  if (id == ID_BLOCKGROUP) {
    unsigned in;
    long long sz;
    int il = read_id(h, n, d, &in), sl = il ? read_size(h, n, d + il, &sz) : 0;
    if (il && in != ID_BLOCK)
      return -1;
    if (!sl)
      return n - d >= 12 ? -1 : 0;
    d += il + sl;
  }
  long long tn;
  int tl = read_size(h, n, d, &tn);
  if (!tl || d + tl + 2 > n)
    return n - d >= 10 ? -1 : 0;
  *num = tn > 0 && tn < 256 ? (int)tn : 0;
  *ts = (int16_t)((h[d + tl] << 8) | h[d + tl + 1]);
  return 1;
}
/* one more byte of an element's start is at hand: what it is, once that can be told */
static void pass_element(MkvSession *s, Pass *c) {
  unsigned id;
  long long sz;
  int il = read_id(c->h, c->hn, 0, &id), sl = il ? read_size(c->h, c->hn, il, &sz) : 0;
  if (c->h[0] < 0x10 || (il && c->hn > il && !c->h[il])) {
    pass_lost(c);
    return;
  }
  if (!sl)
    return;
  long hdr = il + sl;
  if (sz < 0 && id != ID_SEGMENT) { /* (a Cluster of unknown length: a file still being written) */
    pass_lost(c);
    return;
  }
  long long total = hdr + sz, at = c->at - c->hn;
  if (c->cl >= 0) {
    if (at + total > c->clEnd) {
      pass_lost(c);
      return;
    }
    if (id == ID_TIMESTAMP) {
      if (sz > 8) {
        pass_lost(c);
        return;
      }
      if (c->hn < total)
        return;
      c->raw = (long long)read_uint(c->h, hdr, sz);
      c->hn = 0;
      return;
    }
    if (id == ID_BLOCKGROUP || id == ID_SIMPLEBLOCK) {
      int num = 0, ts = 0, r = pass_block(c->h, c->hn, id, hdr, &num, &ts);
      if (!r && c->hn < total)
        return;
      if (r > 0) {
        c->ts = ts;
        if (s->passNum[num] && c->raw >= 0) {
          if (total <= PASS_BLOCK_MAX && pass_room(s, c, (long)total)) {
            pass_keep(c, num, (long)total);
            return;
          }
          c->whole = 0; /* (it is left out, so the Cluster is not known) */
        }
      }
    }
  } else if (id == ID_SEGMENT) {
    c->hn = 0;
    return;
  } else if (id == ID_CLUSTER) {
    c->cl = at;
    c->hdr = hdr;
    c->clEnd = at + total;
    c->raw = -1;
    c->ts = 0;
    c->whole = s->passKnown;
    if (c->from < 0)
      c->from = at;
    c->hn = 0;
    return;
  } else if (id == ID_TRACKS && !s->passKnown && total <= TRACKS_MAX) {
    pass_keep(c, -1, (long)total);
    return;
  }
  c->skip = total - c->hn;
  c->hn = 0;
}
/* looking for a Cluster: its ID, a size, and a Timestamp or CRC-32 in it (as find_cluster_in). The bytes taken */
static long pass_search(MkvSession *s, Pass *c, cu8 *p, long n) {
  static const unsigned char ID[4] = { 0x1F, 0x43, 0xB6, 0x75 };
  long k = 0;
  while (k < n) {
    if (!c->hn) {
      cu8 *f = memchr(p + k, ID[0], (size_t)(n - k));
      if (!f)
        return n;
      k = (long)(f - p);
    }
    unsigned char v = p[k++];
    c->h[c->hn++] = v;
    if (c->hn <= 4) {
      if (v != ID[c->hn - 1])
        c->hn = v == ID[0] ? (c->h[0] = v, 1) : 0;
      continue;
    }
    long long sz;
    int sl = read_size(c->h, c->hn, 4, &sz);
    if (sl && c->hn < 4 + sl + 1)
      continue;
    if (sl && sz >= 0 && (v == ID_TIMESTAMP || v == 0xBF)) {
      c->sync = 1;
      c->cl = c->at + k - c->hn;
      c->hdr = 4 + sl;
      c->clEnd = c->cl + c->hdr + sz;
      c->raw = -1;
      c->ts = 0;
      c->whole = s->passKnown;
      if (c->from < 0)
        c->from = c->cl;
      c->h[0] = v; /* its first element has begun */
      c->hn = 1;
      return k;
    }
    if (sl || !c->h[4])
      c->hn = v == ID[0] ? (c->h[0] = v, 1) : 0;
  }
  return k;
}
static void pass_bytes(MkvSession *s, Pass *c, cu8 *p, long n) {
  while (n > 0 && !s->passOff) {
    long k;
    if (c->skip > 0) {
      k = c->skip < n ? (long)c->skip : n;
      c->skip -= k;
      c->at += k;
    } else if (c->b) {
      k = c->want - c->bn < n ? c->want - c->bn : n;
      memcpy(c->b + c->bn, p, (size_t)k);
      c->bn += k;
      c->at += k;
      if (c->bn == c->want)
        pass_kept(s, c);
    } else if (!c->sync) {
      k = pass_search(s, c, p, n);
      c->at += k;
    } else {
      if (!c->hn && c->cl >= 0 && c->at >= c->clEnd)
        pass_cluster(s, c);
      k = 1;
      c->h[c->hn++] = *p;
      c->at++;
      pass_element(s, c);
    }
    p += k;
    n -= k;
  }
}
void mkv_passed(void *session, unsigned conn, long long at, const unsigned char *p, size_t n) {
  MkvSession *s = session;
  lock(s);
  if (s->dead || s->passOff || s->state == MKV_FALLBACK) {
    unlock(s);
    return;
  }
  Pass *c = NULL, *old = &s->pass[0];
  for (int i = 0; i < PASS_CONNS && !c; i++)
    if (s->pass[i].conn == conn)
      c = &s->pass[i];
  if (!p) {
    if (c && c->sync && !c->hn && !c->b && !c->skip && c->cl >= 0 && c->at >= c->clEnd)
      pass_cluster(s, c);
    if (c)
      c->open = 0;
    s->passAt = mono(); /* (another one may follow) */
    unlock(s);
    return;
  }
  s->passAt = mono();
  if (!s->passKnown && s->listed)
    pass_tracks(s, &s->info);
  if (s->passOff) {
    unlock(s);
    return;
  }
  for (int i = 0; i < PASS_CONNS && !c; i++) /* a request that goes on where one ended */
    if (s->pass[i].conn && !s->pass[i].open && s->pass[i].at == at)
      c = &s->pass[i];
  if (!c) {
    for (int i = 0; i < PASS_CONNS; i++) { /* a free place, else one that ended, else the one furthest behind */
      Pass *q = &s->pass[i];
      if (!q->conn || (old->conn && (q->open < old->open || (q->open == old->open && q->conn < old->conn))))
        old = q;
    }
    c = old;
    pass_forget(c);
    *c = (Pass){ .at = at, .cl = -1, .from = -1, .sync = !at };
  }
  if (c->at != at) { /* (never within one request) */
    pass_lost(c);
    c->at = at;
  }
  c->conn = conn;
  c->open = 1;
  pass_bytes(s, c, p, (long)n);
  unlock(s);
}
/* the Cluster at pos, if it is known: read before, or passed whole */
static int cluster_known(MkvSession *s, long long pos, long long *end, double *t) {
  int r = 0;
  for (int k = 0; k < s->nscanned && !r; k++)
    if (s->scanned[k].cl == pos) {
      *end = s->scanned[k].end;
      *t = s->scanned[k].t;
      r = 1;
    }
  lock(s);
  for (int k = 0; k < s->npc && !r; k++)
    if (s->pc[k].cl == pos) {
      *end = s->pc[k].end;
      *t = pass_time(s, s->pc[k].raw);
      r = 1;
    }
  unlock(s);
  return r;
}
/* what the reading for the chosen track does while the film passes: on past the Clusters that are known, then 1: it
   waits, as the next one is on its way to the player, or not needed yet; 0: it is read here, no further than *gap (a
   place that was passed over: a jump into the middle of a Cluster, a request that broke off) */
static int pass_follow(MkvSession *s, double now, double hi, long long *gap) {
  long long end;
  double t;
  if (s->cur.inCl && s->cur.pos >= s->cur.end) { /* read to its end here */
    lock(s);
    scanned_add(s, s->cur.clStart, s->cur.end, s->cur.ts);
    unlock(s);
    s->cur.inCl = 0;
  } else if (s->cur.inCl && cluster_known(s, s->cur.clStart, &end, &t)) { /* begun here, and passed whole meanwhile */
    s->cur.pos = s->cur.clStart;
    s->cur.inCl = 0;
  }
  while (!s->cur.inCl && s->cur.ts <= hi && cluster_known(s, s->cur.pos, &end, &t)) {
    s->cur.pos = end;
    s->cur.ts = t;
    s->cur.need = 0;
    pic_scanned(s, t);
  }
  long long pos = s->cur.pos;
  int r = 0, on = 0; /* on: the player does read the film this way */
  *gap = LLONG_MAX;
  lock(s);
  for (int i = 0; i < s->npc; i++)
    if (s->pc[i].cl > pos && s->pc[i].cl - pos < *gap)
      *gap = s->pc[i].cl - pos;
  for (int i = 0; i < PASS_CONNS; i++) {
    const Pass *c = &s->pass[i];
    on |= c->conn && c->open;
    if (!c->conn || c->from < 0)
      continue;
    if (c->from > pos && c->from - pos < *gap)
      *gap = c->from - pos;
    if (!c->open || c->cl < 0)
      continue;
    if (c->cl == pos && c->whole && c->raw >= 0) { /* this very one: its blocks are here up to its last, less a second
                                                      for the order they are in */
      double upTo = fmax(pass_time(s, c->raw), pass_time(s, c->raw + c->ts) - 1);
      s->cur.ts = pass_time(s, c->raw);
      if (upTo > s->picTo)
        s->picTo = upTo;
    }
    r |= pos >= c->cl;
  }
  double m = mono();
  if (!r) /* the player's next request may be for it, unless the film has reached it already */
    r = m - s->jumpAt < PASS_WAIT_S || (m - s->passAt < PASS_WAIT_S && (s->cur.ts < 0 || s->cur.ts > now - 2)) ||
        ((on || m - s->passAt < 30) && s->cur.ts > now + PASS_NEAR_S);
  unlock(s);
  return r;
}
/* the known Cluster that ends at pos: 1, its place and its time */
static int cluster_before(MkvSession *s, long long pos, long long *cl, double *t) {
  int r = 0;
  for (int k = 0; k < s->nscanned && !r; k++)
    if (s->scanned[k].end == pos) {
      *cl = s->scanned[k].cl;
      *t = s->scanned[k].t;
      r = 1;
    }
  lock(s);
  for (int k = 0; k < s->npc && !r; k++)
    if (s->pc[k].end == pos) {
      *cl = s->pc[k].cl;
      *t = pass_time(s, s->pc[k].raw);
      r = 1;
    }
  unlock(s);
  return r;
}
/* the scan begins a little before the playhead (at: at it) */
static int scan_begin(MkvSession *s, double now, int at, int pics) {
  double back = at ? 0 : pics ? 1 : 4; /* (each second read before the playhead shows the pictures later) */
  double from = now > back ? now - back : 0;
  int e = scan_locate(s, from, pics ? 10 : 90);
  if (!pics)
    return e;
  if (s->cur.on && s->cur.ts >= 0) { /* a Cluster is read from its beginning, and those before it may be known */
    from = s->cur.pos == s->info.firstCluster ? 0 : s->cur.ts;
    long long pos = s->cur.pos;
    for (double t; from > now - PIC_BEHIND_S && cluster_before(s, pos, &pos, &t);)
      from = fmin(from, t);
  }
  lock(s);
  s->picFrom = from;
  s->picTo = -1;
  unlock(s);
  return e;
}
/* the place of the last indexed Cluster at or before t, -1 none */
static long long cluster_at(const Info *i, double t) {
  int a = 0, z = i->ncls;
  while (a < z) {
    int m = (a + z) >> 1;
    if (i->cls[m].t <= t)
      a = m + 1;
    else
      z = m;
  }
  return a ? i->cls[a - 1].cl : -1;
}

static void wait_for(MkvSession *s, double secs) {
  if (secs <= 0)
    return;
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  double t = ts.tv_sec + ts.tv_nsec / 1e9 + secs;
  ts.tv_sec = (time_t)t;
  ts.tv_nsec = (long)((t - ts.tv_sec) * 1e9);
  lock(s);
  if (!s->dead)
    pthread_cond_timedwait(&s->cv, &s->mu, &ts);
  unlock(s);
}
static const char *errname(int e) {
  return e == NR_NORANGE   ? "norange"
         : e == NR_HTTP    ? "http"
         : e == NR_BUSY    ? "busy"
         : e == NR_TIMEOUT ? "timeout"
                           : "net";
}
static void fallback(MkvSession *s, const char *why) {
  lock(s);
  s->state = MKV_FALLBACK;
  snprintf(s->err, sizeof s->err, "%s", why);
  unlock(s);
  fprintf(stderr, "[mkv] no embedded subtitles from the file here (%s)\n", why);
}
static int probe(MkvSession *s) {
  unsigned char *b;
  long n;
  long long total;
  int e = range_full(s, 0, HEAD_BYTES, &b, &n, &total);
  if (e)
    return e;
  Info *i = &s->info;
  memset(i, 0, sizeof *i);
  i->size = total; /* (before the head: its SeekHeads are checked against it) */
  if (!parse_head(i, b, n)) {
    free(b);
    return -1;
  }
  i->headOk = 1;
  if (!i->haveTracks && i->tracksPos >= 0) { /* Tracks past the head: read it where the SeekHead says */
    unsigned char *b2;
    long n2;
    e = range_full(s, i->tracksPos, HEAD_BYTES, &b2, &n2, NULL);
    if (e) {
      free(b);
      return e;
    }
    unsigned id;
    long long sz;
    int il = read_id(b2, n2, 0, &id), sl = il ? read_size(b2, n2, il, &sz) : 0;
    if (!il || id != ID_TRACKS || !sl || sz < 0 || sz > TRACKS_MAX) {
      free(b);
      free(b2);
      return -2;
    }
    long d = il + sl;
    if (d + sz > n2) {
      free(b2);
      e = range_full(s, i->tracksPos, d + (long)sz, &b2, &n2, NULL);
      if (!e && n2 < d + sz) {
        free(b2);
        e = NR_NET;
      } /* a short answer is not the whole track list */
      if (e) {
        free(b);
        return e;
      }
    }
    parse_tracks(i, b2, n2, d, sz);
    free(b2);
  }
  free(b);
  if (!i->haveTracks)
    return -2;
  int sub = 0;
  for (int k = 0; k < i->ntr; k++) {
    Track *t = &i->tr[k];
    if (t->type != 17)
      continue;
    t->n = sub++;
    const char *c = t->codec;
    t->kind = t->encrypted                                                                                           ? 0
              : (!strcmp(c, "S_TEXT/UTF8") || !strcmp(c, "S_TEXT/ASCII") || !strcmp(c, "S_TEXT/WEBVTT"))             ? 1
              : (!strcmp(c, "S_TEXT/ASS") || !strcmp(c, "S_TEXT/SSA") || !strcmp(c, "S_ASS") || !strcmp(c, "S_SSA")) ? 2
              : SB_PICTURE_SUBS && picsub_kind(c) && (!t->hasComp || t->compAlgo == 0 || t->compAlgo == 3)           ? 3
                                                                                                           : 0;
  }
  return NR_OK;
}
static void read_chapters(MkvSession *s) {
  Info *i = &s->info;
  if (i->haveChapters || i->chapPos < 0) {
    i->haveChapters = 1;
    return;
  }
  if (s->p2p && i->chapPos > P2P_CHAPTERS_MAX) {
    i->haveChapters = 1;
    return;
  }
  unsigned char *b;
  long n;
  if (range_full(s, i->chapPos, HEAD_BYTES, &b, &n, NULL))
    return;
  unsigned id;
  long long sz;
  int il = read_id(b, n, 0, &id), sl = il ? read_size(b, n, il, &sz) : 0;
  if (il && id == ID_CHAPTERS && sl && sz >= 0) {
    long d = il + sl;
    lock(s);
    parse_chapters(i, b, n, d, sz < n - d ? sz : n - d);
    unlock(s);
  } else
    i->haveChapters = 1;
  free(b);
}
/* #81: how the Cues index is reached from the FIRST SeekHead, which is all LG's webOS player reads. CHAINED (the first
   head names no Cues, links a second head that does, no Cues met before the first Cluster) is the layout that player
   cannot resume or seek in. The linked head is read here only when the player asked (mkv_open_index) and it lies past
   the head's bytes: one strict read of at most 64 KB, after the subtitle index (the caller's order), not for P2P */
#define LINK_BYTES (64 * 1024)
#define LINK_TIMEOUT_MS 4000
static void session_free(MkvSession *s);
static const char *const idxName[] = { "pending", "unknown", "direct", "chained", "absent" };
static void idx_publish(MkvSession *s, int k, const char *how) {
  lock(s);
  if (s->idxKind == MKV_IDX_PENDING)
    s->idxKind = k;
  s->idxJob = 0;
  unlock(s);
  fprintf(stderr, "[mkv] index from the first SeekHead: %s%s%s%s\n", idxName[k], how[0] ? " (" : "", how,
          how[0] ? ")" : "");
}
/* where a SeekHead found at abs (its whole element, end exclusive) may lie: inside the Segment and the file */
static int span_ok(const Info *i, long long abs, long long end) {
  return abs >= i->segStart && end > abs && (i->segEnd < 0 || end <= i->segEnd) && (i->size <= 0 || end <= i->size);
}
/* the CHAINED verdict from the second head's Cues: positive evidence only (the head walk reached the first Cluster, so
   no Cues stand before it; the Cues named inside the Segment and the file) */
static int chained_from(const Info *i, long long linkCues, const char **how) {
  long long lim = i->size > 0 ? i->size : i->segEnd;
  if (i->segEnd >= 0 && (lim < 0 || i->segEnd < lim))
    lim = i->segEnd;
  if (linkCues < 0) {
    *how = "no Cues in either SeekHead";
    return MKV_IDX_UNKNOWN;
  }
  if (linkCues < i->segStart || (lim >= 0 && linkCues >= lim)) {
    *how = "linked Cues out of bounds";
    return MKV_IDX_UNKNOWN;
  }
  return MKV_IDX_CHAINED;
}
/* the linked SeekHead past the head's bytes: one strict read of at most 64 KB, on a thread of its own (its own
   connection: the subtitle reads never wait for it), holding a reference on the session */
typedef struct {
  MkvSession *s;
  Info i; /* (the head's scalar fields only: segStart, segEnd, size, the link) */
  long long lp;
  long len;
} LinkJob;
static void *link_job(void *arg) {
  LinkJob *j = arg;
  MkvSession *s = j->s;
  const char *how = "";
  int k = MKV_IDX_UNKNOWN;
  NetRange *nr = net_range_new();
  unsigned char *b = NULL;
  long n = 0;
  long long t = -1;
  int st = 0, e = NR_NET;
  lock(s);
  int dead = s->dead;
  unlock(s);
  if (dead)
    how = "closed";
  else if (!nr)
    how = "no connection";
  else {
    net_range_strict(nr, 1);
    e = net_range_get(nr, s->url, j->lp, j->len, &b, &n, &t, &st, LINK_TIMEOUT_MS);
    unsigned id;
    long long sz;
    int il = !e ? read_id(b, n, 0, &id) : 0, sl = il ? read_size(b, n, il, &sz) : 0;
    if (!e && j->i.size <= 0 && t > 0)
      j->i.size = t; /* (the size only this answer gives: it bounds the rest) */
    if (e)
      how = errname(e);
    else if (j->i.size > 0 && t != j->i.size)
      how = t < 0 ? "no size in the answer" : "the file's size changed";
    else if (!il || id != ID_SEEKHEAD || !sl || sz < 0 || sz > n - il - sl ||
             !span_ok(&j->i, j->lp, j->lp + il + sl + sz))
      how = "linked SeekHead unreadable";
    else {
      long long linkCues, dummy;
      if (!seekhead_strict(b, n, il + sl, sz, &j->i, j->lp, &linkCues, &dummy))
        how = "linked SeekHead malformed";
      else
        k = chained_from(&j->i, linkCues, &how);
    }
  }
  free(b);
  if (nr)
    net_range_free(nr);
  idx_publish(s, k, how);
  lock(s);
  int last = --s->refs == 0;
  unlock(s);
  if (last)
    session_free(s);
  free(j);
  return NULL;
}
/* #81: how the Cues index is reached from the FIRST SeekHead, which is all LG's webOS player reads. CHAINED (the first
   head names no Cues, links a second head that does, the head walk reached the first Cluster with no Cues before it)
   is the layout that player cannot resume or seek in. The linked head is read only when the player asked
   (mkv_open_index) and it lies past the head's bytes; not for P2P */
static void classify_index(MkvSession *s) {
  lock(s);
  int want = s->idxWant, done = s->idxKind != MKV_IDX_PENDING || s->idxJob, dead = s->dead;
  unlock(s);
  if (done)
    return;
  Info *i = &s->info;
  int k = MKV_IDX_UNKNOWN;
  const char *how = "";
  if (!i->headOk || !i->h1Seen || i->h1Bad)
    how = !i->headOk ? "no head" : !i->h1Seen ? "no SeekHead in the head" : "first SeekHead malformed";
  else if (i->h1Cues >= 0 || i->frontCues)
    k = MKV_IDX_DIRECT;
  else if (i->firstCluster < 0 || !i->clusterIn)
    how = "the head ends before the first Cluster";
  else if (i->h1Link < 0)
    k = MKV_IDX_ABSENT;
  else if (i->linkSeen) {
    if (i->linkBad)
      how = "linked SeekHead malformed";
    else
      k = chained_from(i, i->linkCues, &how);
  } else {
    long long lp = i->h1Link, lim = i->size > 0 ? i->size : -1;
    if (i->segEnd >= 0 && (lim < 0 || i->segEnd < lim))
      lim = i->segEnd;
    long len = LINK_BYTES;
    if (lim >= 0 && lp >= lim)
      how = "link past the end";
    else if (lim >= 0 && lim - lp < len)
      len = (long)(lim - lp);
    else if (lim < 0 && lp > LLONG_MAX - len)
      how = "link past the end";
    if (!how[0] && (!want || s->p2p || dead || len < 4))
      how = !want ? "not asked" : s->p2p ? "P2P" : dead ? "closed" : "link at the end";
    if (!how[0]) {
      LinkJob *j = calloc(1, sizeof *j);
      pthread_t th;
      if (j) {
        j->s = s;
        j->i.segStart = i->segStart;
        j->i.segEnd = i->segEnd;
        j->i.size = i->size;
        j->lp = lp;
        j->len = len;
        lock(s);
        s->refs++;
        s->idxJob = 1;
        unlock(s);
        if (!pthread_create(&th, NULL, link_job, j)) {
          pthread_detach(th);
          return; /* (link_job publishes) */
        }
        lock(s);
        s->refs--;
        s->idxJob = 0;
        unlock(s);
        free(j);
      }
      how = "no thread";
    }
  }
  idx_publish(s, k, how);
}
static void session_free(MkvSession *s) {
  for (int k = 0; k < s->nts; k++) {
    for (int a = 0; a < s->ts[k].n; a++) {
      free(s->ts[k].l[a].t);
      if (s->ts[k].rawOn)
        free(s->ts[k].raw[a]);
    }
    free(s->ts[k].l);
    free(s->ts[k].pidx);
    free(s->ts[k].skey);
    free(s->ts[k].hdr);
    free(s->ts[k].raw);
    free(s->ts[k].rser);
  }
  for (int k = 0; k < s->info.ntr; k++) {
    free(s->info.tr[k].priv);
    free(s->info.tr[k].compSet);
  }
  free(s->info.pts);
  free(s->info.cls);
  free(s->all);
  free(s->status);
  free(s->tries);
  free(s->scanned);
  free(s->seen);
  pic_choose(s, 0);
  pass_free(s);
  free(s->pic);
  free(s->window);
  net_range_free(s->net);
  pthread_mutex_destroy(&s->mu);
  pthread_cond_destroy(&s->cv);
  free(s->url);
  free(s);
}
static void *session_main(void *arg) {
  plat_thread_background(5);
  MkvSession *s = arg;
  int e = 0;
  static const double retry[] = { 0.5, 1.5, 3, 5 };
  s->net = net_range_new();
  if (!s->net) {
    fallback(s, "net");
    goto out;
  }
  for (int a = 0;; a++) {
    e = probe(s);
    if (s->dead)
      goto out;
    if (e > 0 && net_err(e) && a < 4) {
      wait_for(s, retry[a]);
      continue;
    }
    break;
  } /* a network hiccup (debrid CDN, the engine still starting) is retried */
  if (e) {
    classify_index(s); /* (a head read but no tracks can still say how its Cues are reached) */
    fallback(s, e == -1 ? "notmkv" : e == -2 ? "notracks" : errname(e));
    goto out;
  }
  int any = 0;
  lock(s);
  for (int k = 0; k < s->info.ntr; k++) {
    Track *t = &s->info.tr[k];
    if (t->type != 17 || !t->kind || s->nts >= 64)
      continue;
    if (t->kind == 3) {
      s->picAny = 1;
      continue;
    }
    if (ts_of(s, t->num)) {
      t->kind = 0; /* a TrackNumber used twice (never in a valid file): its points would be copied twice into s->all */
      continue;
    }
    TState *x = &s->ts[s->nts];
    memset(x, 0, sizeof *x);
    x->tr = t;
    if (t->kind == 2) {
      x->hdr = malloc(sizeof *x->hdr);
      if (!x->hdr) {
        t->kind = 0; /* (no memory: this ASS track is left out, and not offered as text) */
        continue;
      }
      parse_ass_header(x->hdr, (const char *)t->priv);
    }
    s->nts++;
    any = 1;
  }
  if (s->wantN >= 0) {
    TState *w = ts_by_n(s, s->wantN);
    s->sel = w ? w->tr->num : -1;
  }
  s->listed = 1; /* the tracks can be listed and chosen now: their lines follow once the index is read */
  unlock(s);
  if (!any && !s->picAny) {
    read_chapters(s);
    classify_index(s);
    fallback(s, "notext");
    goto out;
  }
  read_chapters(s);
  for (int a = 0;; a++) {
    e = load_cues(s);
    if (s->dead)
      goto out;
    if (net_err(e) && a < 4) {
      wait_for(s, retry[a]);
      continue;
    }
    break;
  }
  classify_index(s); /* after the subtitle index: its lines come first */
  if (e != NR_OK && e != 1) {
    fallback(s, errname(e));
    goto out;
  }
  lock(s);
  if (s->picAny)
    pic_points(s);
  s->nall = 0;
  s->all = malloc((s->info.npts + 1) * sizeof *s->all);
  s->status = calloc(s->info.npts + 1, 1);
  s->tries = calloc(s->info.npts + 1, 1);
  if (!s->all || !s->status || !s->tries) {
    unlock(s);
    fallback(s, "nomem"); /* (an index too big for the memory left: freed with the session) */
    goto out;
  }
  for (int k = 0; k < s->nts; k++) {
    TState *t = &s->ts[k];
    int cnt = 0;
    for (int j = 0; j < s->info.npts; j++)
      if (s->info.pts[j].num == t->tr->num) {
        s->all[s->nall++] = s->info.pts[j];
        cnt++;
      }
    t->state = 1;
    if (!cnt) {
      t->scan = 1;
      s->hasScan = 1;
    } else
      t->total = cnt;
  }
  qsort(s->all, s->nall, sizeof *s->all, cmp_pt);
  free(s->info.pts);
  s->info.pts = NULL;
  s->info.npts = 0; /* each line knows its point now */
  s->state = MKV_HARVESTING;
  s->prunedAt = mono();
  unlock(s);
  fprintf(stderr, "[mkv] %d text track(s), %d index points%s\n", s->nts, s->nall,
          s->hasScan ? ", scanning near the playhead for the rest" : "");
  if (s->npic)
    fprintf(stderr, "[mkv] tracks of pictures: %d index points\n", s->npic);
  for (int k = 0; k < s->info.ntr; k++)
    if (s->info.tr[k].unindexed)
      fprintf(stderr, "[mkv] subtitle track %d (pictures, %s \"%.60s\"%s) has no index: read as the film goes\n",
              s->info.tr[k].n, s->info.tr[k].lang, s->info.tr[k].name, s->info.tr[k].forced ? ", forced" : "");
  int g[96];
  double locatedAt = 0;
  while (!s->dead) {
    lock(s);
    if (mono() - s->prunedAt > PRUNE_EVERY)
      prune(s);
    double w = s->backoffUntil - mono();
    unlock(s);
    if (w > 0) {
      wait_for(s, w);
      continue;
    }
    lock(s);
    int urgent = 0, i = pic_pick(s, &urgent);
    unlock(s);
    if (i >= 0) { /* the pictures of the track being watched come before the lines of the others */
      double rw = rate_wait(s->sent, &s->nsent, urgent ? RATE_URGENT : RATE);
      if (rw > 0) {
        wait_for(s, rw);
        continue;
      }
      sent_push(s->sent, &s->nsent);
      s->urgentRead = urgent;
      e = pic_fetch(s, i);
      s->urgentRead = 0;
      if (s->dead)
        break;
      lock(s);
      int gone = 0;
      if (e) { /* (as for the lines, below) */
        gone = ++s->fails > 6 && (e == NR_NORANGE || e == NR_HTTP);
        s->backoffMs =
            e == NR_BUSY ? fmin(60000, fmax(10000, s->backoffMs * 2)) : fmin(8000, fmax(500, s->backoffMs * 2));
        s->backoffUntil = mono() + s->backoffMs / 1000;
      } else {
        s->fails = 0;
        s->backoffMs = 0;
      }
      unlock(s);
      if (gone) {
        fallback(s, errname(e));
        break;
      }
      continue;
    }
    lock(s);
    i = pick(s, &urgent);
    unlock(s);
    if (i < 0) {
      lock(s);
      int pics = pic_scans(s), before = pics && s->picFrom >= 0 && pic_pos(s) < s->picFrom - 1,
          idle = (!s->hasScan && !pics) || (s->scanEnd && !before);
      if (before) { /* a short jump back, to before the place the reading began at */
        s->cur.on = 0;
        s->scanEnd = 0;
      }
      unlock(s);
      if (idle) {
        wait_for(s, 1.0);
        continue;
      } /* wait for the playhead */
      /* scan: the lines at the playhead are urgent; beyond that gently, never while the player's buffer is low */
      double now = pics ? pic_pos(s) : now_pos(s), lo = now - BEHIND_S, hi = now + SCAN_AHEAD_S;
      int late = pics && s->cur.on && s->cur.ts >= 0 && s->cur.ts < now - 10 && mono() - locatedAt > 10;
      if (late)
        s->cur.on = 0; /* left behind by the film: on from the playhead */
      if (s->cur.on && ((s->cur.ts >= 0 && s->cur.ts < lo - 120) || s->cur.ts > hi + 120))
        s->cur.on = 0;
      if (s->cur.on && !s->cur.inCl && s->cur.ts > hi) {
        wait_for(s, 1.0);
        continue;
      }
      long long gap = LLONG_MAX;
      if (pics && s->passAt > 0) { /* the film passes through the app: nothing of it is read a second time */
        if (s->cur.on && s->cur.pos < cluster_at(&s->info, now - 1))
          s->cur.on = 0; /* (the player jumped over it) */
        if (!s->cur.on && (s->info.ncls || now < 30)) { /* (from where the player begins, not a second before) */
          scan_begin(s, now, 1, pics);
          locatedAt = mono();
        }
        if (s->cur.on && pass_follow(s, now, hi, &gap)) {
          wait_for(s, 0.2);
          continue;
        }
      }
      int urg = !s->cur.on || s->cur.ts < 0 || s->cur.ts < now + 10;
      int stalled = pics && s->p2p && s->bufSaid && s->buffered < 0; /* (what a P2P film that waits looks like) */
      if (stalled || (s->buffered >= 0 && ((!urg && s->buffered < SCAN_MIN_BUFFER_S) ||
                                           (pics && s->buffered < pic_min_buffer(s))))) {
        wait_for(s, 1.0);
        continue;
      }
      double rw = rate_wait(s->scanSent, &s->nscanSent, urg ? RATE_URGENT : SCAN_RATE);
      if (rw > 0) {
        wait_for(s, rw);
        continue;
      }
      sent_push(s->scanSent, &s->nscanSent);
      double askedAt = mono();
      s->urgentRead = urg;
      if (s->cur.on) {
        long chunk = s->p2p ? SCAN_CHUNK : pics ? SCAN_CHUNK_PICTURES : urg ? SCAN_CHUNK_URGENT : SCAN_CHUNK;
        e = scan_read(s, hi, gap < chunk ? (long)gap : chunk);
      } else {
        e = scan_begin(s, now, late, pics);
        locatedAt = mono();
      }
      s->urgentRead = 0;
      if (s->dead)
        break;
      if (s->jumpAt >= askedAt) {
        lock(s);
        prune(s);
        s->scanEnd = 0; /* (the end this read reached was the last place's) */
        unlock(s);
      }
      if (e && (e == NR_NORANGE || e == NR_HTTP)) { /* a server that will never answer these reads: given up as the
                                                       index path does, not retried for ever */
        lock(s);
        int have = 0;
        for (int k = 0; k < s->nts; k++)
          have += s->ts[k].n;
        have += s->npic;
        unlock(s);
        if (!have || ++s->fails > 6) {
          fallback(s, errname(e));
          break;
        }
      }
      lock(s);
      if (e) {
        s->backoffMs = s->backoffMs * 2;
        if (s->backoffMs < 1000)
          s->backoffMs = 1000;
        if (s->backoffMs > 8000)
          s->backoffMs = 8000;
        s->backoffUntil = mono() + s->backoffMs / 1000;
      } else {
        s->backoffMs = 0;
        s->fails = 0;
      }
      unlock(s);
      continue;
    }
    double rw = rate_wait(s->sent, &s->nsent, urgent ? RATE_URGENT : RATE);
    if (rw > 0) {
      wait_for(s, rw);
      continue;
    }
    lock(s);
    int ng = group(s, i, g);
    for (int k = 0; k < ng; k++)
      s->status[g[k]] = 1;
    unlock(s);
    sent_push(s->sent, &s->nsent);
    double askedAt = mono();
    s->urgentRead = urgent;
    e = fetch_group(s, g, ng);
    s->urgentRead = 0;
    if (s->dead)
      break;
    lock(s);
    if (s->jumpAt >= askedAt)
      prune(s); /* the playhead moved while this was in flight */
    if (e) {
      for (int k = 0; k < ng; k++)
        if (s->status[g[k]] == 1)
          s->status[g[k]] = 0;
      s->fails++;
      if (e == NR_NORANGE || e == NR_HTTP) {
        int have = 0;
        for (int k = 0; k < s->nts; k++)
          have += s->ts[k].n;
        if (!have || s->fails > 6) {
          unlock(s);
          fallback(s, errname(e));
          break;
        }
      }
      int calm = e == NR_BUSY; /* the server asks for calm (429, 5xx): 10 s doubling to 60; else 0.5..8 s (#404: a
                                  read that timed out is asked again soon, the next one often answers at once) */
      s->backoffMs = calm ? fmin(60000, fmax(10000, s->backoffMs * 2)) : fmin(8000, fmax(500, s->backoffMs * 2));
      s->backoffUntil = mono() + s->backoffMs / 1000;
    } else {
      s->fails = 0;
      s->backoffMs = 0;
    }
    check_complete(s);
    unlock(s);
  }
out:
  lock(s);
  if (s->idxKind == MKV_IDX_PENDING && !s->idxJob)
    s->idxKind = MKV_IDX_UNKNOWN; /* (ended before it was known; a link read on its way publishes its own) */
  int last = --s->refs == 0;
  unlock(s);
  if (last)
    session_free(s);
  return NULL;
}

/* ---- the player's side ---- */
MkvSession *mkv_open(const char *url, double startPos, int p2p) {
  return mkv_open_index(url, startPos, p2p, 0);
}
MkvSession *mkv_open_index(const char *url, double startPos, int p2p, int wantIndex) {
  MkvSession *s = calloc(1, sizeof *s);
  if (!s)
    return NULL;
  s->url = strdup(url);
  s->p2p = p2p;
  s->idxWant = wantIndex; /* (before the thread: it reads this) */
  s->pos = startPos > 0 ? startPos : 0;
  s->posAt = mono();
  s->buffered = -1;
  s->sel = -1;
  s->wantN = -1;
  s->refs = 2;
  pthread_mutex_init(&s->mu, NULL);
  pthread_cond_init(&s->cv, NULL);
  if (pthread_create(&s->th, NULL, session_main, s)) {
    s->refs = 1;
    s->state = MKV_FALLBACK;
    s->idxKind = MKV_IDX_UNKNOWN;
    snprintf(s->err, sizeof s->err, "thread");
    return s;
  }
  pthread_detach(s->th);
  return s;
}
void mkv_close(MkvSession *s) {
  if (!s)
    return;
  lock(s);
  s->dead = 1;
  pthread_cond_signal(&s->cv);
  int last = --s->refs == 0;
  unlock(s);
  if (last)
    session_free(s); /* else the thread frees it after its current read */
}
int mkv_state(MkvSession *s) {
  if (!s)
    return MKV_FALLBACK;
  lock(s);
  int v = s->state;
  unlock(s);
  return v;
}
int mkv_first_read(MkvSession *s, long long *size, int *status) {
  if (!s)
    return 0;
  lock(s);
  int have = s->haveFirst;
  if (have) {
    *size = s->firstTotal;
    *status = s->firstSt;
  }
  unlock(s);
  return have;
}
const char *mkv_error(MkvSession *s) {
  return s ? s->err : "none";
}
int mkv_tracks(MkvSession *s, MkvTrack *out, int max) {
  if (!s)
    return 0;
  lock(s);
  int n = 0;
  if (s->listed)
    for (int k = 0; k < s->info.ntr; k++) {
      Track *t = &s->info.tr[k];
      if (t->type != 17)
        continue;
      if (n < max) {
        MkvTrack *o = &out[n];
        memset(o, 0, sizeof *o);
        o->n = t->n;
        snprintf(o->lang, sizeof o->lang, "%s", t->lang);
        snprintf(o->name, sizeof o->name, "%s", t->name);
        snprintf(o->codec, sizeof o->codec, "%s", t->codec);
        o->def = t->def;
        o->forced = t->forced;
        o->sdh = t->sdh;
        o->text = t->kind == 1 || t->kind == 2;
        o->picture = t->kind != 3 ? 0 : s->state != MKV_HARVESTING ? -1 : t->unindexed ? 2 : 1;
      }
      n++;
    }
  unlock(s);
  return n < max ? n : max;
}
void mkv_select(MkvSession *s, int n) {
  if (!s)
    return;
  lock(s);
  if (n != s->wantN)
    s->backoffUntil = 0; /* another track: its lines are asked for now, not after a wait for a failed read */
  s->wantN = n;
  TState *t = n >= 0 ? ts_by_n(s, n) : NULL;
  s->sel = t ? t->tr->num : -1;
  const Track *p = n >= 0 ? pic_track(s, n) : NULL;
  pic_choose(s, p ? p->num : 0);
  pthread_cond_signal(&s->cv);
  unlock(s);
}
void mkv_picture_delay(MkvSession *s, double d) {
  if (!s)
    return;
  lock(s);
  if (d != s->picDelay) {
    s->picDelay = d;
    pthread_cond_signal(&s->cv);
  }
  unlock(s);
}
void mkv_set_pos(MkvSession *s, double t, double buffered) {
  if (!s || !(t >= 0))
    return;
  lock(s);
  int jumped = fabs(t - now_pos(s)) > 20;
  s->moving = t > s->pos && t - s->pos < 5;
  s->pos = t;
  s->posAt = mono();
  s->buffered = buffered >= 0 ? buffered : -1;
  s->bufSaid |= buffered >= 0;
  if (jumped) {
    s->jumpAt = mono();
    s->backoffUntil = 0; /* (#404) the new place is read at once; a read that fails again backs off from where it was */
    s->cur.on = 0;
    s->scanEnd = 0;
    if (s->state == MKV_HARVESTING)
      prune(s);
    pthread_cond_signal(&s->cv);
  }
  unlock(s);
}
/* the audio tracks in the file's order, from the head already read for the subtitles (no read of their own) */
int mkv_audio_tracks(MkvSession *s, MkvAudio *out, int max) {
  if (!s)
    return 0;
  lock(s);
  int n = 0;
  if (s->listed)
    for (int k = 0; k < s->info.ntr && n < max; k++) {
      Track *t = &s->info.tr[k];
      if (t->type != 2)
        continue;
      MkvAudio *o = &out[n];
      memset(o, 0, sizeof *o);
      o->n = n;
      o->num = t->num;
      snprintf(o->lang, sizeof o->lang, "%s", t->lang);
      snprintf(o->name, sizeof o->name, "%s", t->name);
      snprintf(o->codec, sizeof o->codec, "%s", t->codec);
      o->channels = t->channels ? t->channels : 2;
      o->def = t->def;
      n++;
    }
  unlock(s);
  return n;
}
int mkv_dovi(MkvSession *s, int *el) {
  if (!s)
    return -1;
  lock(s);
  int p = -1;
  if (s->listed) {
    p = 0;
    for (int k = 0; k < s->info.ntr; k++)
      if (s->info.tr[k].type == 1) {
        p = s->info.tr[k].dvProfile;
        if (el)
          *el = s->info.tr[k].dvEl;
        break;
      }
  }
  unlock(s);
  return p;
}
int mkv_video_codec(MkvSession *s, char *out, int cap) {
  if (!s || cap <= 0)
    return 0;
  lock(s);
  out[0] = 0;
  if (s->listed)
    for (int k = 0; k < s->info.ntr; k++)
      if (s->info.tr[k].type == 1) {
        snprintf(out, cap, "%s", s->info.tr[k].codec);
        break;
      }
  unlock(s);
  return out[0] != 0;
}
/* HEVC's chroma_format_idc from a track's CodecPrivate: an HEVCDecoderConfigurationRecord (hvcC) is 22 bytes before its
   NAL arrays, byte 0 the version (1) and byte 16 six reserved bits and the chroma format (0 grey, 1 4:2:0, 2 4:2:2, 3
   4:4:4). -1 when the record is not one */
int mkv_hevc_chroma(const unsigned char *hvcc, long n) {
  if (!hvcc || n < 22 || hvcc[0] != 1)
    return -1;
  return hvcc[16] & 3;
}
int mkv_video_chroma(MkvSession *s) {
  if (!s)
    return -1;
  lock(s);
  int c = -1;
  if (s->listed)
    for (int k = 0; k < s->info.ntr; k++)
      if (s->info.tr[k].type == 1) {
        if (!strncmp(s->info.tr[k].codec, "V_MPEGH/ISO/HEVC", 16))
          c = mkv_hevc_chroma((const unsigned char *)s->info.tr[k].priv, s->info.tr[k].privLen);
        break;
      }
  unlock(s);
  return c;
}
/* ---- for the styled renderer ---- */
void mkv_style(MkvSession *s, int n,
               int on) { /* the events of track n kept as they are; the lines read so far are read again with them */
  if (!s)
    return;
  lock(s);
  TState *t = ts_by_n(s, n);
  if (t && t->tr->kind == 2 && t->rawOn != !!on) {
    for (int a = 0; a < t->n; a++) {
      free(t->l[a].t);
      if (t->rawOn)
        free(t->raw[a]);
    }
    for (int i = 0; i < s->nall && s->status; i++)
      if (s->all[i].num == t->tr->num && s->status[i] >= 2) {
        s->status[i] = 0;
        if (s->tries)
          s->tries[i] = 0;
        t->done--;
      } /* (signs with no text were read as empty) */
    t->n = 0;
    if (t->state == 2)
      t->state = 1;
    free(t->raw);
    free(t->rser);
    t->raw = NULL;
    t->rser = NULL;
    t->rawOn = !!on;
    raw_fit(t);
    s->nseen = 0;
    s->nscanned = 0;
    s->cur.on = 0; /* (scanned Clusters: read again too) */
    pthread_cond_signal(&s->cv);
  }
  unlock(s);
}
int mkv_events_since(MkvSession *s, int n, unsigned *cursor, void (*fn)(void *ud, const char *ev, double s, double e),
                     void *ud) {
  if (!s)
    return 0;
  lock(s);
  TState *t = ts_by_n(s, n);
  int k = 0;
  unsigned top = *cursor;
  if (t && t->rawOn)
    for (int a = 0; a < t->n; a++)
      if (t->rser[a] > *cursor && t->raw[a]) {
        fn(ud, t->raw[a], t->l[a].s, t->l[a].e);
        k++;
        if (t->rser[a] > top)
          top = t->rser[a];
      }
  *cursor = top;
  unlock(s);
  return k;
}
char *mkv_track_header(MkvSession *s, int n) {
  if (!s)
    return NULL;
  lock(s);
  TState *t = ts_by_n(s, n);
  char *h = t && t->tr->priv ? strdup((const char *)t->tr->priv) : NULL;
  unlock(s);
  return h;
}
long long mkv_attachments_at(MkvSession *s) {
  if (!s)
    return -1;
  lock(s);
  long long p = s->listed ? s->info.attachPos : -1;
  unlock(s);
  return p;
}
int mkv_index_kind(MkvSession *s) {
  if (!s)
    return MKV_IDX_UNKNOWN;
  lock(s);
  int k = s->idxKind;
  unlock(s);
  return k;
}
int mkv_has_index(MkvSession *s) {
  if (!s)
    return -1;
  lock(s);
  int r = s->listed ? s->info.cuesPos >= 0 : -1;
  unlock(s);
  return r;
}
int mkv_listed(MkvSession *s) {
  if (!s)
    return 0;
  lock(s);
  int l = s->listed;
  unlock(s);
  return l;
}
/* ready: it has lines near the playhead, or everything there has been read (a quiet stretch has none to show) */
int mkv_track_status(MkvSession *s, int n) {
  if (!s)
    return -1;
  lock(s);
  int r = 0;
  TState *t = ts_by_n(s, n);
  const Track *pt = pic_track(s, n);
  if (s->state == MKV_FALLBACK)
    r = -1;
  else if (s->listed && pt)
    r = s->state == MKV_HARVESTING ? pic_status(s, pt) : 0;
  else if (s->listed && !t)
    r = -1; /* not a text track */
  else if (t && s->state == MKV_HARVESTING) {
    double now = now_pos(s), lo = now - BEHIND_S, hi = now + READY_AHEAD_S;
    for (int i = 0; i < t->n && !r; i++)
      if (t->l[i].e >= lo && t->l[i].s <= hi)
        r = 1;
    if (!r && t->scan)
      r = s->scanEnd || (s->cur.on && s->cur.ts > hi);
    else if (!r) {
      int a = 0, z = s->nall;
      while (a < z) {
        int m = (a + z) >> 1;
        if (s->all[m].t < lo)
          a = m + 1;
        else
          z = m;
      }
      r = 1;
      for (int i = a; i < s->nall && s->all[i].t <= hi; i++)
        if (s->all[i].num == t->tr->num && s->status[i] != 2) {
          r = 0;
          break;
        }
    } /* a point read without its line is not covered: the TV keeps drawing there */
  }
  unlock(s);
  return r;
}
int mkv_chapters(MkvSession *s, MkvChapter *out, int max) {
  if (!s)
    return 0;
  lock(s);
  int r = -1;
  if (s->info.haveChapters) {
    r = s->info.nch < max ? s->info.nch : max;
    memcpy(out, s->info.ch, r * sizeof *out);
  } else if (s->state == MKV_FALLBACK)
    r = 0;
  unlock(s);
  return r;
}
int mkv_lines_at(MkvSession *s, int n, double t, MkvLine *out, int max, char *buf, int cap) {
  if (!s)
    return 0;
  lock(s);
  TState *x = ts_by_n(s, n);
  int k = 0, used = 0;
  if (x && x->n) {
    int a = 0, z = x->n;
    while (a < z) {
      int m = (a + z) / 2;
      if (x->l[m].s <= t)
        a = m + 1;
      else
        z = m;
    } /* the first line starting after t */
    int from = a - 1, look = 0;
    for (int i = from; i >= 0 && look < 64 && k < max; i--, look++) {
      Line *l = &x->l[i];
      if (l->e <= t || l->hidden)
        continue;
      int len = (int)strlen(l->t) + 1;
      if (used + len > cap)
        break;
      memcpy(buf + used, l->t, len);
      MkvLine *o = &out[k++];
      o->s = l->s;
      o->e = l->e;
      o->t = buf + used;
      used += len;
      o->an = l->an;
      o->x = l->x;
      o->y = l->y;
      o->color = l->color;
      o->italic = l->italic;
      o->bold = l->bold;
      o->layer = l->layer;
    }
    /* oldest first, the way they appeared */
    for (int i = 0; i < k / 2; i++) {
      MkvLine tmp = out[i];
      out[i] = out[k - 1 - i];
      out[k - 1 - i] = tmp;
    }
  }
  unlock(s);
  return k;
}
/* the lines of track n that show between lo and hi (Auto-sync's reference): copied into out/buf up to max / cap, the
   count of all of them returned (out NULL: only counted) */
int mkv_lines_in(MkvSession *s, int n, double lo, double hi, MkvLine *out, int max, char *buf, int cap) {
  if (!s)
    return 0;
  lock(s);
  TState *x = ts_by_n(s, n);
  int k = 0, used = 0, all = 0;
  if (x && x->n) {
    int a = 0, z = x->n;
    double from = lo - 30;
    while (a < z) {
      int m = (a + z) / 2;
      if (x->l[m].s < from)
        a = m + 1;
      else
        z = m;
    } /* lines rarely stay up 30 s */
    for (int i = a; i < x->n && x->l[i].s < hi; i++) {
      Line *l = &x->l[i];
      if (l->e <= lo || l->hidden)
        continue;
      all++;
      if (!out || k >= max)
        continue;
      int len = (int)strlen(l->t) + 1;
      if (used + len > cap)
        continue;
      memcpy(buf + used, l->t, len);
      MkvLine *o = &out[k++];
      memset(o, 0, sizeof *o);
      o->s = l->s;
      o->e = l->e;
      o->t = buf + used;
      used += len;
    }
  }
  unlock(s);
  return all;
}
