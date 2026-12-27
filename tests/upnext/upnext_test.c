/* tests/upnext: Up next's stepped list reading (src/core/upnext.c), no app. The reference is the code as it was before
   the reading was split into steps (the whole mapping in one call), counting the bitfield in stremio-core's order;
   every budget must give its answer. */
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

/* ---- the reference: the mapping as it was, in stremio-core's order (VideoSortedVecAdapter) ---------------------- */
#define REF_MAX 4096
static double ref_whole(const cJSON *v, const char *k) { /* a whole number from 0, else -1 */
  const cJSON *n = cJSON_GetObjectItemCaseSensitive(v, k);
  return cJSON_IsNumber(n) && n->valuedouble >= 0 && n->valuedouble == (double)(long)n->valuedouble ? n->valuedouble
                                                                                                    : -1;
}
static int ref_cmp(const cJSON *a, const cJSON *b, int series) {
  double as = ref_whole(a, "season"), ae = ref_whole(a, "episode"), bs = ref_whole(b, "season"),
         be = ref_whole(b, "episode");
  int ai = as >= 0 && ae >= 0, bi = bs >= 0 && be >= 0;
  if (ai && bi) {
    if (as == 0)
      as = 4294967295.0;
    if (bs == 0)
      bs = 4294967295.0;
    return as != bs ? (as < bs ? -1 : 1) : ae != be ? (ae < be ? -1 : 1) : 0;
  }
  if (ai != bi)
    return ai ? -1 : 1;
  const char *ar = js_str(a, "released", ""), *br = js_str(b, "released", ""); /* (ISO dates of one shape here) */
  if (!*ar != !*br)
    return *ar ? -1 : 1;
  return series ? strcmp(ar, br) : strcmp(br, ar);
}
static int ref_ordered_ids(const cJSON *videos, char ids[][80]) {
  static const cJSON *o[REF_MAX];
  int n = 0, series = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    if (ref_whole(v, "season") >= 0 && ref_whole(v, "episode") >= 0)
      series = 1;
    int dup = 0;
    for (int i = 0; i < n && !dup; i++)
      dup = !strcmp(js_str(o[i], "id", ""), js_str(v, "id", ""));
    if (!dup)
      o[n++] = v;
  }
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && ref_cmp(o[j - 1], o[j], series) > 0; j--) {
      v = o[j];
      o[j] = o[j - 1];
      o[j - 1] = v;
    }
  for (int i = 0; i < n; i++)
    copy_str(ids[i], 80, js_str(o[i], "id", ""));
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
  static char ids[REF_MAX][80];
  int nid = ref_ordered_ids(videos, ids);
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
            static int w[REF_MAX];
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

/* the next episode, worked out the plain way: the run of the series (its seasons, or a list without them) put in order,
   then the first one not watched and out after the current one, once that is finished */
