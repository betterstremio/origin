/* A short mutation fuzz of the Matroska reader (mkvsubs.c): two small files (a text track and an ASS track, chapters,
   attachments, a SeekHead naming the Cues, three Clusters with the lines) with bytes changed, cut and inserted are
   served by a stub of the ranged reader and opened as sessions, and every question a player asks of a session is asked,
   while the session's own thread reads. Nothing may crash or overrun (run under AddressSanitizer and UBSan by
   tests/fuzz/run.sh when SB_ASAN is set). Deterministic in what it serves; the threads' timing is not, which is the
   point. */
#include "core/mkvsubs.h"
#include "core/net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- the stub: file number N of this run is served from bufs[N]; the URL carries the number ---- */
#define MAXFILES 1000
static unsigned char *bufs[MAXFILES]; /* (kept to the end: a closed session's thread may still be reading) */
static long lens[MAXFILES];
struct NetRange {
  int strict;
};
NetRange *net_range_new(void) {
  return calloc(1, sizeof(NetRange));
}
void net_range_free(NetRange *r) {
  free(r);
}
void net_range_strict(NetRange *r, int on) {
  r->strict = on;
}
void net_range_follow(NetRange *r, int on) {
  (void)r;
  (void)on;
}
const char *net_range_why(NetRange *r) {
  (void)r;
  return "";
}
const char *net_err(int c) {
  (void)c;
  return "";
}
int net_range_get(NetRange *r, const char *url, long long start, long len, unsigned char **out, long *got,
                  long long *total, int *status, int timeoutMs) {
  (void)r;
  (void)timeoutMs;
  int id = atoi(url + strlen("http://t/"));
  *out = NULL;
  *got = 0;
  if (total)
    *total = lens[id];
  if (status)
    *status = 206;
  if (start < 0 || start >= lens[id] || len <= 0)
    return NR_HTTP;
  long n = start + len > lens[id] ? (long)(lens[id] - start) : len;
  *out = malloc((size_t)n);
  memcpy(*out, bufs[id] + start, (size_t)n);
  *got = n;
  return NR_OK;
}
void plat_thread_background(int level) {
  (void)level;
}

