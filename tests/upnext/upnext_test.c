/* tests/upnext: Up next's stepped list reading (src/core/upnext.c), no app. The reference is the code as it was before
   the reading was split into steps (the whole mapping in one call); every budget must give its answer. */
#include "core/upnext.h"
#include "core/creditprompt.h"
#include "core/json.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

static int fails;
#define CHECK(c, ...)                             \
  do {                                            \
    if (!(c)) {                                   \
      fails++;                                    \
      printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      printf(__VA_ARGS__);                        \
      printf("\n");                               \
    }                                             \
  } while (0)

static void copy_str(char *dst, size_t cap, const char *s) {
  snprintf(dst, cap, "%s", s ? s : "");
}

/* ---- the reference: the mapping as it was ------------------------------------------------------------------- */
static int ref_cmp_vid(const void *a, const void *b) {
  const double *x = a, *y = b;
  if (x[0] != y[0])
    return x[0] < y[0] ? -1 : 1;
  if (x[1] != y[1])
    return x[1] < y[1] ? -1 : 1;
  return x[2] < y[2] ? -1 : x[2] > y[2] ? 1 : 0;
}
static int ref_ordered_ids(const cJSON *videos, char ids[][80],
                           int max) { /* (season, episode) order, those without both first, stable */
  int n = 0;
  const cJSON *v;
  double keys[1024][3];
  const cJSON *ptr[1024];
  cJSON_ArrayForEach(v, videos) {
    if (n >= max || n >= 1024)
      break;
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(v, "season"), *e = cJSON_GetObjectItemCaseSensitive(v, "episode");
    int both = cJSON_IsNumber(s) && cJSON_IsNumber(e);
    keys[n][0] = both ? s->valuedouble : -1e18;
    keys[n][1] = both ? e->valuedouble : -1e18;
    keys[n][2] = n;
    ptr[n] = v;
    n++;
  }
  int idx[1024];
  for (int i = 0; i < n; i++)
    idx[i] = i;
  /* sort indices by keys */
  double tmp[1024][3];
  for (int i = 0; i < n; i++) {
    tmp[i][0] = keys[i][0];
    tmp[i][1] = keys[i][1];
    tmp[i][2] = keys[i][2];
  }
  qsort(tmp, n, sizeof tmp[0], ref_cmp_vid);
  for (int i = 0; i < n; i++)
    copy_str(ids[i], 80, js_str(ptr[(int)tmp[i][2]], "id", ""));
  (void)idx;
  return n;
}
static int ref_b64dec(const char *s, unsigned char *out, int cap) {
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int val = 0, bits = -8, o = 0;
  for (; *s && *s != '='; s++) {
    const char *p = strchr(A, *s);
    if (!p)
      continue;
    val = ((val << 6) | (int)(p - A)) & 0xffff;
    bits += 6;
    if (bits >= 0) {
      if (o < cap)
        out[o++] = (unsigned char)((val >> bits) & 255);
      bits -= 8;
    }
  }
  return o;
}
static void ref_b64enc(const unsigned char *in, int n, char *out) {
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int o = 0;
  for (int i = 0; i < n; i += 3) {
    unsigned v = (in[i] << 16) | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    out[o++] = A[(v >> 18) & 63];
    out[o++] = A[(v >> 12) & 63];
    out[o++] = i + 1 < n ? A[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? A[v & 63] : '=';
  }
  out[o] = 0;
}
static void ref_map(const cJSON *lit, const cJSON *videos, int *flags) {
  int n = cJSON_GetArraySize(videos);
  for (int i = 0; i < n; i++)
    flags[i] = 0;
  const cJSON *s = js_obj(lit, "state");
  const char *str = js_str(s, "watched", "");
  static char ids[1024][80];
  int nid = ref_ordered_ids(videos, ids, 1024);
  if (*str && nid) {
    char buf[4096];
    copy_str(buf, sizeof buf, str);
    char *last = strrchr(buf, ':');
    if (last) {
      *last = 0;
      char *b64 = last + 1;
      char *c2 = strrchr(buf, ':');
      if (c2) {
        *c2 = 0;
        int alen = atoi(c2 + 1);
        const char *anchor = buf;
        unsigned char comp[4096];
        int cn = ref_b64dec(b64, comp, sizeof comp);
        unsigned char bytes[4096];
        uLongf bn = sizeof bytes;
        if (cn > 0 && uncompress(bytes, &bn, comp, cn) == Z_OK) {
          int ai = -1;
          for (int i = 0; i < nid; i++)
            if (!strcmp(ids[i], anchor)) {
              ai = i;
              break;
            }
          if (ai >= 0) {
            int off = alen - ai - 1;
            static int w[1024];
            for (int i = 0; i < nid; i++) {
              int p = i + off;
              w[i] = p >= 0 && p < nid && (p >> 3) < (int)bn && ((bytes[p >> 3] >> (p & 7)) & 1);
            }
            /* map back from ordered ids to the videos' order */
            int k = 0;
            const cJSON *v;
            cJSON_ArrayForEach(v, videos) {
              const char *id = js_str(v, "id", "");
              for (int i = 0; i < nid; i++)
                if (w[i] && !strcmp(ids[i], id)) {
                  flags[k] = 1;
                  break;
                }
              k++;
            }
          }
        }
      }
    }
  }
  {
    const cJSON *ne = js_arr(s, "nvEps");
    if (ne && cJSON_GetArraySize(ne)) {
      int k = 0;
      const cJSON *v;
      cJSON_ArrayForEach(v, videos) {
        const cJSON *se = cJSON_GetObjectItemCaseSensitive(v, "season"),
                    *ep = cJSON_GetObjectItemCaseSensitive(v, "episode");
        if (cJSON_IsNumber(se) && cJSON_IsNumber(ep)) {
          char key[24];
          snprintf(key, sizeof key, "%d:%d", (int)se->valuedouble, (int)ep->valuedouble);
          const cJSON *e;
          cJSON_ArrayForEach(e, ne)
            if (cJSON_IsString(e) && !strcmp(e->valuestring, key))
              flags[k] = 1;
        }
        k++;
      }
    }
  }
  const cJSON *we = js_arr(s, "watchedEpisodes");
  if (we) {
    int k = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, videos) {
      const cJSON *e;
      cJSON_ArrayForEach(e, we)
        if (cJSON_IsString(e) && !strcmp(e->valuestring, js_str(v, "id", "")))
          flags[k] = 1;
      k++;
    }
  }
}