static int ref_before(const cJSON *a, const cJSON *b) {
  double as = js_num(a, "season", 0), bs = js_num(b, "season", 0);
  return as != bs ? as < bs : js_num(a, "episode", 0) < js_num(b, "episode", 0);
}
static int ref_dated(const cJSON *v, time_t now, int *out) {
  time_t at;
  int dated = sb_video_release_at(v, &at);
  *out = dated && at <= now;
  return dated;
}
static int ref_next(const cJSON *l, const cJSON *videos, time_t now, UpNextPick *out) {
  static const cJSON *run[REF_MAX];
  static int at[REF_MAX];
  const cJSON *s = js_obj(l, "state"), *v;
  const char *cur = js_str(s, "video_id", "");
  double to = js_num(s, "timeOffset", 0), d = js_num(s, "duration", 0);
  int nv = cJSON_GetArraySize(videos), n = 0, k = 0, seasons = 0, bare = 0, curAt = -1, from = -1, dates = 0, yes;
  *out = (UpNextPick){ 0 };
  cJSON_ArrayForEach(v, videos) {
    seasons |= js_num(v, "season", -1) > 0;
    bare |= js_num(v, "season", -1) < 0;
    if (curAt < 0 && cur[0] && !strcmp(js_str(v, "id", ""), cur))
      curAt = k;
    k++;
  }
  int *flags = calloc(nv ? (size_t)nv : 1, sizeof *flags);
  ref_map(l, videos, flags);
  if (curAt < 0 || !(flags[curAt] || (d > 0 && to > d * 0.95))) {
    free(flags);
    return 0;
  }
  k = 0;
  cJSON_ArrayForEach(v, videos) {
    double se = js_num(v, "season", -1);
    if (seasons ? se > 0 : bare ? se < 0 : 1) {
      int p = n++;
      for (; p > 0 && ref_before(v, run[p - 1]); p--) {
        run[p] = run[p - 1];
        at[p] = at[p - 1];
      }
      run[p] = v;
      at[p] = k;
    }
    k++;
  }
  for (int i = 0; i < n; i++) {
    dates |= ref_dated(run[i], now, &yes);
    if (at[i] == curAt)
      from = i;
  }
  for (int i = n - 1; i >= 0 && from < 0; i--) /* a special: from the furthest one seen */
    if (flags[at[i]])
      from = i;
  for (int i = from + 1; i < n && !out->next[0]; i++) {
    const char *id = js_str(run[i], "id", "");
    if (!ref_dated(run[i], now, &yes) && !sb_video_is_tba(run[i])) {
      yes = !dates;
      for (int j = i + 1; j < n && !yes; j++)
        ref_dated(run[j], now, &yes);
    }
    if (yes && id[0] && !flags[at[i]] && (from < 0 || strcmp(id, js_str(run[from], "id", "")))) {
      copy_str(out->next, sizeof out->next, id);
      out->se = (int)js_num(run[i], "season", -1);
      out->ep = (int)js_num(run[i], "episode", 0);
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
/* the library item's state: a bitfield over the videos in order (anchored with an offset when shift != 0),
   some "nvEps" and "watchedEpisodes", the finished current video */
static cJSON *make_item(const cJSON *videos, int mode, int shift, int nne, int nwe, const char *cur, double to,
                        double dur) {
  cJSON *l = cJSON_CreateObject(), *s = cJSON_AddObjectToObject(l, "state");
  cJSON_AddStringToObject(l, "_id", "tt0001");
  cJSON_AddStringToObject(s, "video_id", cur);
  cJSON_AddNumberToObject(s, "timeOffset", to);
  cJSON_AddNumberToObject(s, "duration", dur);
  static char ord[REF_MAX][80];
  int nid = mode ? ref_ordered_ids(videos, ord) : 0;
  if (nid) {
    unsigned char bytes[REF_MAX / 8] = { 0 };
    int ai = (int)rnd((unsigned)nid);
    for (int i = 0; i < nid; i++) {
      int p = i + shift;
      if (p >= 0 && p < nid && rnd(3) != 0)
        bytes[p >> 3] |= (unsigned char)(1 << (p & 7));
    }
    unsigned char comp[1024];
    uLongf cn = sizeof comp;
    compress(comp, &cn, bytes, (uLong)((nid + 7) / 8));
    char b64[1400], out[1500];
    ref_b64enc(comp, (int)cn, b64);
    snprintf(out, sizeof out, "%s:%d:%s", ord[ai], ai + 1 + shift, b64);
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
  int lg = 0;
  while ((1 << lg) < nv)
    lg++;
  long c = 2L * nv * (lg + 2) + 128;
  return c < 100000 ? c : 100000;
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
    if (one.next[0]) /* the title page's Play offers what Continue Watching does */
      CHECK(!strcmp(js_str(sb_series_next(li, videos, NOW), "id", ""), one.next), "%s: the page offers %s, not %s",
            what, js_str(sb_series_next(li, videos, NOW), "id", ""), one.next);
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
  int sizes[] = { 0, 1, 2, 7, 40, 150, 700, 1300 };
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

/* a list written by hand: "id:season:episode" with "-" for none, one space between; the date is PAST */
static cJSON *list_of(const char *spec) {
  cJSON *a = cJSON_CreateArray();
  while (*spec) {
    int se, ep, used = 0;
    cJSON *v = cJSON_CreateObject();
    char id[40];
    if (sscanf(spec, "%d:%d%n", &se, &ep, &used) == 2) {
      snprintf(id, sizeof id, "tt1:%d:%d", se, ep);
      cJSON_AddNumberToObject(v, "season", se);
      cJSON_AddNumberToObject(v, "episode", ep);
    } else {
      sscanf(spec, "%39s%n", id, &used);
    }
    cJSON_AddStringToObject(v, "id", id);
    cJSON_AddStringToObject(v, "released", PAST);
    cJSON_AddItemToArray(a, v);
    spec += used;
    while (*spec == ' ')
      spec++;
  }
  return a;
}
static cJSON *item_of(const char *anchor, int len, const unsigned char *bits, int nb) {
  cJSON *l = cJSON_CreateObject(), *s = cJSON_AddObjectToObject(l, "state");
  unsigned char comp[1024];
  uLongf cn = sizeof comp;
  compress(comp, &cn, bits, (uLong)nb);
  char b64[1400], out[1500];
  ref_b64enc(comp, (int)cn, b64);
  snprintf(out, sizeof out, "%s:%d:%s", anchor, len, b64);
  cJSON_AddStringToObject(s, "watched", out);
  return l;
}
static void check_flags(const char *what, const cJSON *l, const cJSON *videos, const char *want) {
  int f[64], n = cJSON_GetArraySize(videos);
  sb_watched_map(l, videos, f);
  for (int i = 0; i < n; i++)
    CHECK(f[i] == (want[i] == '1'), "%s: video %d read as %d, want %c", what, i, f[i], want[i]);
}
/* marks other apps and older versions of this one wrote */
static void test_other_writers(void) {
  /* an addon lists the specials first; Stremio counts them last. Seen there: 1:1, 1:2 and the special 0:1 */
  cJSON *v = list_of("0:1 0:2 1:1 1:2 1:3 2:1");
  cJSON *l = item_of("tt1:0:1", 5, (const unsigned char[]){ 0x13 }, 1);
  check_flags("a special seen in Stremio", l, v, "101100");
  /* and one more episode marked here keeps the rest, in the same order */
  int f[6];
  sb_watched_map(l, v, f);
  f[4] = 1;
  char *w = sb_watched_bits(v, f);
  cJSON *l2 = item_of("tt1:0:1", 5, (const unsigned char[]){ 0x17 }, 1);
  CHECK(w && !strcmp(w, js_str(js_obj(l2, "state"), "watched", "")), "written as %s", w);
  free(w);
  cJSON_Delete(l2);
  cJSON_Delete(l);
  /* this app's own older marks, the specials counted first: 0:1, 1:1 and 1:2 */
  l = item_of("tt1:1:2", 4, (const unsigned char[]){ 0x0d }, 1);
  check_flags("older marks with a special", l, v, "101100");
  cJSON_Delete(l);
  l = item_of("tt1:0:2", 2, (const unsigned char[]){ 0x02 }, 1);
  check_flags("older marks, a special alone", l, v, "010000");
  cJSON_Delete(l);
  cJSON_Delete(v);
  /* episodes added since: the anchor moves the marks to their place */
  v = list_of("0:1 1:1 1:2 1:3 1:4 extra");
  l = item_of("tt1:1:2", 2, (const unsigned char[]){ 0x03 }, 1);
  check_flags("newer episodes", l, v, "011000");
  cJSON_Delete(l);
  /* a video without numbers comes after the specials */
  l = item_of("extra", 6, (const unsigned char[]){ 0x21 }, 1);
  check_flags("a video without numbers", l, v, "010001");
  cJSON_Delete(l);
  int none[6] = { 0 };
  w = sb_watched_bits(v, none);
  CHECK(w && !strncmp(w, "tt1:1:1:1:", 10) && !sb_watched_bits_any(w), "nothing seen: %s", w);
  free(w);
  cJSON_Delete(v);
  v = cJSON_CreateArray();
  w = sb_watched_bits(v, none);
  CHECK(w && !strncmp(w, "undefined:1:", 12), "no videos: %s", w);
  free(w);
  cJSON_Delete(v);
}
/* a series of 1500 episodes: what was seen past number 1024 is read, kept and written back */
static void test_long_series(void) {
  enum { N = 1500 };
  cJSON *v = make_videos(N, 1, 0);
  static int f[N], g[N];
  for (int i = 0; i < N; i++) {
    const cJSON *e = cJSON_GetArrayItem(v, i);
    f[i] = (js_num(e, "season", 0) - 1) * 20 + js_num(e, "episode", 0) <= 1400;
  }
  char *w = sb_watched_bits(v, f);
  CHECK(w && !strncmp(w, "tt0001:70:20:1400:", 18), "written as %.40s", w);
  cJSON *l = cJSON_CreateObject(), *s = cJSON_AddObjectToObject(l, "state");
  cJSON_AddStringToObject(s, "watched", w ? w : "");
  sb_watched_map(l, v, g);
  CHECK(!memcmp(f, g, sizeof f), "a long series is not read back as written");
  free(w);
  cJSON_Delete(l);
  cJSON_Delete(v);
  /* far longer than a frame's share of list reading: still answered */
  v = make_videos(12000, 0, 0);
  l = make_item(v, 0, 0, 0, 0, "tt0001:1:1", 97, 100);
  UpNextPick p;
  long used;
  int frames;
  read_title(l, v, 9, 9, 200000, &p, &used, &frames);
  CHECK(!strcmp(p.next, "tt0001:1:2"), "12000 episodes: %s", p.next);
  cJSON_Delete(l);
  cJSON_Delete(v);
}

/* the episode that is not out yet: the first one not seen, when it has a name and a date to come */
static UpNextPick soon_of(const char *e4, const char *n4, const char *e5, const char *seen) {
  cJSON *v = list_of("1:1 1:2 1:3 1:4 1:5"), *l = cJSON_CreateObject(), *s = cJSON_AddObjectToObject(l, "state");
  const char *at[2] = { e4, e5 }, *name[2] = { n4, "Fifth" };
  for (int i = 0; i < 2; i++) {
    cJSON *e = cJSON_GetArrayItem(v, 3 + i);
    cJSON_DeleteItemFromObject(e, "released");
    if (at[i])
      cJSON_AddStringToObject(e, "released", at[i]);
    cJSON_AddStringToObject(e, "name", name[i]);
  }
  cJSON_AddStringToObject(s, "video_id", seen);
  cJSON *we = cJSON_AddArrayToObject(s, "watchedEpisodes");
  cJSON_AddItemToArray(we, cJSON_CreateString(seen));
  UpNextPick p;
  long used;
  int frames;
  read_title(l, v, 1, 1, 200000, &p, &used, &frames);
  sb_next_scan_reset();
  cJSON_Delete(l);
  cJSON_Delete(v);
  return p;
}
static void test_soon(void) {
  /* (NOW is 2023-11-14 22:13:20 UTC) */
  UpNextPick p = soon_of("2023-11-21T20:00:00.000Z", "Fourth", FUTURE, "tt1:1:3");
  CHECK(!p.next[0] && !strcmp(p.soon, "tt1:1:4") && p.soonSe == 1 && p.soonEp == 4 && p.airs == 1700596800,
        "a week ahead: %s %ld", p.soon, (long)p.airs);
  p = soon_of("2023-11-21T20:00:00.000Z", "Fourth", FUTURE, "tt1:1:2");
  CHECK(!strcmp(p.next, "tt1:1:3") && !p.soon[0] && !p.airs, "one is out: %s %s", p.next, p.soon);
  p = soon_of("2023-11-21T20:00:00.000Z", "TBA", FUTURE, "tt1:1:3");
  CHECK(!p.next[0] && !p.soon[0] && !p.airs, "TBA, and the one after it is not the next: %s", p.soon);
  p = soon_of(PAST, "TBA", FUTURE, "tt1:1:3");
  CHECK(!strcmp(p.next, "tt1:1:4") && !p.airs, "aired, its name still to come: %s", p.next);
  p = soon_of(NULL, "Fourth", FUTURE, "tt1:1:3");
  CHECK(!p.next[0] && !p.soon[0] && !p.airs, "no date: %s", p.soon);
  p = soon_of(PAST, "Fourth", FUTURE, "tt1:1:3");
  CHECK(!strcmp(p.next, "tt1:1:4") && !p.airs, "aired: %s", p.next);
  p = soon_of(PAST, "Fourth", FUTURE, "tt1:1:5");
  CHECK(!p.next[0] && !p.soon[0], "the last one seen: %s %s", p.next, p.soon);
}
/* what Play offers on a series' page: `seen` watched, the last one played left at `to` of 100 */
static const char *offer(const char *list, const char *seen, const char *last, double to) {
  static char id[40];
  cJSON *v = list_of(list), *l = cJSON_CreateObject(), *s = cJSON_AddObjectToObject(l, "state"), *w = list_of(seen),
        *we = cJSON_AddArrayToObject(s, "watchedEpisodes"), *e;
  cJSON_ArrayForEach(e, w)
    cJSON_AddItemToArray(we, cJSON_CreateString(js_str(e, "id", "")));
  cJSON_AddStringToObject(s, "video_id", last);
  cJSON_AddNumberToObject(s, "timeOffset", to);
  cJSON_AddNumberToObject(s, "duration", 100);
  cJSON_ArrayForEach(e, v) { /* season 9 is still to air, season 8 has no dates */
    double se = js_num(e, "season", 0);
    if (se == 9 || se == 8)
      cJSON_DeleteItemFromObject(e, "released");
    if (se == 9)
      cJSON_AddStringToObject(e, "released", FUTURE);
  }
  snprintf(id, sizeof id, "%s", js_str(sb_series_next(l, v, NOW), "id", "none"));
  cJSON_Delete(l);
  cJSON_Delete(v);
  cJSON_Delete(w);
  return id;
}
#define TWO "0:1 1:1 1:2 1:3 2:1 2:2"
static void test_series_next(void) {
  static const struct {
    const char *list, *seen, *last;
    double to;
    const char *want, *why;
  } C[] = {
    { "0:1 1:1 1:2", "", "", 0, "tt1:1:1", "never started: the first, not the special" },
    { "", "", "", 0, "none", "no episodes" },
    { "0:1 0:2", "0:1", "tt1:0:1", 0, "tt1:0:2", "only specials" },
    { "1:1 1:2 1:3", "1:1", "tt1:1:2", 40, "tt1:1:2", "half watched" },
    { "1:1 1:2 1:3", "1:1", "tt1:1:2", 0, "tt1:1:2", "opened, no place yet" },
    { "1:1 1:2 1:3", "1:1 1:2", "tt1:1:2", 0, "tt1:1:3", "finished" },
    { "1:1 1:2 1:3", "1:1 1:2", "tt1:1:2", 97, "tt1:1:3", "closed in the credits, its place kept" },
    { "1:1 1:2 1:3", "1:1", "tt1:1:2", 96, "tt1:1:3", "past 95 %, the mark not made" },
    { "1:1 1:2 1:3", "1:1 1:2", "tt1:1:1", 40, "tt1:1:1", "seen before and being watched again" },
    { TWO, "1:1 1:2 1:3", "tt1:1:3", 0, "tt1:2:1", "over to the next season" },
    { "1:1 1:2 3:1 3:2 3:3", "3:1 3:2", "tt1:3:2", 0, "tt1:3:3", "begun at a later season" },
    { "3:3 3:2 3:1 1:2 1:1", "3:1 3:2", "tt1:3:2", 0, "tt1:3:3", "the same, listed newest first" },
    { "1:1 1:2 3:1 3:2 3:3", "3:1 3:2", "", 0, "tt1:3:3", "marked by hand or elsewhere" },
    { "1:1 1:2 1:3 1:4", "1:1 1:2 1:3", "tt1:1:1", 0, "tt1:1:4", "those after it seen too" },
    { "1:1 1:2 1:3", "1:1 1:3", "tt1:1:3", 0, "tt1:1:2", "up to date but for one missed" },
    { "1:1 1:2 9:1", "1:1 1:2", "tt1:1:2", 0, "tt1:9:1", "up to date: the one to air" },
    { "1:1 1:2 9:1", "1:2", "tt1:1:2", 0, "tt1:1:1", "one to air: a missed one first" },
    { "1:1 8:1 8:2", "1:1", "tt1:1:1", 0, "tt1:8:1", "no dates" },
    { TWO, "1:1 1:2 1:3 2:1 2:2", "tt1:2:2", 0, "tt1:1:1", "all seen: from the start, not a special" },
    { TWO, "1:1 1:2 0:1", "tt1:0:1", 0, "tt1:1:3", "a special seen in between" },
    { TWO, "1:1", "tt1:7:7", 50, "tt1:1:2", "the last one is not in this list" },
    { "a b c", "a", "a", 0, "b", "names only, in the order of the list" },
    { "a b c", "b", "b", 0, "c", "names only, from the middle" },
  };
  for (size_t i = 0; i < sizeof C / sizeof *C; i++) {
    const char *got = offer(C[i].list, C[i].seen, C[i].last, C[i].to);
    CHECK(!strcmp(got, C[i].want), "%s: %s, want %s", C[i].why, got, C[i].want);
  }
  cJSON *v = list_of("1:1 1:2");
  CHECK(!strcmp(js_str(sb_series_next(NULL, v, NOW), "id", ""), "tt1:1:1"), "not in the library");
  cJSON_Delete(v);
}
/* the list's shape: season 7 is still to air (E1 three hours from now), season 8 has names and no dates, season 6 is
   undated and has no names yet; "-" as the season: none. A letter after the number: another id of the same number */
static cJSON *shape_of(const char *spec) {
  cJSON *a = cJSON_CreateArray();
  char w[24];
  for (int used; sscanf(spec, "%23s%n", w, &used) == 1; spec += used) {
    cJSON *v = cJSON_CreateObject();
    int se = atoi(w);
    char *c = strchr(w, ':');
    cJSON_AddStringToObject(v, "id", w);
    if (c && w[0] != '-')
      cJSON_AddNumberToObject(v, "season", se);
    if (c)
      cJSON_AddNumberToObject(v, "episode", atoi(c + 1));
    cJSON_AddStringToObject(v, "name", se == 6 ? "TBA" : "Name");
    if (se < 6)
      cJSON_AddStringToObject(v, "released", PAST);
    if (se == 7)
      cJSON_AddStringToObject(v, "released", "2023-11-15T01:13:20.000Z");
    cJSON_AddItemToArray(a, v);
  }
  return a;
}
static cJSON *seen_of(const char *seen, const char *last, double to) {
  cJSON *l = cJSON_CreateObject(), *s = cJSON_AddObjectToObject(l, "state"),
        *we = cJSON_AddArrayToObject(s, "watchedEpisodes");
  char w[24];
  for (int used; sscanf(seen, "%23s%n", w, &used) == 1; seen += used)
    cJSON_AddItemToArray(we, cJSON_CreateString(w));
  cJSON_AddStringToObject(l, "_id", "x");
  cJSON_AddStringToObject(s, "video_id", last);
  cJSON_AddNumberToObject(s, "timeOffset", to);
  cJSON_AddNumberToObject(s, "duration", 100);
  return l;
}
/* the player's next and previous episode */
static void test_beside(void) {
  static const struct {
    const char *list, *cur, *next, *prev, *why;
  } C[] = {
    { "0:1 0:2 1:1 1:2", "0:1", "0:2", "", "a special, then the next one" },
    { "0:1 0:2 1:1 1:2", "0:2", "", "0:1", "nothing after the last special" },
    { "0:1 0:2 1:1 1:2", "1:2", "", "1:1", "nor a special after the last episode" },
    { "0:1 0:2 1:1 1:2", "1:1", "1:2", "", "nor before the first" },
    { "1:1 1:3 1:4 2:1", "1:1", "1:3", "", "a number left out" },
    { "1:1 1:3 1:4 2:1", "1:3", "1:4", "1:1", "and back over it" },
    { "1:1 1:2 4:1", "1:2", "4:1", "1:1", "a season left out" },
    { "1:1 1:2 4:1", "4:1", "", "1:2", "and back over it" },
    { "1:1 1:3a 1:3b 1:4", "1:3a", "1:3b", "1:1", "two of the same number" },
    { "1:1 1:3a 1:3b 1:4", "1:3b", "1:4", "1:3a", "two of the same number, the second" },
    { "1:2 1:2 1:1 1:3", "1:2", "1:3", "1:1", "one listed twice is not its own next" },
    { "2:2 2:1 1:2 1:1", "1:2", "2:1", "1:1", "newest first" },
    { "1:0 1:1 2:0", "1:1", "2:0", "1:0", "numbered from 0" },
    { "1:60 1:61 2:62", "1:61", "2:62", "1:60", "numbered on over the seasons" },
    { "1:1 7:1", "1:1", "", "", "airs later today" },
    { "1:1 6:1", "1:1", "", "", "no date and no name" },
    { "1:1 8:1", "1:1", "", "", "a name and no date, nothing out after it" },
    { "1:1 8:1 9:1", "1:1", "", "", "the same, one more after it" },
    { "8:1 8:2 8:3", "8:1", "8:2", "", "no dates at all" },
    { "0:1 8:1 8:2", "8:1", "8:2", "", "no dates but a special's" },
    { "-:1 -:2 -:4", "-:2", "-:4", "-:1", "no seasons" },
    { "a b c", "b", "c", "a", "no numbers" },
    { "a b c", "c", "", "b", "no numbers, the last" },
    { "0:1 -:1 -:2", "-:2", "", "-:1", "no seasons but the specials'" },
    { "0:1 0:2", "0:1", "0:2", "", "only specials" },
    { "1:1 1:2", "9:9", "", "", "not in the list" },
  };
  for (size_t i = 0; i < sizeof C / sizeof *C; i++) {
    cJSON *v = shape_of(C[i].list);
    const char *n = js_str(sb_episode_after(v, C[i].cur, NOW), "id", ""),
               *p = js_str(sb_episode_before(v, C[i].cur), "id", "");
    CHECK(!strcmp(n, C[i].next), "%s: next %s, want %s", C[i].why, n, C[i].next);
    CHECK(!strcmp(p, C[i].prev), "%s: previous %s, want %s", C[i].why, p, C[i].prev);
    cJSON_Delete(v);
  }
  /* a named one without a date between two that are out; and once its hour has come */
  cJSON *v = shape_of("1:1 1:2 1:3 7:1");
  cJSON_DeleteItemFromObject(cJSON_GetArrayItem(v, 1), "released");
  CHECK(!strcmp(js_str(sb_episode_after(v, "1:1", NOW), "id", ""), "1:2"), "no date, a later one out");
  CHECK(!sb_episode_after(v, "1:3", NOW + 3 * 3600 - 1), "a second too early");
  CHECK(!strcmp(js_str(sb_episode_after(v, "1:3", NOW + 3 * 3600), "id", ""), "7:1"), "on the air");
  cJSON_Delete(v);
}
/* after a finished episode: Continue Watching's card ("~" before it: only a countdown), what Play offers on the page,
   and where a series watched again goes on */
static void test_finished(void) {
  static const struct {
    const char *list, *seen, *last, *card, *page, *again, *why;
  } C[] = {
    { "0:1 1:1 1:2 1:3", "1:1 0:1", "0:1", "1:2", "1:2", "", "a special between two episodes" },
    { "0:1 1:1 1:2", "0:1", "0:1", "1:1", "1:1", "", "a special before the first" },
    { "0:1 1:1 1:2", "0:1 1:1 1:2", "0:1", "", "1:1", "", "a special after all of it" },
    { "0:1 1:1 7:1", "0:1 1:1", "0:1", "~7:1", "7:1", "", "a special while waiting for a season" },
    { "1:1 1:3 2:1", "1:1", "1:1", "1:3", "1:3", "", "a number left out" },
    { "1:1 1:3a 1:3b 1:4", "1:1 1:3a", "1:3a", "1:3b", "1:3b", "", "two of the same number" },
    { "8:1 8:2 8:3", "8:1", "8:1", "8:2", "8:2", "", "no dates" },
    { "1:1 8:1", "1:1", "1:1", "", "8:1", "", "one with a name and no date: only offered" },
    { "a b c", "a b", "b", "c", "c", "", "no seasons, no numbers" },
    { "-:1 -:2 -:3", "-:1 -:2", "-:2", "-:3", "-:3", "", "no seasons" },
    { "0:1 0:2", "0:1", "0:1", "0:2", "0:2", "", "only specials" },
    { "1:1 1:2 7:1", "1:1 1:2", "1:2", "~7:1", "7:1", "", "one airs later today" },
    { "1:1 1:2 1:3", "1:1 1:2 1:3", "1:1", "", "1:1", "1:2", "all seen, begun again" },
    { "1:1 1:2 1:3", "1:1 1:2 1:3", "1:3", "", "1:1", "", "all seen, the last one again" },
    { "1:1 1:3 2:1", "1:1 1:3 2:1", "1:3", "", "1:1", "2:1", "again, over to the next season" },
    { "1:1 1:2 7:1", "1:1 1:2", "1:1", "~7:1", "7:1", "1:2", "again before a new season" },
    { "1:1 1:2 1:3", "1:1 1:2", "1:1", "1:3", "1:3", "", "one seen again, and one left to see" },
    { "1:1 1:2 1:3", "1:1 1:3", "1:2", "", "1:2", "", "one missed before, not seen until now" },
    { "0:1 0:2 1:1", "0:1 0:2 1:1", "0:1", "", "1:1", "", "a special seen again" },
  };
  for (size_t i = 0; i < sizeof C / sizeof *C; i++) {
    cJSON *v = shape_of(C[i].list), *l = seen_of(C[i].seen, C[i].last, 0);
    const char *a = js_str(sb_again_after(l, v, C[i].last, NOW), "id", ""),
               *g = js_str(sb_series_next(l, v, NOW), "id", "");
    UpNextPick p;
    long used;
    int frames;
    read_title(l, v, 1, 1, LONG_MAX / 2, &p, &used, &frames);
    char card[90];
    snprintf(card, sizeof card, "%s%s", p.soon[0] ? "~" : p.next, p.soon);
    CHECK(!strcmp(card, C[i].card), "%s: the card is %s, want %s", C[i].why, card, C[i].card);
    CHECK(!strcmp(g, C[i].page), "%s: the page offers %s, want %s", C[i].why, g, C[i].page);
    CHECK(!strcmp(a, C[i].again), "%s: goes on with %s, want %s", C[i].why, a, C[i].again);
    cJSON_Delete(v);
    cJSON_Delete(l);
  }
  CHECK(!sb_again_after(NULL, NULL, "x", NOW), "not in the library");
  /* where that leaves it (the start of the next one) is what both show */
  cJSON *v = shape_of("1:1 1:2 1:3"), *l = seen_of("1:1 1:2 1:3", "1:2", 0.001);
  CHECK(!strcmp(js_str(sb_series_next(l, v, NOW), "id", ""), "1:2"), "a series watched again");
  cJSON_Delete(v);
  cJSON_Delete(l);
}
/* the day an episode airs, where the viewer is */
static void test_air_day(void) {
  static const char *C[][3] = {
    { "EST5", "2026-12-29T02:00:00.000Z", "2026-12-28" }, /* 21:00 the evening before */
    { "JST-9", "2026-12-28T16:00:00.000Z", "2026-12-29" },
    { "UTC0", "2026-12-29T02:00:00.000Z", "2026-12-29" },
    { "EST5", "2026-12-29T00:00:00.000Z", "2026-12-29" }, /* a day with no hour */
    { "EST5", "2026-12-29", "2026-12-29" },
    { "EST5", "2026-12-29T00:00:07.000Z", "2026-12-29" }, /* the eighth of a season that comes out on one day */
    { "EST5", "2026-12-29T00:59:59.000Z", "2026-12-29" },
    { "EST5", "2026-12-29T00:30:00.000Z", "2026-12-28" }, /* half past seven in the evening */
    { "EST5", "soon", "" },
  };
  for (size_t i = 0; i < sizeof C / sizeof *C; i++) {
    setenv("TZ", C[i][0], 1);
    tzset();
    cJSON *v = cJSON_CreateObject();
    cJSON_AddStringToObject(v, "released", C[i][1]);
    char day[16];
    int has = sb_video_air_day(v, day);
    CHECK(!strcmp(day, C[i][2]) && has == (*C[i][2] != 0), "%s in %s: %s", C[i][1], C[i][0], day);
    cJSON_Delete(v);
  }
  unsetenv("TZ");
  tzset();
}
/* an episode without a date: out by the time a later one is, never when no later one has a date */
static int out_of(const cJSON *videos, const char *id, time_t now) {
  const cJSON *v;
  cJSON_ArrayForEach(v, videos)
    if (!strcmp(js_str(v, "id", ""), id))
      return sb_video_out(v, now);
  return -1;
}
static void test_undated(void) {
  cJSON *v = list_of("0:1 0:2 1:1 1:2 1:3 2:1 2:2 3:1"), *e;
  cJSON_ArrayForEach(e, v) {
    const char *id = js_str(e, "id", "");
    if (!strcmp(id, "tt1:0:2") || !strcmp(id, "tt1:1:2") || !strcmp(id, "tt1:2:1") || !strcmp(id, "tt1:3:1"))
      cJSON_DeleteItemFromObject(e, "released");
    if (!strcmp(id, "tt1:2:2"))
      cJSON_ReplaceItemInObject(e, "released", cJSON_CreateString("2030-01-01T00:00:00.000Z"));
  }
  time_t then = 1893456000; /* 2030-01-01 */
  for (int again = 0; again < 2; again++) {
    sb_videos_undated(v);
    CHECK(out_of(v, "tt1:1:2", NOW) == 1, "between two that are out");
    CHECK(out_of(v, "tt1:2:1", NOW) == 0 && out_of(v, "tt1:2:1", then) == 1, "before one still to come: with it");
    CHECK(out_of(v, "tt1:3:1", NOW) == 0 && out_of(v, "tt1:3:1", then) == 0, "the first of a season only announced");
    CHECK(out_of(v, "tt1:0:2", NOW) == 1, "a special keeps its own rule");
  }
  cJSON_ArrayForEach(e, v)
    cJSON_DeleteItemFromObject(e, "released");
  sb_videos_undated(v);
  CHECK(out_of(v, "tt1:3:1", NOW) == 1 && out_of(v, "tt1:1:1", NOW) == 1, "a list without dates");
  cJSON_Delete(v);
  sb_videos_undated(NULL);
}
static time_t utc(int y, int mo, int d, int h, int mi) {
  struct tm tm = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi };
  return timegm(&tm);
}
static void test_countdown(void) {
  static const struct {
    const char *tz;
    int now[5], at[5], unit, n;
  } C[] = {
    { "UTC0", { 2026, 12, 26, 10, 0 }, { 2027, 1, 2, 9, 0 }, AIRS_DAYS, 7 },
    { "UTC0", { 2026, 12, 26, 10, 0 }, { 2026, 12, 27, 11, 0 }, AIRS_TOMORROW, 1 },
    { "UTC0", { 2026, 12, 26, 10, 0 }, { 2026, 12, 27, 10, 0 }, AIRS_TOMORROW, 1 }, /* a day to the minute */
    { "UTC0", { 2026, 12, 26, 10, 0 }, { 2026, 12, 27, 9, 59 }, AIRS_HOURS, 24 },
    { "UTC0", { 2026, 12, 26, 10, 0 }, { 2026, 12, 26, 15, 0 }, AIRS_HOURS, 5 },
    { "UTC0", { 2026, 12, 26, 10, 0 }, { 2026, 12, 26, 10, 1 }, AIRS_HOURS, 1 },
    { "UTC0", { 2026, 12, 26, 10, 0 }, { 2026, 12, 26, 10, 0 }, AIRS_NOT, 0 }, /* out */
    { "UTC0", { 2026, 12, 26, 10, 0 }, { 2027, 1, 9, 23, 0 }, AIRS_DAYS, 14 },
    { "UTC0", { 2026, 12, 26, 10, 0 }, { 2027, 1, 10, 1, 0 }, AIRS_NOT, 0 }, /* too far */
    /* a date alone (midnight UTC): the day written, in the viewer's calendar, never hours */
    { "UTC0", { 2026, 12, 26, 23, 0 }, { 2026, 12, 27, 0, 0 }, AIRS_TOMORROW, 1 },
    { "EST5", { 2026, 12, 26, 15, 0 }, { 2026, 12, 27, 0, 0 }, AIRS_TOMORROW, 1 },
    { "JST-9", { 2026, 12, 26, 16, 0 }, { 2026, 12, 27, 0, 0 }, AIRS_TODAY, 0 }, /* 1:00 of the 27th there */
    /* a time: the day it is where the viewer is */
    { "EST5", { 2026, 12, 26, 15, 0 }, { 2026, 12, 29, 2, 0 }, AIRS_DAYS, 2 }, /* 21:00 of the 28th there */
    { "JST-9", { 2026, 12, 26, 14, 0 }, { 2026, 12, 28, 16, 0 }, AIRS_DAYS, 3 }, /* 1:00 of the 29th there */
    /* the clocks change in between: 23 and 25 hour days */
    { "CET-1CEST,M3.5.0,M10.5.0/3", { 2026, 3, 27, 22, 30 }, { 2026, 3, 29, 22, 15 }, AIRS_DAYS, 3 },
    { "CET-1CEST,M3.5.0,M10.5.0/3", { 2026, 10, 24, 21, 30 }, { 2026, 10, 26, 22, 30 }, AIRS_DAYS, 2 },
  };
  for (size_t i = 0; i < sizeof C / sizeof *C; i++) {
    setenv("TZ", C[i].tz, 1);
    tzset();
    const int *a = C[i].now, *b = C[i].at;
    time_t now = utc(a[0], a[1], a[2], a[3], a[4]), at = utc(b[0], b[1], b[2], b[3], b[4]);
    int n, unit = sb_airs_in(now, at, &n);
    CHECK(unit == C[i].unit && n == C[i].n, "countdown %zu: %d %d, want %d %d", i, unit, n, C[i].unit, C[i].n);
    /* the time it says it changes at is the first second with another answer (or the next midnight, which may say the
       same), and following it ends when the episode is out */
    int steps = 0;
    for (time_t t = now, c; (c = sb_airs_change(t, at)) && steps < 100; t = c, steps++) {
      int n0, n1, u0 = sb_airs_in(t, at, &n0), u1 = sb_airs_in(c - 1, at, &n1);
      CHECK(c > t && c <= at && u0 == u1 && n0 == n1, "countdown %zu, step %d: %d %d, then %d %d", i, steps, u0, n0, u1,
            n1);
      if (c == at)
        CHECK(!sb_airs_change(c, at) && sb_airs_in(c, at, &n0) == AIRS_NOT, "countdown %zu: out", i);
    }
    CHECK(steps < 45, "countdown %zu: %d steps", i, steps);
  }
  unsetenv("TZ");
  tzset();
}

int main(void) {
  static const char *const TBA[] = { "{\"name\":\"TBA\"}",     "{\"title\":\"TBA\"}",
                                     "{\"title\":\" tba 4\"}", "{\"name\":\"Pilot\",\"title\":\"TBA\"}",
                                     "{\"title\":\"Tbaby\"}",  "{}" };
  for (int i = 0; i < 6; i++) {
    cJSON *v = cJSON_Parse(TBA[i]);
    if (sb_video_is_tba(v) != (i < 3)) {
      printf("an episode without a name yet: %s\n", TBA[i]);
      return 1;
    }
    cJSON_Delete(v);
  }
  CHECK(!credit_prompt_due(1320, 1235, 1, 0, 0), "85 seconds left without markers");
  CHECK(credit_prompt_due(1320, 1305, 1, 0, 0), "15 seconds left");
  CHECK(!credit_prompt_due(1320, 1318, 1, 0, 0), "too late to start");
  CHECK(credit_prompt_due(1320, 1235, 1, 1, 1235), "real credits");
  CHECK(!credit_prompt_due(1320, 1305, 1, 1, 1310), "wait for late credits");
  CHECK(credit_prompt_due(7200, 7115, 0, 0, 0), "movie recommendations");
  CHECK(episode_credit_lead(85) == 15 && episode_credit_lead(12) == 12, "learned estimate");
  CHECK(episode_over(1, 1240, 1235, 0) && !episode_over(1, 1230, 1235, 0), "an episode's credits");
  CHECK(!episode_over(1, 1240, -1, 0) && !episode_over(1, 1240, 0, 0), "nobody says when they start");
  CHECK(episode_over(1, 1300, 1310, 1) && episode_over(0, 7000, -1, 1), "at the end");
  CHECK(!episode_over(0, 6600, 6500, 0), "a film's credits");
  CHECK(sb_at_end(95.1, 100) && !sb_at_end(95, 100) && !sb_at_end(5, 0), "95 %%");
  test_series_next();
  test_beside();
  test_finished();
  test_air_day();
  test_undated();
  test_equivalence();
  test_other_writers();
  test_long_series();
  test_huge_title();
  test_invalidation();
  test_many_titles();
  test_soon();
  test_countdown();
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