/* ---- building a file ---- */
typedef struct {
  unsigned char *b;
  long n, cap;
} Buf;
static void put(Buf *o, const void *p, long n) {
  if (o->n + n > o->cap) {
    o->cap = (o->n + n) * 2 + 1024;
    o->b = realloc(o->b, (size_t)o->cap);
  }
  memcpy(o->b + o->n, p, (size_t)n);
  o->n += n;
}
static void put_id(Buf *o, unsigned id) {
  unsigned char t[4];
  int l = id > 0xFFFFFF ? 4 : id > 0xFFFF ? 3 : id > 0xFF ? 2 : 1;
  for (int i = 0; i < l; i++)
    t[i] = (unsigned char)(id >> (8 * (l - 1 - i)));
  put(o, t, l);
}
static void put_size(Buf *o, unsigned long long sz) { /* always 8 bytes, so places are known before values */
  unsigned char t[8] = { 0x01 };
  for (int i = 1; i < 8; i++)
    t[i] = (unsigned char)(sz >> (8 * (7 - i)));
  put(o, t, 8);
}
static void el(Buf *o, unsigned id, Buf *body) { /* an element; its body is spent */
  put_id(o, id);
  put_size(o, (unsigned long long)body->n);
  put(o, body->b, body->n);
  free(body->b);
}
static void raw(Buf *o, unsigned id, const void *p, int n) {
  Buf b = { 0 };
  put(&b, p, n);
  el(o, id, &b);
}
static void uint_el(Buf *o, unsigned id, unsigned long long v, int bytes) {
  unsigned char t[8];
  for (int i = 0; i < bytes; i++)
    t[i] = (unsigned char)(v >> (8 * (bytes - 1 - i)));
  raw(o, id, t, bytes);
}
static void str_el(Buf *o, unsigned id, const char *s) {
  raw(o, id, s, (int)strlen(s));
}
static long OFF[4]; /* where Info, Tracks, Chapters and Cues start in the Segment: known from the first pass */
static Buf build_once(int ass) {
  Buf seg = { 0 };
  static const unsigned seek_ids[4] = { 0x1549A966, 0x1654AE6B, 0x1043A770, 0x1C53BB6B };
  Buf sh = { 0 };
  for (int k = 0; k < 4; k++) {
    Buf e = { 0 };
    unsigned char idb[4] = { (unsigned char)(seek_ids[k] >> 24), (unsigned char)(seek_ids[k] >> 16),
                             (unsigned char)(seek_ids[k] >> 8), (unsigned char)seek_ids[k] };
    raw(&e, 0x53AB, idb, 4);
    uint_el(&e, 0x53AC, (unsigned long long)OFF[k], 4);
    el(&sh, 0x4DBB, &e);
  }
  el(&seg, 0x114D9B74, &sh);
  OFF[0] = seg.n;
  Buf info = { 0 };
  uint_el(&info, 0x2AD7B1, 1000000, 4);
  el(&seg, 0x1549A966, &info);
  OFF[1] = seg.n;
  Buf tracks = { 0 };
  for (int k = 0; k < 3; k++) {
    Buf e = { 0 };
    uint_el(&e, 0xD7, (unsigned)k + 1, 1);
    uint_el(&e, 0x83, k == 0 ? 1 : k == 1 ? 17 : 2, 1);
    str_el(&e, 0x86, k == 0 ? "V_MPEGH/ISO/HEVC" : k == 1 ? (ass ? "S_TEXT/ASS" : "S_TEXT/UTF8") : "A_AC3");
    if (k == 1) {
      str_el(&e, 0x22B59C, "eng");
      str_el(&e, 0x536E, "English SDH");
      uint_el(&e, 0x88, 1, 1);
      if (ass)
        str_el(&e, 0x63A2,
               "[Script Info]\nPlayResX: 1920\n[V4+ Styles]\nFormat: Name, Fontname\nStyle: Default,Arial\n[Events]\n"
               "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n");
    }
    if (k == 0) {
      unsigned char dv[24] = { 1, 0, 0x0a, 0x0c };
      raw(&e, 0x4DB0, dv, 24);
    }
    if (k == 2) {
      Buf a = { 0 };
      uint_el(&a, 0x9F, 6, 1);
      el(&e, 0xE1, &a);
      str_el(&e, 0x22B59C, "fre");
    }
    el(&tracks, 0xAE, &e);
  }
  el(&seg, 0x1654AE6B, &tracks);
  OFF[2] = seg.n;
  Buf chapters = { 0 }, edition = { 0 };
  for (int k = 0; k < 3; k++) {
    Buf atom = { 0 }, disp = { 0 };
    uint_el(&atom, 0x91, (unsigned long long)k * 600000000000ULL, 8);
    uint_el(&atom, 0x92, (unsigned long long)k * 1000000000ULL + 1, 8);
    str_el(&disp, 0x85, "Chapter");
    el(&atom, 0x80, &disp);
    el(&edition, 0xB6, &atom);
  }
  el(&chapters, 0x45B9, &edition);
  el(&seg, 0x1043A770, &chapters);
  Buf cues = { 0 };
  for (int c = 0; c < 3; c++) {
    long at = seg.n;
    Buf cl = { 0 };
    uint_el(&cl, 0xE7, (unsigned)c * 60000, 2);
    for (int k = 0; k < 6; k++) {
      unsigned char hdr[4] = { 0x82, 0, (unsigned char)(k * 100), 0 };
      char line[128];
      Buf b = { 0 };
      put(&b, hdr, 4);
      if (ass)
        snprintf(line, sizeof line, "%d,0,Default,,0,0,0,,{\\an8}Line %d\\NTwo", k, k);
      else
        snprintf(line, sizeof line, "<i>Hello %d</i>\nWorld", k);
      put(&b, line, (long)strlen(line));
      if (k & 1) { /* a BlockGroup with a duration */
        Buf g = { 0 };
        put_id(&g, 0xA1);
        put_size(&g, (unsigned long long)b.n);
        put(&g, b.b, b.n);
        free(b.b);
        uint_el(&g, 0x9B, 1500, 2);
        el(&cl, 0xA0, &g);
      } else
        el(&cl, 0xA3, &b);
    }
    el(&seg, 0x1F43B675, &cl);
    Buf point = { 0 }, pos = { 0 };
    uint_el(&point, 0xB3, (unsigned)c * 60000, 2);
    uint_el(&pos, 0xF7, 2, 1);
    uint_el(&pos, 0xF1, (unsigned long long)at, 4);
    el(&point, 0xB7, &pos);
    el(&cues, 0xBB, &point);
  }
  OFF[3] = seg.n;
  el(&seg, 0x1C53BB6B, &cues);
  Buf att = { 0 }, file = { 0 };
  str_el(&file, 0x466E, "font.ttf");
  str_el(&file, 0x4660, "application/x-truetype-font");
  raw(&file, 0x465C, "abcdef", 6);
  el(&att, 0x61A7, &file);
  el(&seg, 0x1941A469, &att);
  Buf f = { 0 }, hdr = { 0 };
  raw(&hdr, 0x4282, "matroska", 8);
  el(&f, 0x1A45DFA3, &hdr);
  el(&f, 0x18538067, &seg);
  return f;
}
static Buf build(int ass) { /* two passes: the SeekHead names places found in the first */
  Buf first = build_once(ass);
  free(first.b);
  return build_once(ass);
}

