/* Styled ASS / SSA subtitles through libass.

   The thread: feeds libass the script header once and each event once (as the subtitle reader brings them), and renders
   only when what shows changes: at the next event start or end, after a seek, a new event that shows now, a new size;
   while an event with an animation (\t, \move, \k, \fad) shows, at the picture's rate, halved while a render takes over
   20 ms (down to a quarter). Renders above 100 ms for 3 s straight give up, not counting the 5 s after opening or a
   seek while libass's caches fill: the lines are drawn plain again (asssubs_too_slow). The blurs run in NEON on ARM
   TVs (c/blur_template.h). A finished
   frame is handed over whole: its pieces copied tight (8-bit alpha, colour, place), or, when libass says only the
   places moved, just the places.

   The main thread: puts a new frame's pieces in the atlas (pieces over 1000 px are cut in tiles), keeps them while the
   frame shows and draws one tinted quad each. Nothing runs while no styled track is open.

   Fonts: the file's own (its Matroska attachments: those the script names, each in use as soon as it is read, at most
   an eighth of the memory free and 32 MB), else the bundled Onest (Noto Sans Arabic for Arabic, Persian and Urdu
   tracks) for every family the script names. No system fonts are ever scanned. libass's caches are kept small (the
   weakest TVs have 512 MB). */
#include "ui/asssubs.h"
#include "ui/atlas.h"
#include "ui/gfx.h"
#include "core/fontnames.h"
#include "core/net.h"
#include "platform/plat.h"
#include "platform/mem.h"
#include "libass/ass.h"
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <time.h>
#include <stdarg.h>

#define TILE 1000
static volatile double assRenderMs; /* the renders' running average, for Stats for nerds */
double asssubs_render_ms(void) {
  return assRenderMs;
}

typedef struct {
  int x, y, w, h;
  uint32_t color;
  unsigned char *bm;
} Piece; /* bm: w*h alpha, tight */
typedef struct {
  Piece *p;
  int n, posOnly;
  int fw, fh;
} Frame;
typedef struct Inst {
  pthread_t th;
  pthread_mutex_t mu;
  pthread_cond_t cv;
  int dead;
  MkvSession *mkv;
  int track;
  char url[4096], lang[16];
  /* from the main thread (under mu) */
  double t, tAt;
  int playing;
  double fps;
  unsigned gen;
  int fw, fh, vw, vh;
  float vx, vy, vww, vhh, scale, raise;
  /* to it */
  Frame *pending;
  int slow, fail;
} Inst;
static Inst *cur; /* the open one (main thread) */
static struct {
  Piece *p;
  int n;
  AtlasSlot *s;
  int *ns;
  int fw, fh;
} shown; /* the frame on screen: its pieces and their atlas slots (several per tiled piece) */
static int failSaid;