/* the next episode as it was: the first not watched, released and not TBA after the current one, once that is finished
 */
static int ref_next(const cJSON *l, const cJSON *videos, time_t now, UpNextPick *out) {
  const cJSON *s = js_obj(l, "state");
  const char *cur = js_str(s, "video_id", "");
  double to = js_num(s, "timeOffset", 0), d = js_num(s, "duration", 0);
  out->next[0] = 0;
  out->se = out->ep = 0;
  int nv = cJSON_GetArraySize(videos);
  int *flags = calloc(nv ? (size_t)nv : 1, sizeof *flags);
  ref_map(l, videos, flags);
  double cs = -1, ce = 0, bs = 0, be = 0;
  int k = 0, done = 0;
  const cJSON *v, *best = NULL;
  cJSON_ArrayForEach(v, videos) {
    if (cur[0] && !strcmp(js_str(v, "id", ""), cur)) {
      cs = js_num(v, "season", -1);
      ce = js_num(v, "episode", 0);
      done = flags[k] || (to > 0 && d > 0 && to > d * 0.96);
    }
    k++;
  }
  if (cs > 0 && done) {
    k = 0;
    cJSON_ArrayForEach(v, videos) {
      double se = js_num(v, "season", -1), ep = js_num(v, "episode", 0);
      int seen = flags[k++];
      time_t released;
      if (!js_str(v, "id", "")[0] || seen || se <= 0 || !(se > cs || (se == cs && ep > ce)) || sb_video_is_tba(v) ||
          !sb_video_release_at(v, &released) || released > now)
        continue;
      if (!best || se < bs || (se == bs && ep < be)) {
        best = v;
        bs = se;
        be = ep;
      }
    }
    if (best) {
      copy_str(out->next, sizeof out->next, js_str(best, "id", ""));
      out->se = (int)bs;
      out->ep = (int)be;
    }
  }
  free(flags);
  return out->next[0] != 0;
}

