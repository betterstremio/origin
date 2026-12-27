#include "core/subs2.h"
#include "core/subretry.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WAIT_S 10.0 /* how long the lists and the first subtitle go first */
#define BAD_MAX 4 /* files that could not be read: after this many, no more are tried for this video */
static struct {
  char url[1024], lang[24]; /* the file on or loading, and the language it was taken for */
  int byHand, loading;
  double *maxE; /* the latest end so far at each line (they are in start order) */
  Cue *cues;
  int n;
  double now, waitAt, lookAt, retryAt;
  char bad[BAD_MAX][1024];
  int nbad, flags;
} S;
static unsigned tok; /* (outside S: an answer for an earlier file is dropped) */

static void drop_file(void) {
  tok++;
  subs_free(S.cues, S.n);
  free(S.maxE);
  S.cues = NULL;
  S.maxE = NULL;
  S.n = S.loading = S.byHand = 0;
  S.url[0] = 0;
  S.retryAt = 0;
}
void subs2_reset(void) {
  drop_file();
  memset(&S, 0, sizeof S);
}
const char *subs2_url(void) {
  return S.url;
}
int subs2_loading(void) {
  return S.loading;
}

static int is_bad(const char *url) {
  for (int i = 0; i < S.nbad; i++)
    if (!strcmp(S.bad[i], url))
      return 1;
  return 0;
}
static int rank(int list, const SubEntry *e) {
  return e->hm ? 4 : e->from == SUB_STREAM ? 3 : e->preferred ? 2 : list == 1 ? 1 : 0;
}
const SubEntry *subs2_best(const Subs2In *in) {
  const SubEntry *best = NULL;
  int top = -1;
  for (const char *w = in->lang; w && !best; w = w == in->lang ? subs_lang_fallback(w) : NULL)
    for (int k = 0; k < 2; k++)
      for (int i = 0; i < in->n[k]; i++) {
        const SubEntry *e = &in->l[k][i];
        int r = rank(k, e);
        if (r > top && !strcmp(e->lang, w) && strcmp(e->url, in->firstUrl) && !is_bad(e->url)) {
          best = e;
          top = r;
        }
      }
  return best;
}