static double wall(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
static void frame_free(Frame *f) {
  if (!f)
    return;
  if (!f->posOnly)
    for (int i = 0; i < f->n; i++)
      free(f->p[i].bm);
  free(f->p);
  free(f);
}

/* ---- the file's fonts: its Attachments element, file by file, fonts only, within the cap ---- */
static int ebml_id(const unsigned char *b, int n, int o, unsigned *id) {
  if (o >= n)
    return 0;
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
static int ebml_size(const unsigned char *b, int n, int o, long long *sz) {
  if (o >= n)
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
  for (int i = 1; i < l; i++)
    v = v * 256 + b[o + i];
  *sz = v;
  return l;
}
static int is_font(const char *name, const char *mime) {
  const char *e = strrchr(name, '.');
  return strstr(mime, "font") || strstr(mime, "truetype") || strstr(mime, "opentype") ||
         (e && (!strcasecmp(e, ".ttf") || !strcasecmp(e, ".otf") || !strcasecmp(e, ".ttc")));
}
/* The film's fonts are looked through and read by a thread of their own. A film can bring hundreds of megabytes of them
   for all its languages: only the ones this script names are read whole, and each goes to libass, which is the
   renderer's alone, as soon as it is in. The thread stays, for a font a later line names */
#define FONT_SMALL (512l << 10)
#define FONT_READ (1l << 20) /* small ones are read many at a time: an answer costs more than their bytes */
#define FONT_NEAR (256l << 10)
#define FONT_LARGE (2l << 20) /* a larger one that is asked for waits until all the small ones are looked at */
typedef struct {
  long long at;
  long len;
  char *names; /* core/fontnames.h; NULL: not known, it is taken like one that is asked for */
  int taken;
  char file[256];
} FilmFont;
typedef struct {
  Inst *A;
  long long at;
  pthread_t th;
  int on; /* the thread is there */
  /* under A->mu */
  pthread_cond_t cv; /* the thread waits here for another font to be asked for */
  int stop;
  char *asked; /* the names of the script's fonts so far (core/fontnames.h) */
  struct FontFile {
    char name[256];
    unsigned char *d;
    int len;
  } *f; /* read, for the renderer to take */
  int n;
} FontLoad;
static int font_stop(FontLoad *L) {
  pthread_mutex_lock(&L->A->mu);
  int d = L->A->dead || L->stop;
  pthread_mutex_unlock(&L->A->mu);
  return d;
}
static int font_keep(struct FontFile **f, int *n, const char *name, unsigned char *d, int len) {
  struct FontFile *g = realloc(*f, (size_t)(*n + 1) * sizeof *g);
  if (!g)
    return 0;
  *f = g;
  g += (*n)++;
  snprintf(g->name, sizeof g->name, "%s", name);
  g->d = d;
  g->len = len;
  return 1;
}
typedef struct {
  FontLoad *L;
  NetRange *r;
  unsigned char *b; /* the part of the file read last */
  long long at;
  long n;
  long long p, end; /* the next AttachedFile, the element's end */
  int small; /* the one before was a small one: the next few likely are too */
  FilmFont *all;
  int count;
  struct FontFile *f; /* read, not given to the renderer yet */
  int nf;
  long long used, cap;
  int fonts, lost, over; /* taken; could not be read; did not fit */
} FontWalk;
/* what is read goes to the renderer before the thread waits for the network again */
static void fonts_hand(FontWalk *w) {
  if (!w->nf)
    return;
  FontLoad *L = w->L;
  pthread_mutex_lock(&L->A->mu);
  for (int i = 0; i < w->nf; i++)
    if (!font_keep(&L->f, &L->n, w->f[i].name, w->f[i].d, w->f[i].len))
      free(w->f[i].d);
  pthread_cond_signal(&L->A->cv);
  pthread_mutex_unlock(&L->A->mu);
  free(w->f);
  w->f = NULL;
  w->nf = 0;
}
static const unsigned char *held(const FontWalk *w, long long at, long n) {
  return w->b && at >= w->at && at + n <= w->at + w->n ? w->b + (at - w->at) : NULL;
}
/* n bytes of the file, malloc'd; NULL when they cannot be had */
static unsigned char *font_read(FontWalk *w, long long at, long n) {
  unsigned char *b = NULL;
  long got = 0;
  long long total;
  int st;
  if (net_range_get(w->r, w->L->A->url, at, n, &b, &got, &total, &st, 15000) == NR_OK && got == n)
    return b;
  free(b); /* (what came before the time was up) */
  return NULL;
}
/* n bytes of the file, good until the next read; `more`: how many to read when they are not held */
static const unsigned char *font_bytes(FontWalk *w, long long at, long n, long more) {
  const unsigned char *b = held(w, at, n);
  if (b)
    return b;
  fonts_hand(w);
  if (more < n)
    more = n;
  if (more > w->end - at)
    more = (long)(w->end - at);
  if (more < n)
    return NULL;
  free(w->b);
  w->b = font_read(w, at, more);
  w->at = at;
  w->n = w->b ? more : 0;
  return w->b;
}
typedef struct {
  FontWalk *w;
  const FilmFont *f;
} OneFont;
static const unsigned char *one_font(void *ud, long at, long n) {
  OneFont *o = ud;
  if (at < 0 || n < 0 || at > o->f->len || n > o->f->len - at)
    return NULL;
  /* (a large one often has its names at its end: the head of the file after it comes with them) */
  long long more = o->w->p + 4096 - (o->f->at + at);
  return font_bytes(o->w, o->f->at + at, n, more <= FONT_NEAR ? (long)more : 0);
}
/* the next AttachedFile: its head (name, type, then its data) and, for a font, its names. 0 at the end */
static int font_next(FontWalk *w) {
  if (w->p >= w->end || font_stop(w->L))
    return 0;
  long n = w->end - w->p < 4096 ? (long)(w->end - w->p) : 4096;
  const unsigned char *b = font_bytes(w, w->p, n, w->small ? FONT_READ : n);
  unsigned id;
  long long sz;
  int al = b ? ebml_id(b, (int)n, 0, &id) : 0, as = al ? ebml_size(b, (int)n, al, &sz) : 0;
  if (!al || !as || sz < 0 || sz > w->end - w->p - al - as)
    return 0;
  long long from = w->p, next = from + al + as + sz;
  char mime[96] = "";
  FilmFont f = { 0 };
  if (id == 0x61A7)
    for (int o = al + as; o < n;) {
      unsigned cid;
      long long cs;
      int cl = ebml_id(b, (int)n, o, &cid), csl = cl ? ebml_size(b, (int)n, o + cl, &cs) : 0;
      if (!cl || !csl)
        break;
      int d = o + cl + csl;
      if (cid == 0x465C) {
        if (cs > 0 && cs <= INT_MAX && cs <= next - from - d) { /* (how much is loaded: font_take) */
          f.at = from + d;
          f.len = (long)cs;
        }
        break;
      }
      if (cs > n - d)
        break;
      if (cid == 0x466E)
        snprintf(f.file, sizeof f.file, "%.*s", (int)(cs < 255 ? cs : 255), b + d);
      else if (cid == 0x4660)
        snprintf(mime, sizeof mime, "%.*s", (int)(cs < 95 ? cs : 95), b + d);
      o = d + (int)cs;
    }
  w->p = next;
  w->small = next - from <= FONT_SMALL;
  if (!f.len || !is_font(f.file, mime))
    return 1;
  if (w->small && !font_bytes(w, from, (long)(next - from), FONT_READ)) {
    w->lost++;
    return !font_stop(w->L);
  }
  if (w->count % 32 == 0) {
    FilmFont *all = realloc(w->all, (size_t)(w->count + 32) * sizeof *all);
    if (!all)
      return 0;
    w->all = all;
  }
  OneFont one = { w, &f };
  f.names = font_names(one_font, &one, f.len);
  w->all[w->count++] = f;
  return 1;
}
static int font_asked(const FilmFont *f, const char *asked) {
  if (!f->names)
    return 1;
  for (const char *a = asked; a && *a; a += strcspn(a, "\n") + 1)
    if (font_listed(f->names, a, strcspn(a, "\n")))
      return 1;
  return 0;
}
static void font_take(FontWalk *w, FilmFont *f) {
  f->taken = 1;
  if (w->used + f->len > w->cap) {
    w->over++;
    return;
  }
  const unsigned char *b = held(w, f->at, f->len);
  unsigned char *d = NULL;
  if (b) {
    if ((d = malloc((size_t)f->len)))
      memcpy(d, b, (size_t)f->len);
  } else {
    fonts_hand(w);
    d = font_read(w, f->at, f->len);
  }
  if (d && font_keep(&w->f, &w->nf, f->file, d, (int)f->len)) {
    w->used += f->len;
    w->fonts++;
  } else {
    free(d);
    w->lost++;
  }
}
static void read_fonts(FontLoad *L) {
  FontWalk w = { .L = L, .small = 1, .cap = 32ll << 20 };
  int fm = plat_mem_free_mb();
  if (fm > 0 && (long long)fm * (1 << 20) / 8 < w.cap)
    w.cap = (long long)fm * (1 << 20) / 8;
  if (!(w.r = net_range_new()))
    return;
  unsigned id;
  long long sz;
  w.end = L->at + 16;
  const unsigned char *b = font_bytes(&w, L->at, 16, 16);
  int il = b ? ebml_id(b, 16, 0, &id) : 0, sl = il ? ebml_size(b, 16, il, &sz) : 0;
  int more = il && sl && id == 0x1941A469;
  if (more) {
    w.p = L->at + il + sl;
    w.end = w.p + sz;
  }
  char *asked = NULL;
  int said = -1, looked = 0; /* looked: how many of the known ones were held against `asked` */
  while (!font_stop(L)) {
    pthread_mutex_lock(&L->A->mu);
    if (L->asked && (!asked || strlen(asked) != strlen(L->asked))) { /* (it only grows) */
      free(asked);
      asked = strdup(L->asked);
      looked = 0;
    }
    pthread_mutex_unlock(&L->A->mu);
    if (looked < w.count) {
      FilmFont *f = &w.all[looked++];
      if (!f->taken && !(more && f->len > FONT_LARGE) && font_asked(f, asked))
        font_take(&w, f);
      continue;
    }
    if (more) {
      if (!(more = font_next(&w)))
        looked = 0; /* (the large ones wait for this: none keeps a small one after it waiting) */
      continue;
    }
    fonts_hand(&w);
    free(w.b); /* (nothing to read for a while, maybe never again) */
    w.b = NULL;
    if (said != w.fonts + w.lost + w.over) {
      said = w.fonts + w.lost + w.over;
      fprintf(stderr, "[ass] %d of the file's %d font(s) taken, %.1f MB (at most %.0f MB here)%s%s\n", w.fonts, w.count,
              w.used / 1048576.0, w.cap / 1048576.0, w.lost ? ", some could not be read" : "",
              w.over ? ", some did not fit" : "");
    }
    pthread_mutex_lock(&L->A->mu);
    if (!L->stop && !L->A->dead && (L->asked ? strlen(L->asked) : 0) == (asked ? strlen(asked) : 0))
      pthread_cond_wait(&L->cv, &L->A->mu);
    pthread_mutex_unlock(&L->A->mu);
  }
  for (int i = 0; i < w.nf; i++)
    free(w.f[i].d);
  for (int i = 0; i < w.count; i++)
    free(w.all[i].names);
  free(w.f);
  free(w.all);
  free(w.b);
  free(asked);
  net_range_free(w.r);
}
static void *font_thread(void *arg) {
  FontLoad *L = arg;
  plat_thread_background(5);
  read_fonts(L);
  return NULL;
}
/* the fonts read since the last time, given to libass; how many */
static int fonts_give(FontLoad *L, ASS_Library *lib) {
  pthread_mutex_lock(&L->A->mu);
  struct FontFile *f = L->f;
  int n = L->n;
  L->f = NULL;
  L->n = 0;
  pthread_mutex_unlock(&L->A->mu);
  for (int i = 0; i < n; i++) {
    if (lib) {
      fprintf(stderr, "[ass] from the file: %s\n", f[i].name);
      ass_add_font(lib, f[i].name, (char *)f[i].d, f[i].len);
    }
    free(f[i].d); /* (libass keeps its own copy) */
  }
  free(f);
  return n;
}
/* the thread's end (after the read it is at) */
static void fonts_end(FontLoad *L) {
  if (L->on) {
    pthread_mutex_lock(&L->A->mu);
    L->stop = 1;
    pthread_cond_signal(&L->cv);
    pthread_mutex_unlock(&L->A->mu);
    pthread_join(L->th, NULL);
    L->on = 0;
  }
  fonts_give(L, NULL);
  free(L->asked);
  L->asked = NULL;
  pthread_cond_destroy(&L->cv);
}
/* (A->mu held) the script names another font: the thread looks again */
static void fonts_ask(FontLoad *L, int added) {
  if (added)
    pthread_cond_signal(&L->cv);
}
static void styles_ask(FontLoad *L, const ASS_Track *tr) {
  int added = 0;
  for (int i = 0; i < tr->n_styles; i++)
    if (tr->styles[i].FontName)
      added += font_ask(&L->asked, tr->styles[i].FontName, strlen(tr->styles[i].FontName));
  fonts_ask(L, added);
}

/* ---- the thread ---- */

/* ---- the thread ---- */
static void ass_log(int level, const char *fmt, va_list va, void *ud) {
  (void)ud;
  if (level > 2)
    return;
  char b[256];
  vsnprintf(b, sizeof b, fmt, va);
  fprintf(stderr, "[ass] libass: %s\n", b);
} /* errors and warnings only */
typedef struct {
  ASS_Track *tr;
  FontLoad *fonts;
} Feed;
static void feed(void *ud, const char *ev, double s, double e) {
  Feed *f = ud;
  if (getenv("SB_ASS_EVLOG"))
    fprintf(stderr, "[ass] event %.2f-%.2f %.60s\n", s, e, ev);
  fonts_ask(f->fonts, font_ask_line(&f->fonts->asked, ev));
  ass_process_chunk(f->tr, (char *)ev, (int)strlen(ev), (long long)llround(s * 1000),
                    (long long)llround((e - s) * 1000));
}
/* the next moment what shows can change (an event starting or ending), and whether an animated one shows now */
/* an event animates now: \t, \move and karaoke over its whole time, a plain \fad(in,out) only while it fades (the rest
   of it is still: the fade's end and the fade-out's start count as changes) */
static int animates(const ASS_Event *e, long long now, long long *edge) {
  const char *x = e->Text;
  if (!x)
    return 0;
  if (strstr(x, "\\t(") || strstr(x, "\\move") || strstr(x, "\\k") || strstr(x, "\\K") || strstr(x, "\\fade("))
    return 1;
  const char *f = strstr(x, "\\fad(");
  if (!f)
    return 0;
  int a = 0, b = 0;
  if (sscanf(f + 5, "%d , %d", &a, &b) < 1 && sscanf(f + 5, "%d,%d", &a, &b) < 1)
    return 1;
  long long in = e->Start + a, out = e->Start + e->Duration - b;
  if (now < in || now >= out)
    return 1;
  *edge = in > now ? in : out;
  return 0;
}
static long long next_change(ASS_Track *t, long long now, int *anim) {
  long long nx = -1;
  *anim = 0;
  for (int i = 0; i < t->n_events; i++) {
    ASS_Event *e = &t->events[i];
    long long s = e->Start, en = e->Start + e->Duration;
    if (s > now) {
      if (nx < 0 || s < nx)
        nx = s;
    } else if (en > now) {
      long long edge = -1;
      if (nx < 0 || en < nx)
        nx = en;
      if (!*anim && animates(e, now, &edge))
        *anim = 1;
      if (edge > now && edge < nx)
        nx = edge;
    }
  }
  return nx;
}
static void *run(void *arg) {
  Inst *A = arg;
  FontLoad fonts = { .A = A };
  pthread_cond_init(&fonts.cv, NULL);
  plat_thread_background(5); /* (below the drawing and the file reader: at normal priority its heavy renders kept the
                                reader of the lines it draws waiting). Not batch: its frames are timed, see the slow-frame fallback */
  char font[1200], fam[32];
  int ar = !strncasecmp(A->lang, "ar", 2) || !strncasecmp(A->lang, "fa", 2) || !strncasecmp(A->lang, "per", 3) ||
           !strncasecmp(A->lang, "ur", 2);
  snprintf(font, sizeof font, "%s/fonts/%s", plat_asset_dir(), ar ? "NotoSansArabic.ttf" : "OnestVariable.ttf");
  snprintf(fam, sizeof fam, "%s", ar ? "Noto Sans Arabic" : "Onest");
  ASS_Library *lib = ass_library_init();
  if (lib)
    ass_set_message_cb(lib, ass_log, NULL);
  ASS_Renderer *rd = lib ? ass_renderer_init(lib) : NULL;
  ASS_Track *tr = lib ? ass_new_track(lib) : NULL;
  if (!rd || !tr) {
    fprintf(stderr, "[ass] libass would not start\n");
    pthread_mutex_lock(&A->mu);
    A->fail = 1;
    pthread_mutex_unlock(&A->mu);
    goto out;
  }
  Feed events = { tr, &fonts };
  ass_set_cache_limits(rd, 800, 12);
  ass_set_hinting(rd, ASS_HINTING_NONE);
  ass_set_shaper(rd, ASS_SHAPING_COMPLEX);
  int fontsAsked = 0;
  long long attach = -1;
  unsigned cursor = 0, gen = ~0u;
  int haveHeader = 0, captions = 0, fw = 0, fh = 0, vw = 0, vh = 0;
  float scale = 0, lastX = 0, lastY = 0, lastW = 0, lastH = 0, lastRaise = 0;
  long long nextAt = -1, lastNow = -1;
  int anim = 0;
  double slowSince = 0, warmAt = wall();
  unsigned warmGen = ~0u;
  int level = 0;
  struct {
    int n, frames;
    double sum, max, at;
  } stat = { 0, 0, 0, 0, wall() }; /* a line in the log every 30 s while it renders */
  for (;;) {
    pthread_mutex_lock(&A->mu);
    if (A->dead) {
      pthread_mutex_unlock(&A->mu);
      break;
    }
    double t = A->t + (A->playing ? wall() - A->tAt : 0), fps = A->fps > 1 ? A->fps : 24;
    int playing = A->playing;
    unsigned g = A->gen;
    int nfw = A->fw, nfh = A->fh, nvw = A->vw, nvh = A->vh;
    float nsc = A->scale, vx = A->vx, vy = A->vy, vww = A->vww, vhh = A->vhh, nraise = A->raise;
    int fed = 0;
    if (!haveHeader && mkv_listed(A->mkv)) {
      mkv_style(A->mkv, A->track, 1);
      char *h = mkv_track_header(A->mkv, A->track);
      if (h) {
        ass_process_codec_private(tr, h, (int)strlen(h));
        captions = strstr(h, "; Script generated by FFmpeg") != NULL;
        free(h);
      }
      styles_ask(&fonts, tr);
      haveHeader = 1;
      attach = mkv_attachments_at(A->mkv);
    }
    if (haveHeader)
      fed = mkv_events_since(A->mkv, A->track, &cursor, feed, &events); /* (under the reader's own lock, quick) */
    int fontsIn = fonts.n > 0;
    pthread_mutex_unlock(&A->mu);
    if (!haveHeader || nfw <= 0) {
      pthread_mutex_lock(&A->mu);
      if (!A->dead) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 200000000;
        if (ts.tv_nsec >= 1000000000) {
          ts.tv_sec++;
          ts.tv_nsec -= 1000000000;
        }
        pthread_cond_timedwait(&A->cv, &A->mu, &ts);
      }
      pthread_mutex_unlock(&A->mu);
      continue;
    }
    if (!fontsAsked) {
      fontsAsked = 1;
      ass_set_fonts(rd, font, fam, ASS_FONTPROVIDER_NONE, NULL, 0); /* first lines in the bundled font at once */
      fonts.at = attach;
      fonts.on = attach >= 0 && !pthread_create(&fonts.th, NULL, font_thread, &fonts);
    }
    if (fontsIn && fonts_give(&fonts, lib)) {
      ass_set_fonts(rd, font, fam, ASS_FONTPROVIDER_NONE, NULL, 1);
      gen = ~0u;
    }
    int resized = nfw != fw || nfh != fh || nvw != vw || nvh != vh || nsc != scale || vx != lastX || vy != lastY ||
                  vww != lastW || vhh != lastH || nraise != lastRaise;
    if (resized) {
      fw = nfw;
      fh = nfh;
      vw = nvw;
      vh = nvh;
      scale = nsc;
      ass_set_frame_size(rd, fw, fh);
      if (vw > 0 && vh > 0)
        ass_set_storage_size(rd, vw, vh);
      /* the picture's own rectangle inside the frame: the script is laid out over it */
      lastX = vx;
      lastY = vy;
      lastW = vww;
      lastH = vhh;
      lastRaise = nraise;
      if (captions && (vx < 0 || vy < 0 || vx + vww > fw || vy + vhh > fh)) {
        /* closed captions that FFmpeg wrote as this format: every line has a place, and they are the words said. They
           go over what shows of the picture, or the lowest line would leave the screen with it */
        float r = fminf(vx + vww, fw), b = fminf(vy + vhh, fh);
        vx = fmaxf(vx, 0);
        vy = fmaxf(vy, 0);
        vww = r - vx;
        vhh = b - vy;
        ass_set_storage_size(rd, (int)vww, (int)vhh); /* (the letters in their own width) */
      }
      int l = (int)floorf(vx), tp = (int)floorf(vy), rr = fw - (int)floorf(vx + vww), bb = fh - (int)floorf(vy + vhh);
      ass_set_margins(rd, tp, bb, l, rr);
      /* Fill and Zoom: the picture is larger than the screen (margins below 0). What the script places goes with it,
         the words said stay on the screen, in the size they have with the whole picture */
      ass_set_use_margins(rd, tp < 0 || bb < 0 || l < 0 || rr < 0);
      ass_set_font_scale(rd, scale > 0 ? scale : 1);
      ass_set_line_position(rd, nraise); /* the viewer's subtitle position: lines the script does not place itself */
    }
    long long now = llround(t * 1000);
    int jumped = lastNow >= 0 && now < lastNow - 50; /* (seeks come as a new gen) */
    int force = g != gen || resized || jumped || lastNow < 0, need;
    if (force || fed)
      need = 1; /* (a new event may show now) */
    else if (!playing)
      need = 0;
    else if (anim)
      need = now >= lastNow + ((long long)(1000 / fps) << level) - 2; /* an animation: the picture's rate */
    else
      need = nextAt >= 0 && now >= nextAt; /* the next start or end */
    if (need) {
      int changed = 0;
      double t0 = wall();
      ASS_Image *im = ass_render_frame(rd, tr, now, &changed);
      {
        static int slowDev = -1;
        if (slowDev < 0)
          slowDev = getenv("SB_ASS_SLOW") ? atoi(getenv("SB_ASS_SLOW")) : 0;
        if (slowDev) {
          struct timespec z = { 0, slowDev * 1000000L };
          nanosleep(&z, NULL);
        }
      } /* development: SB_ASS_SLOW=<ms> per render */
      double ms = (wall() - t0) * 1000;
      if (g != gen || resized)
        changed = 2;
      gen = g;
      lastNow = now;
      nextAt = next_change(tr, now, &anim);
      if (changed) {
        Frame *f = calloc(1, sizeof *f);
        int cnt = 0;
        for (ASS_Image *i = im; i; i = i->next)
          if (i->w > 0 && i->h > 0)
            cnt++;
        f->p = calloc(cnt ? cnt : 1, sizeof *f->p);
        f->posOnly = changed == 1;
        f->fw = fw;
        f->fh = fh;
        for (ASS_Image *i = im; i; i = i->next) {
          if (i->w <= 0 || i->h <= 0)
            continue;
          Piece *p = &f->p[f->n++];
          p->x = i->dst_x;
          p->y = i->dst_y;
          p->w = i->w;
          p->h = i->h;
          p->color = i->color;
          if (!f->posOnly) {
            p->bm = malloc((size_t)i->w * i->h);
            if (p->bm)
              for (int y = 0; y < i->h; y++)
                memcpy(p->bm + (size_t)y * i->w, i->bitmap + (size_t)y * i->stride, i->w);
          }
        }
        pthread_mutex_lock(&A->mu);
        if (A->pending && A->pending->posOnly == 0 &&
            f->posOnly) { /* the last whole frame was not taken yet: its places move, it stays whole */
          if (A->pending->n == f->n)
            for (int i = 0; i < f->n; i++) {
              A->pending->p[i].x = f->p[i].x;
              A->pending->p[i].y = f->p[i].y;
            }
          frame_free(f);
        } else {
          frame_free(A->pending);
          A->pending = f;
        }
        pthread_mutex_unlock(&A->mu);
      }
      {
        double rm = (wall() - t0) * 1000;
        assRenderMs = assRenderMs > 0 ? assRenderMs * 0.9 + rm * 0.1 : rm;
      } /* (Stats for nerds) */
      stat.n++;
      stat.sum += (wall() - t0) * 1000;
      if ((wall() - t0) * 1000 > stat.max)
        stat.max = (wall() - t0) * 1000;
      if (changed)
        stat.frames++;
      if (wall() - stat.at > (getenv("SB_ASS_NOFAIL") ? 10 : 30) && stat.n) {
        fprintf(stderr,
                "[ass] %d renders (%d changed) in %.0f s: %.1f ms on average, %.1f at most, %d events, rate 1/%d\n",
                stat.n, stat.frames, wall() - stat.at, stat.sum / stat.n, stat.max, tr->n_events, 1 << level);
        stat.n = stat.frames = 0;
        stat.sum = stat.max = 0;
        stat.at = wall();
      }
      if (anim && ms > 20 && level < 2)
        level++;
      else if (!anim || ms < 8)
        level = 0; /* half the rate while renders are slow */
      {
        static int keep = -1;
        if (keep < 0)
          keep = getenv("SB_ASS_NOFAIL") != NULL;
        if (keep)
          ms = 0;
      } /* (development: measuring, never giving up) */
      if (g != warmGen) {
        warmGen = g;
        warmAt = wall();
      } /* (a seek or a new size: its caches warm up again) */
      if (ms > 100 && wall() - warmAt > 5) {
        if (!slowSince)
          slowSince = wall();
        else if (wall() - slowSince > 3) {
          fprintf(stderr, "[ass] renders over 100 ms for 3 s: plain lines from now on\n");
          pthread_mutex_lock(&A->mu);
          A->fail = 1;
          pthread_mutex_unlock(&A->mu);
          break;
        }
      } else
        slowSince = 0;
    }
    /* sleep until the next change (or the next animation step), a new event, or a nudge from the main thread */
    double wait = 0.25;
    if (playing) {
      long long due = anim ? lastNow + ((long long)(1000 / fps) << level) : nextAt;
      if (due >= 0) {
        double w = (due - now) / 1000.0 + 0.0005;
        if (w < wait)
          wait = w;
      }
    }
    if (!need && wait < 0.002)
      wait = 0.002; /* (never a spin while the moment comes) */
    if (wait > 0.001) {
      pthread_mutex_lock(&A->mu);
      if (!A->dead && A->gen == gen && !fonts.n) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        long long ns = ts.tv_nsec + (long long)(wait * 1e9);
        ts.tv_sec += ns / 1000000000;
        ts.tv_nsec = ns % 1000000000;
        pthread_cond_timedwait(&A->cv, &A->mu, &ts);
      }
      pthread_mutex_unlock(&A->mu);
    }
  }
out:
  fonts_end(&fonts);
  if (tr)
    ass_free_track(tr);
  if (rd)
    ass_renderer_done(rd);
  if (lib)
    ass_library_done(lib);
  pthread_mutex_lock(&A->mu);
  int gone = A->dead;
  pthread_mutex_unlock(&A->mu);
  if (gone) {
    frame_free(A->pending);
    pthread_mutex_destroy(&A->mu);
    pthread_cond_destroy(&A->cv);
    free(A);
  } /* (else the main thread frees it when it closes) */
  else {
    pthread_mutex_lock(&A->mu);
    A->dead = 2;
    pthread_mutex_unlock(&A->mu);
  }
  return NULL;
}