/* ---- made-up lists ------------------------------------------------------------------------------------------ */
static unsigned rng = 12345;
static unsigned rnd(unsigned n) {
  rng = rng * 1103515245u + 12345u;
  return (rng >> 8) % n;
}
static const char *PAST = "2000-01-01T00:00:00.000Z", *FUTURE = "2999-01-01T00:00:00.000Z";
static const time_t NOW = 1700000000;

/* nv videos, 20 episodes to a season, in the array in a shuffled order when asked; a few specials, TBAs, unreleased
   ones and repeated ids */
static cJSON *make_videos(int nv, int shuffle, int quirks) {
  cJSON *a = cJSON_CreateArray();
  int *order = malloc(sizeof *order * (size_t)(nv ? nv : 1));
  for (int i = 0; i < nv; i++)
    order[i] = i;
  for (int i = nv - 1; shuffle && i > 0; i--) {
    int j = (int)rnd((unsigned)i + 1), t = order[i];
    order[i] = order[j];
    order[j] = t;
  }
  for (int n = 0; n < nv; n++) {
    int i = order[n];
    cJSON *v = cJSON_CreateObject();
    char id[40];
    snprintf(id, sizeof id, "tt0001:%d:%d", 1 + i / 20, 1 + i % 20);
    if (quirks && i > 3 && rnd(50) == 0)
      snprintf(id, sizeof id, "tt0001:%d:%d", 1, 1 + (int)rnd(3));
    cJSON_AddStringToObject(v, "id", id);
    if (!(quirks && rnd(40) == 0)) {
      cJSON_AddNumberToObject(v, "season", quirks && rnd(60) == 0 ? 0 : 1 + i / 20);
      cJSON_AddNumberToObject(v, "episode", 1 + i % 20);
    }
    unsigned q = quirks ? rnd(30) : 99;
    cJSON_AddStringToObject(v, "name", q == 0 ? "TBA" : q == 1 ? "  tba now" : "Episode");
    if (q == 2)
      cJSON_AddStringToObject(v, "released", FUTURE);
    else if (q == 3)
      ;
    else if (q == 4) {
      cJSON_AddStringToObject(v, "released", PAST);
      cJSON_AddStringToObject(v, "firstAired", FUTURE);
    } else
      cJSON_AddStringToObject(v, quirks && q == 5 ? "firstAired" : "released", PAST);
    cJSON_AddItemToArray(a, v);
  }
  free(order);
  return a;
}
static int ordered_n(const cJSON *videos) {
  const cJSON *ord[1024];
  return sb_ordered_videos(videos, ord, 1024);
}
/* the library item's state: a bitfield over the first 1024 videos in order (anchored with an offset when shift != 0),
   some "nvEps" and "watchedEpisodes", the finished current video */
static cJSON *make_item(const cJSON *videos, int mode, int shift, int nne, int nwe, const char *cur, double to,
                        double dur) {
  cJSON *l = cJSON_CreateObject(), *s = cJSON_AddObjectToObject(l, "state");
  cJSON_AddStringToObject(l, "_id", "tt0001");
  cJSON_AddStringToObject(s, "video_id", cur);
  cJSON_AddNumberToObject(s, "timeOffset", to);
  cJSON_AddNumberToObject(s, "duration", dur);
  const cJSON *ord[1024];
  int nid = sb_ordered_videos(videos, ord, 1024);
  if (mode && nid) {
    unsigned char bytes[256] = { 0 };
    int ai = (int)rnd((unsigned)nid);
    for (int i = 0; i < nid; i++) {
      int p = i + shift;
      if (p >= 0 && p < nid && rnd(3) != 0)
        bytes[p >> 3] |= (unsigned char)(1 << (p & 7));
    }
    unsigned char comp[512];
    uLongf cn = sizeof comp;
    compress(comp, &cn, bytes, (uLong)((nid + 7) / 8));
    char b64[800], out[1024];
    ref_b64enc(comp, (int)cn, b64);
    snprintf(out, sizeof out, "%s:%d:%s", js_str(ord[ai], "id", ""), ai + 1 + shift, b64);
    cJSON_AddStringToObject(s, "watched", mode == 2 ? "garbage" : out);
  }
  int nv = cJSON_GetArraySize(videos);
  if (nne) {
    cJSON *ne = cJSON_AddArrayToObject(s, "nvEps");
    for (int i = 0; i < nne; i++) {
      char key[24];
      snprintf(key, sizeof key, "%d:%d", 1 + (int)rnd((unsigned)(nv / 20 + 2)), 1 + (int)rnd(20));
      cJSON_AddItemToArray(ne, cJSON_CreateString(key));
    }
  }
  if (nwe) {
    cJSON *we = cJSON_AddArrayToObject(s, "watchedEpisodes");
    for (int i = 0; i < nwe; i++) {
      char id[40];
      int k = nv ? (int)rnd((unsigned)nv) : 0;
      const cJSON *v = cJSON_GetArrayItem(videos, k);
      snprintf(id, sizeof id, "%s", v ? js_str(v, "id", "x") : "x");
      cJSON_AddItemToArray(we, cJSON_CreateString(id));
    }
  }
  return l;
}
static long setup_cost_of(int nv) {
  int n = nv < 1024 ? nv : 1024, lg = 0;
  while ((1 << lg) < n)
    lg++;
  return (long)n * (lg + 2) + 128;
}