static int by_start(const void *a, const void *b) {
  const Cue *x = a, *y = b;
  return x->s != y->s ? (x->s > y->s) - (x->s < y->s) : (x->e > y->e) - (x->e < y->e);
}
static void on_file(int status, Cue *cues, int n, void *ud) {
  if ((unsigned)(uintptr_t)ud != tok || !S.loading) {
    subs_free(cues, n);
    return;
  }
  double *m = n > 0 ? malloc((size_t)n * sizeof *m) : NULL;
  if (!m) {
    subs_free(cues, n);
    if (n <= 0 && sub_retry_schedule(&S.retryAt, S.now, status))
      return;
    fprintf(stderr, "[subs2] could not be read (HTTP %d)\n", status);
    if (S.n) { /* it was asked for again: the lines it had stay */
      S.loading = 0;
      S.flags |= SUBS2_CHANGED | SUBS2_FAILED;
      return;
    }
    if (S.nbad < BAD_MAX)
      snprintf(S.bad[S.nbad++], sizeof S.bad[0], "%s", S.url);
    S.flags |= SUBS2_CHANGED | (S.byHand ? SUBS2_FAILED : 0);
    drop_file();
    return;
  }
  qsort(cues, (size_t)n, sizeof *cues, by_start);
  for (int i = 0; i < n; i++)
    m[i] = i && m[i - 1] > cues[i].e ? m[i - 1] : cues[i].e;
  subs_free(S.cues, S.n);
  free(S.maxE);
  S.cues = cues;
  S.n = n;
  S.maxE = m;
  S.loading = 0;
  S.flags |= SUBS2_CHANGED;
  fprintf(stderr, "[subs2] %d lines read\n", n);
}
static void start(const char *url, const char *lang, int byHand) {
  drop_file();
  snprintf(S.url, sizeof S.url, "%s", url);
  snprintf(S.lang, sizeof S.lang, "%s", lang);
  S.byHand = byHand;
  S.loading = 1;
  S.flags |= SUBS2_CHANGED;
  subs_load(S.url, on_file, (void *)(uintptr_t)tok);
}
void subs2_pick(const char *url, const char *lang) {
  if (strcmp(S.url, url))
    start(url, lang, 1);
  else {
    S.byHand = 1;
    if (S.n && !S.loading) { /* the one that is on: once more (a translation under way has more lines by now) */
      tok++;
      S.loading = 1;
      S.retryAt = 0;
      S.flags |= SUBS2_CHANGED;
      subs_load(S.url, on_file, (void *)(uintptr_t)tok);
    }
  }
}
int subs2_tick(const Subs2In *in) {
  if (!*in->lang && !S.url[0])
    return 0;
  S.now = in->now;
  /* (the same words twice help nobody: none is taken by itself in the first one's language) */
  int same = subs_lang_match(in->lang, in->firstLang);
  if (S.url[0] && (strcmp(S.lang, in->lang) || !strcmp(S.url, in->firstUrl) || (same && !S.byHand))) {
    drop_file();
    S.flags |= SUBS2_CHANGED;
  }
  if (S.loading && sub_retry_due(&S.retryAt, in->now))
    subs_load(S.url, on_file, (void *)(uintptr_t)tok);
  if (!S.url[0] && *in->lang && !same && in->playing && S.nbad < BAD_MAX && in->now >= S.lookAt) {
    if (!S.waitAt)
      S.waitAt = in->now;
    if (!in->busy || in->now - S.waitAt >= WAIT_S) {
      const SubEntry *e = subs2_best(in);
      if (e) {
        fprintf(stderr, "[subs2] %s/%s\n", e->addon, e->lang);
        start(e->url, in->lang, 0);
      } else
        S.lookAt = in->now + .5;
    }
  }
  int f = S.flags;
  S.flags = 0;
  return f;
}
int subs2_at(double t, const char *out[2]) {
  int lo = 0, hi = S.n, n = 0;
  while (lo < hi) { /* the lines starting by t, then back from there while an earlier one can still last until t */
    int mid = (lo + hi) / 2;
    if (S.cues[mid].s <= t)
      lo = mid + 1;
    else
      hi = mid;
  }
  for (int i = lo - 1; i >= 0 && n < 2 && S.maxE[i] >= t; i--)
    if (S.cues[i].e >= t)
      out[n++] = S.cues[i].t;
  if (n == 2) {
    const char *last = out[0];
    out[0] = out[1];
    out[1] = last;
  }
  return n;
}
int subs2_rtl(const char *s) {
  for (const unsigned char *c = (const unsigned char *)s; *c; c++) {
    unsigned u = (c[0] & 0xe0) == 0xc0 && c[1]           ? (c[0] & 0x1fu) << 6 | (c[1] & 0x3fu)
                 : (c[0] & 0xf0) == 0xe0 && c[1] && c[2] ? (c[0] & 0xfu) << 12 | (c[1] & 0x3fu) << 6 | (c[2] & 0x3fu)
                                                         : 0;
    if ((u >= 0x590 && u < 0x900) || (u >= 0xfb1d && u < 0xfe00) || (u >= 0xfe70 && u < 0xfeff))
      return 1;
  }
  return 0;
}

#define GAP 8 /* between the two subtitles, and how near two boxes count as one */
float subs2_place(float x0, float x1, float h, float top, float foot, const SubBox *b, int n) {
  float y = top;
  for (int moved = 1; moved;) {
    moved = 0;
    for (int i = 0; i < n; i++)
      if (b[i].x0 < x1 && b[i].x1 > x0 && b[i].y0 < y + h + GAP && b[i].y1 + GAP > y) {
        y = b[i].y1 + GAP;
        moved = 1;
      }
  }
  return y + h <= foot ? y : -1;
}
static float minf(float a, float b) {
  return a < b ? a : b;
}
static float maxf(float a, float b) {
  return a > b ? a : b;
}
int subs2_box(SubBox *b, int n, int cap, SubBox a) {
  int i = 0;
  while (i < n && !(a.x0 <= b[i].x1 + GAP && a.x1 + GAP >= b[i].x0 && a.y0 <= b[i].y1 + GAP && a.y1 + GAP >= b[i].y0))
    i++;
  if (i == n && n < cap) {
    b[n] = a;
    return n + 1;
  }
  if (i == n)
    i = n - 1;
  b[i] = (SubBox){ minf(b[i].x0, a.x0), minf(b[i].y0, a.y0), maxf(b[i].x1, a.x1), maxf(b[i].y1, a.y1) };
  return n;
}