/* ---- the main thread ---- */
static void shown_clear(void) {
  for (int i = 0; i < shown.n; i++) {
    for (int k = 0; k < shown.ns[i]; k++)
      atlas_release(&shown.s[i * 4 + k]);
    free(shown.p[i].bm);
  }
  free(shown.p);
  free(shown.s);
  free(shown.ns);
  memset(&shown, 0, sizeof shown);
}
static void
upload(int i) { /* a piece into the atlas: whole, or as tiles of up to TILE px (at most 2x2: bigger is cut short) */
  Piece *p = &shown.p[i];
  shown.ns[i] = 0;
  if (!p->bm)
    return;
  int tx = (p->w + TILE - 1) / TILE, ty = (p->h + TILE - 1) / TILE;
  if (tx > 2)
    tx = 2;
  if (ty > 2)
    ty = 2;
  for (int y = 0; y < ty; y++)
    for (int x = 0; x < tx; x++) {
      int w = p->w - x * TILE, h = p->h - y * TILE;
      if (w > TILE)
        w = TILE;
      if (h > TILE)
        h = TILE;
      if (w <= 0 || h <= 0)
        continue;
      unsigned char *b = p->bm;
      unsigned char *tmp = NULL;
      if (tx > 1 || ty > 1) {
        tmp = malloc((size_t)w * h);
        if (!tmp)
          continue;
        for (int r = 0; r < h; r++)
          memcpy(tmp + (size_t)r * w, p->bm + (size_t)(y * TILE + r) * p->w + x * TILE, w);
        b = tmp;
      }
      AtlasSlot *s = &shown.s[i * 4 + shown.ns[i]];
      if (atlas_put(b, w, h, -1, 1, s))
        shown.ns[i]++;
      free(tmp);
    }
}
void asssubs_open(MkvSession *mkv, int n, const char *url, const char *lang) {
  asssubs_close();
  failSaid = 0;
  Inst *A = calloc(1, sizeof *A);
  if (!A)
    return;
  A->mkv = mkv;
  A->track = n;
  snprintf(A->url, sizeof A->url, "%s", url ? url : "");
  snprintf(A->lang, sizeof A->lang, "%s", lang ? lang : "");
  A->tAt = wall();
  A->scale = 1;
  pthread_mutex_init(&A->mu, NULL);
  pthread_cond_init(&A->cv, NULL);
  if (pthread_create(&A->th, NULL, run, A)) {
    pthread_mutex_destroy(&A->mu);
    pthread_cond_destroy(&A->cv);
    free(A);
    return;
  }
  pthread_detach(A->th);
  cur = A;
  fprintf(stderr, "[ass] styled: track %d (%s)\n", n, lang && *lang ? lang : "?");
}
void asssubs_close(void) {
  shown_clear();
  if (!cur)
    return;
  Inst *A = cur;
  cur = NULL;
  pthread_mutex_lock(&A->mu);
  int ended = A->dead == 2;
  A->dead = 1;
  pthread_cond_signal(&A->cv);
  pthread_mutex_unlock(&A->mu); /* it never touches the reader after this */
  if (ended) {
    frame_free(A->pending);
    pthread_mutex_destroy(&A->mu);
    pthread_cond_destroy(&A->cv);
    free(A);
  }
}
int asssubs_on(void) {
  return cur != NULL;
}
int asssubs_too_slow(void) {
  if (!cur || failSaid)
    return 0;
  pthread_mutex_lock(&cur->mu);
  int f = cur->fail;
  pthread_mutex_unlock(&cur->mu);
  if (f)
    failSaid = 1;
  return f;
}
void asssubs_tick(double t, int playing, double fps, float vx, float vy, float vw, float vh, int videoW, int videoH,
                  float scale, float raise) {
  Inst *A = cur;
  if (!A)
    return;
  float k = gfx_scale();
  if (SB_W * k > 1920)
    k = 1920 / SB_W;
  if (SB_H * k > 1080)
    k = 1080 / SB_H;
  int fw = (int)(SB_W * k + 0.5f), fh = (int)(SB_H * k + 0.5f); /* drawable pixels, bounded by full HD */
  if (fw < 1)
    fw = 1;
  if (fh < 1)
    fh = 1;
  vx *= fw / SB_W;
  vw *= fw / SB_W;
  vy *= fh / SB_H;
  vh *= fh / SB_H;
  pthread_mutex_lock(&A->mu);
  double pred = A->t + (A->playing ? wall() - A->tAt : 0);
  int nudge = fabs(pred - t) > 0.3 || playing != A->playing || fw != A->fw || fh != A->fh || videoW != A->vw ||
              videoH != A->vh || scale != A->scale || vx != A->vx || vy != A->vy || vw != A->vww || vh != A->vhh ||
              raise != A->raise;
  if (fabs(pred - t) > 0.3)
    A->gen++; /* a seek (or a delay changed): everything again at once */
  A->t = t;
  A->tAt = wall();
  A->playing = playing;
  A->fps = fps;
  A->fw = fw;
  A->fh = fh;
  A->vw = videoW;
  A->vh = videoH;
  A->scale = scale;
  A->raise = raise;
  A->vx = vx;
  A->vy = vy;
  A->vww = vw;
  A->vhh = vh;
  if (nudge)
    pthread_cond_signal(&A->cv);
  Frame *f = A->pending;
  A->pending = NULL;
  pthread_mutex_unlock(&A->mu);
  if (!f)
    return;
  if (f->posOnly && f->n == shown.n) {
    for (int i = 0; i < f->n; i++) {
      shown.p[i].x = f->p[i].x;
      shown.p[i].y = f->p[i].y;
    }
    frame_free(f);
    return;
  } /* only the places moved */
  if (f->posOnly) {
    frame_free(f);
    return;
  } /* (a move for a frame that never came: the next whole one follows) */
  shown_clear();
  shown.n = f->n;
  shown.p = f->p;
  shown.fw = f->fw;
  shown.fh = f->fh;
  f->p = NULL;
  f->n = 0;
  free(f);
  shown.s = calloc(shown.n ? shown.n * 4 : 1, sizeof *shown.s);
  shown.ns = calloc(shown.n ? shown.n : 1, sizeof *shown.ns);
  for (int i = 0; i < shown.n; i++)
    upload(i);
}
void asssubs_draw(void) {
  if (!cur || !shown.n || shown.fw <= 0)
    return;
  float kx = SB_W / shown.fw, ky = SB_H / shown.fh;
  for (int i = 0; i < shown.n; i++) {
    Piece *p = &shown.p[i];
    uint32_t c = ((uint32_t)(255 - (p->color & 0xff)) << 24) | (p->color >> 8);
    if (!(c >> 24))
      continue;
    int tx = (p->w + TILE - 1) / TILE;
    if (tx > 2)
      tx = 2;
    for (int k = 0; k < shown.ns[i]; k++) {
      AtlasSlot *s = &shown.s[i * 4 + k];
      if (!atlas_valid(s)) {
        for (int j = 0; j < shown.ns[i]; j++)
          atlas_release(&shown.s[i * 4 + j]);
        upload(i);
        s = &shown.s[i * 4 + k];
        if (k >= shown.ns[i] || !atlas_valid(s))
          break;
      } /* its page was reused: in again */
      int ox = (k % tx) * TILE, oy = (k / tx) * TILE;
      float u0, v0, u1, v1;
      atlas_uv(s, &u0, &v0, &u1, &v1);
      atlas_touch(s);
      gfx_alpha_tex_uv(atlas_tex(s->page), (p->x + ox) * kx, (p->y + oy) * ky, s->w * kx, s->h * ky, c, u0, v0, u1, v1);
    }
  }
}