/* ---- the checks --------------------------------------------------------------------------------------------- */
static int same_pick(const UpNextPick *a, const UpNextPick *b) {
  return !strcmp(a->next, b->next) && a->se == b->se && a->ep == b->ep;
}
/* a title read frame by frame, budget units each; the units used in all and the frames it took */
static int read_title(const cJSON *l, const cJSON *videos, unsigned lv, unsigned mrev, long budget, UpNextPick *pick,
                      long *used, int *frames) {
  *used = 0;
  for (*frames = 1; *frames < 2000000; (*frames)++) {
    long w = budget;
    int r = sb_next_scan_step(l, videos, lv, mrev, &w, NOW, pick);
    CHECK(w >= 0 && w <= budget, "a frame spent %ld of %ld", budget - w, budget);
    *used += budget - w;
    if (r != 0) {
      CHECK(r == 1, "step answered %d", r);
      return r;
    }
  }
  CHECK(0, "a title never finished with budget %ld", budget);
  return -1;
}

static void compare_case(const char *what, int nv, int shuffle, int quirks, int mode, int shift, int nne, int nwe) {
  cJSON *videos = make_videos(nv, shuffle, quirks);
  const cJSON *v = cJSON_GetArrayItem(videos, nv ? (int)rnd((unsigned)nv / 2 + 1) : 0);
  const char *cur = v ? js_str(v, "id", "") : "none";
  cJSON *l = make_item(videos, mode, shift, nne, nwe, cur, 0, 0);

  int *want = calloc(nv ? (size_t)nv : 1, sizeof *want), *got = calloc(nv ? (size_t)nv : 1, sizeof *got);
  ref_map(l, videos, want);
  memset(got, 0x55, sizeof(int) * (size_t)(nv ? nv : 1));
  sb_watched_map(l, videos, got);
  CHECK(!memcmp(want, got, sizeof(int) * (size_t)nv), "%s: the mapping differs from the reference", what);

  /* the current one finished through the bitfield when it is marked, else by the offset */
  for (int by = 0; by < 2; by++) {
    cJSON *li = by ? make_item(videos, mode, shift, nne, nwe, cur, 97, 100) : l;
    UpNextPick ref, one;
    ref_next(li, videos, NOW, &ref);
    long used0 = 0;
    int frames;
    read_title(li, videos, 1, 1, LONG_MAX / 2, &one, &used0, &frames);
    CHECK(same_pick(&ref, &one), "%s: unlimited step %s vs %s", what, one.next, ref.next);
    long min = setup_cost_of(nv);
    long budgets[] = { min, min + 1, min + 13, min + 2000, min + 20000, 200000 };
    for (size_t b = 0; b < sizeof budgets / sizeof *budgets; b++) {
      UpNextPick p;
      long used;
      read_title(li, videos, 1, 1, budgets[b], &p, &used, &frames);
      CHECK(same_pick(&ref, &p), "%s: budget %ld gave %s (%d,%d), want %s (%d,%d)", what, budgets[b], p.next, p.se,
            p.ep, ref.next, ref.se, ref.ep);
      CHECK(used == used0, "%s: budget %ld used %ld units, unlimited %ld", what, budgets[b], used, used0);
      CHECK(frames >= (used + budgets[b] - 1) / budgets[b], "%s: budget %ld took %d frames for %ld units", what,
            budgets[b], frames, used);
    }
    CHECK(sb_next_scans_open() == 0, "%s: cursors left behind", what);
    if (by)
      cJSON_Delete(li);
  }
  free(want);
  free(got);
  cJSON_Delete(l);
  cJSON_Delete(videos);
}