/* ---- the fuzz ---- */
static unsigned long long rs;
static unsigned rnd(void) {
  rs = rs * 6364136223846793005ULL + 1442695040888963407ULL;
  return (unsigned)(rs >> 33);
}
static void nop(void *ud, const char *ev, double s, double e) {
  (void)ud;
  (void)ev;
  (void)s;
  (void)e;
}
int main(int argc, char **argv) {
  int iters = argc > 1 ? atoi(argv[1]) : 100;
  rs = argc > 2 ? (unsigned long long)atoll(argv[2]) : 1;
  if (iters > MAXFILES)
    iters = MAXFILES;
  Buf seed[2] = { build(0), build(1) };
  for (int it = 0; it < iters; it++) {
    Buf s = seed[rnd() & 1];
    long n = s.n;
    unsigned char *b = malloc((size_t)n + 16);
    memcpy(b, s.b, (size_t)n);
    for (int muts = (int)(rnd() % 8); muts--;) {
      switch (rnd() % 5) {
      case 0: /* a byte */
        b[rnd() % (unsigned)n] = (unsigned char)rnd();
        break;
      case 1: /* a bit */
        b[rnd() % (unsigned)n] ^= (unsigned char)(1 << (rnd() % 8));
        break;
      case 2: /* cut short */
        n = (long)(rnd() % (unsigned)n) + 1;
        break;
      case 3: { /* a size or an ID made huge or zero, near the start where the structure is */
        long p = (long)(rnd() % (unsigned)(n > 400 ? 400 : n));
        b[p] = rnd() & 1 ? 0xFF : 0;
      } break;
      default: { /* a piece taken out */
        long p = (long)(rnd() % (unsigned)n), l = (long)(rnd() % 64);
        if (p + l > n)
          l = n - p;
        memmove(b + p, b + p + l, (size_t)(n - p - l));
        n -= l;
        if (n < 1)
          n = 1;
      }
      }
    }
    bufs[it] = b;
    lens[it] = n;
    char url[64];
    snprintf(url, sizeof url, "http://t/%d.mkv", it);
    MkvSession *m = mkv_open(url, (rnd() % 100) / 2.0, 0);
    mkv_select(m, 0);
    for (int w = 0; w < 25; w++) {
      struct timespec ts = { 0, 2000000 };
      nanosleep(&ts, NULL);
      mkv_set_pos(m, (rnd() % 200) / 2.0, -1);
      MkvTrack tr[16];
      MkvAudio au[8];
      MkvChapter ch[32];
      MkvLine ln[32];
      char text[8192], codec[64];
      int el = 0;
      mkv_tracks(m, tr, 16);
      mkv_audio_tracks(m, au, 8);
      mkv_chapters(m, ch, 32);
      mkv_lines_at(m, 0, 10.0, ln, 32, text, sizeof text);
      mkv_lines_in(m, 0, 0, 200, ln, 32, text, sizeof text);
      mkv_video_codec(m, codec, sizeof codec);
      mkv_dovi(m, &el);
      mkv_track_status(m, 0);
      if (w == 5)
        mkv_style(m, 0, 1);
      unsigned cursor = 0;
      mkv_events_since(m, 0, &cursor, nop, NULL);
      free(mkv_track_header(m, 0));
      mkv_attachments_at(m);
    }
    mkv_close(m);
  }
  struct timespec ts = { 1, 0 }; /* (the last sessions' threads finish while their files are still there) */
  nanosleep(&ts, NULL);
  printf("mkv fuzz: %d files, no crash\n", iters);
  return 0;
}