static void test_equivalence(void) {
  (void)ordered_n;
  int sizes[] = { 0, 1, 2, 7, 40, 150, 700, 1100 };
  for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++)
    for (int variant = 0; variant < 8; variant++) {
      char what[96];
      snprintf(what, sizeof what, "n=%d variant %d", sizes[i], variant);
      int nv = sizes[i];
      compare_case(what, nv, variant & 1, variant & 2, (variant >> 2) % 3,
                   variant == 3   ? -2
                   : variant == 5 ? 3
                                  : 0,
                   variant & 4 ? 1 + nv / 3 : 0, variant & 2 ? nv / 4 : 0);
    }
}

/* a single huge title: far more list reading than a frame's budget, spread over frames and never over a frame's share
 */
static void test_huge_title(void) {
  const int nv = 1000;
  cJSON *videos = make_videos(nv, 1, 1);
  cJSON *l = make_item(videos, 1, 0, 3000, 3000, "tt0001:1:1", 97, 100);
  UpNextPick ref, got;
  ref_next(l, videos, NOW, &ref);
  long used;
  int frames;
  const long budget = 200000;
  read_title(l, videos, 4, 4, budget, &got, &used, &frames);
  CHECK(same_pick(&ref, &got), "huge: %s vs %s", got.next, ref.next);
  CHECK(used > 4 * budget, "huge title only took %ld units", used);
  CHECK(frames >= 5, "huge title done in %d frames", frames);
  CHECK(frames <= used / budget + 3, "huge title took %d frames for %ld units: budget wasted", frames, used);

  /* a budget that cannot hold the piece that cannot be split: nothing spent, nothing kept in the way */
  long w = setup_cost_of(nv) - 1;
  const long before = w;
  int r = sb_next_scan_step(l, videos, 4, 4, &w, NOW, &got);
  CHECK(r == 0 && w == before, "a short budget: answer %d, left %ld of %ld", r, w, before);
  sb_next_scan_reset();
  CHECK(sb_next_scans_open() == 0, "reset left cursors");
  cJSON_Delete(l);
  cJSON_Delete(videos);
}

/* entries that match no video: list reading that takes a while and changes nothing */
static void add_noise(cJSON *l, int n) {
  cJSON *we = cJSON_AddArrayToObject(js_obj(l, "state") ? (cJSON *)js_obj(l, "state") : l, "watchedEpisodes");
  for (int i = 0; i < n; i++) {
    char id[24];
    snprintf(id, sizeof id, "zz%d", i);
    cJSON_AddItemToArray(we, cJSON_CreateString(id));
  }
}

/* the cursors are used only for the list and library they were made for */
static void test_invalidation(void) {
  cJSON *videos = make_videos(300, 0, 0);
  cJSON *l = make_item(videos, 0, 0, 0, 0, "tt0001:1:1", 97, 100);
  add_noise(l, 300);
  UpNextPick p;
  const long few = setup_cost_of(300) + 100;
  long w = few;
  CHECK(sb_next_scan_step(l, videos, 1, 1, &w, NOW, &p) == 0, "a small budget should not finish");
  CHECK(sb_next_scans_open() == 1, "one title waiting, %d kept", sb_next_scans_open());

  /* the library changed: dropped */
  w = few;
  sb_next_scan_step(l, videos, 2, 1, &w, NOW, &p);
  CHECK(sb_next_scans_open() == 1, "the old cursors should be gone, %d kept", sb_next_scans_open());
  w = LONG_MAX / 2;
  CHECK(sb_next_scan_step(l, videos, 2, 1, &w, NOW, &p) == 1 && !strcmp(p.next, "tt0001:1:2"), "got %s", p.next);
  CHECK(sb_next_scans_open() == 0, "a finished title keeps nothing");

  /* the list was replaced (freed, a new one): the scan starts again on the new one and never touches the old */
  w = few;
  sb_next_scan_step(l, videos, 2, 1, &w, NOW, &p);
  cJSON_Delete(videos);
  videos = make_videos(300, 0, 0);
  cJSON *v1 = cJSON_GetArrayItem(videos, 1);
  cJSON_ReplaceItemInObjectCaseSensitive(v1, "released", cJSON_CreateString(FUTURE));
  w = LONG_MAX / 2;
  CHECK(sb_next_scan_step(l, videos, 2, 2, &w, NOW, &p) == 1 && !strcmp(p.next, "tt0001:1:3"), "after a new list: %s",
        p.next);
  CHECK(sb_next_scans_open() == 0, "kept %d", sb_next_scans_open());

  /* the list left memory: its cursors are forgotten */
  w = few;
  sb_next_scan_step(l, videos, 2, 2, &w, NOW, &p);
  sb_next_scan_forget("tt0001");
  CHECK(sb_next_scans_open() == 0, "forget left %d", sb_next_scans_open());

  /* another finished episode of the same title is another scan */
  cJSON *l2 = make_item(videos, 0, 0, 0, 0, "tt0001:1:5", 97, 100);
  add_noise(l2, 300);
  w = few;
  sb_next_scan_step(l, videos, 2, 2, &w, NOW, &p);
  w = few;
  sb_next_scan_step(l2, videos, 2, 2, &w, NOW, &p);
  CHECK(sb_next_scans_open() == 2, "two videos of a title, %d kept", sb_next_scans_open());
  w = LONG_MAX / 2;
  CHECK(sb_next_scan_step(l2, videos, 2, 2, &w, NOW, &p) == 1 && !strcmp(p.next, "tt0001:1:6"), "got %s", p.next);
  sb_next_scan_reset();
  cJSON_Delete(l2);
  cJSON_Delete(l);
  cJSON_Delete(videos);
}

/* more titles waiting than there are places: the least recent goes, everything still comes out right */
static void test_many_titles(void) {
  enum { N = 20 };
  cJSON *videos[N], *items[N];
  for (int i = 0; i < N; i++) {
    videos[i] = make_videos(100 + i, 0, 1);
    items[i] = make_item(videos[i], 1, 0, 20, 20, "tt0001:1:1", 97, 100);
    char id[24];
    snprintf(id, sizeof id, "tt%04d", i);
    cJSON_ReplaceItemInObjectCaseSensitive(items[i], "_id", cJSON_CreateString(id));
  }
  UpNextPick ref[N], got[N];
  int done[N] = { 0 };
  for (int i = 0; i < N; i++)
    ref_next(items[i], videos[i], NOW, &ref[i]);
  int left = N;
  for (int frame = 0; left && frame < 100000; frame++) {
    long work = 3000;
    for (int i = 0; i < N; i++) {
      if (done[i])
        continue;
      int r = sb_next_scan_step(items[i], videos[i], 1, (unsigned)i + 1, &work, NOW, &got[i]);
      CHECK(work >= 0, "over budget");
      if (r == 1) {
        done[i] = 1;
        left--;
        CHECK(same_pick(&ref[i], &got[i]), "title %d: %s vs %s", i, got[i].next, ref[i].next);
      }
    }
    CHECK(sb_next_scans_open() <= 8, "%d kept", sb_next_scans_open());
  }
  CHECK(left == 0, "%d titles never finished", left);
  CHECK(sb_next_scans_open() == 0, "kept %d", sb_next_scans_open());
  for (int i = 0; i < N; i++) {
    cJSON_Delete(items[i]);
    cJSON_Delete(videos[i]);
  }
}

int main(void) {
  CHECK(!credit_prompt_due(1320, 1235, 1, 0, 0), "85 seconds left without markers");
  CHECK(credit_prompt_due(1320, 1305, 1, 0, 0), "15 seconds left");
  CHECK(!credit_prompt_due(1320, 1318, 1, 0, 0), "too late to start");
  CHECK(credit_prompt_due(1320, 1235, 1, 1, 1235), "real credits");
  CHECK(!credit_prompt_due(1320, 1305, 1, 1, 1310), "wait for late credits");
  CHECK(credit_prompt_due(7200, 7115, 0, 0, 0), "movie recommendations");
  CHECK(episode_credit_lead(85) == 15 && episode_credit_lead(12) == 12, "learned estimate");
  test_equivalence();
  test_huge_title();
  test_invalidation();
  test_many_titles();
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
