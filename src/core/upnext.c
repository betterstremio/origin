#include "core/upnext.h"
#include "core/json.h"
#include "core/reltime.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

int sb_video_is_tba(const cJSON *v) {
  const char *n = js_str(v, "name", "");
  while (*n == ' ')
    n++;
  return !strncasecmp(n, "TBA", 3) && (n[3] == 0 || n[3] == ' ');
}
int sb_video_release_at(const cJSON *v, time_t *out) {
  const char *keys[2] = { "released", "firstAired" };
  int found = 0;
  for (int i = 0; i < 2; i++) {
    time_t at;
    if (sb_parse_release(js_str(v, keys[i], NULL), &at) && (!found || at > *out)) {
      *out = at;
      found = 1;
    }
  }
  return found;
}

#define MAX_ORDERED 1024
typedef struct {
  double s, e;
  int i;
  const cJSON *v;
} Ord;
static int cmp_ord(const void *a, const void *b) {
  const Ord *x = a, *y = b;
  if (x->s != y->s)
    return x->s < y->s ? -1 : 1;
  if (x->e != y->e)
    return x->e < y->e ? -1 : 1;
  return x->i < y->i ? -1 : x->i > y->i ? 1 : 0;
}
int sb_ordered_videos(const cJSON *videos, const cJSON **out, int max) {
  Ord o[MAX_ORDERED];
  int n = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    if (n >= max || n >= MAX_ORDERED)
      break;
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(v, "season"), *e = cJSON_GetObjectItemCaseSensitive(v, "episode");
    int both = cJSON_IsNumber(s) && cJSON_IsNumber(e);
    o[n] = (Ord){ both ? s->valuedouble : -1e18, both ? e->valuedouble : -1e18, n, v };
    n++;
  }
  qsort(o, (size_t)n, sizeof o[0], cmp_ord);
  for (int i = 0; i < n; i++)
    out[i] = o[i].v;
  return n;
}
static int b64dec(const char *s, unsigned char *out, int cap) {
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

enum { PH_SETUP, PH_MAP, PH_NV, PH_WE, PH_CUR, PH_BEST };
typedef struct {
  char id[64], cur[80];
  unsigned lv, mrev, stamp;
  const cJSON *l, *videos; /* what the cursors point into: used only while these are still the current ones */
  int nv, phase, own;
  int *flags;
  const cJSON **wp; /* the videos the bitfield marks */
  int nw;
  const cJSON *vn, *en; /* the video being read and the entry it is compared with */
  int k, j, mid;
  double cs, ce, bs, be;
  int curDone, haveBest;
  char bestId[80];
} Scan;

static int spend(long *work, long n) {
  if (*work < n)
    return 0;
  *work -= n;
  return 1;
}
static void rewind_videos(Scan *s) {
  s->vn = s->videos ? s->videos->child : NULL;
  s->en = NULL;
  s->k = s->j = s->mid = 0;
}
static long setup_cost(int nv) {
  int n = nv < MAX_ORDERED ? nv : MAX_ORDERED, lg = 0;
  while ((1 << lg) < n)
    lg++;
  return (long)n * (lg + 2) + 128;
}
/* the bitfield "<anchor video id>:<anchor index+1>:<base64(zlib(bits))>", read in one piece (bounded by 1024 videos) */
static int setup_bits(Scan *s, const char *str) {
  const cJSON *ord[MAX_ORDERED];
  int nid = sb_ordered_videos(s->videos, ord, MAX_ORDERED);
  char buf[4096];
  snprintf(buf, sizeof buf, "%s", str);
  char *last = strrchr(buf, ':');
  if (!last || !nid)
    return 0;
  *last = 0;
  char *b64 = last + 1, *c2 = strrchr(buf, ':');
  if (!c2)
    return 0;
  *c2 = 0;
  int alen = atoi(c2 + 1);
  unsigned char comp[4096], bytes[4096];
  int cn = b64dec(b64, comp, sizeof comp);
  uLongf bn = sizeof bytes;
  if (cn <= 0 || uncompress(bytes, &bn, comp, (uLong)cn) != Z_OK)
    return 0;
  int ai = -1;
  for (int i = 0; i < nid; i++)
    if (!strcmp(js_str(ord[i], "id", ""), buf)) {
      ai = i;
      break;
    }
  if (ai < 0)
    return 0;
  int off = alen - ai - 1;
  s->wp = malloc(sizeof *s->wp * (size_t)nid);
  if (!s->wp)
    return -1;
  for (int i = 0; i < nid; i++) {
    int p = i + off;
    if (p >= 0 && p < nid && (p >> 3) < (int)bn && ((bytes[p >> 3] >> (p & 7)) & 1))
      s->wp[s->nw++] = ord[i];
  }
  return 0;
}
int sb_watched_bits_any(const char *str) {
  const char *b64 = str ? strrchr(str, ':') : NULL;
  if (!b64)
    return 0;
  unsigned char comp[4096], bytes[4096];
  int cn = b64dec(b64 + 1, comp, sizeof comp);
  uLongf bn = sizeof bytes;
  if (cn <= 0 || uncompress(bytes, &bn, comp, (uLong)cn) != Z_OK)
    return 0;
  for (uLongf i = 0; i < bn; i++)
    if (bytes[i])
      return 1;
  return 0;
}
/* 1: the flags are complete; 0: out of budget; -1: no memory */
static int map_run(Scan *s, const cJSON *st, long *work) {
  if (s->phase == PH_SETUP) {
    const char *str = js_str(st, "watched", "");
    if (*str && s->nv) {
      if (!spend(work, setup_cost(s->nv)))
        return 0;
      if (setup_bits(s, str) < 0)
        return -1;
    }
    s->phase = PH_MAP;
    rewind_videos(s);
  }
  if (s->phase == PH_MAP) {
    while (s->nw && s->vn) {
      const char *id = js_str(s->vn, "id", "");
      if (!s->mid) {
        s->mid = 1;
        s->j = 0;
      }
      for (; s->j < s->nw; s->j++) {
        if (!spend(work, 1))
          return 0;
        if (!strcmp(js_str(s->wp[s->j], "id", ""), id)) {
          s->flags[s->k] = 1;
          break;
        }
      }
      s->vn = s->vn->next;
      s->k++;
      s->mid = 0;
    }
    s->phase = PH_NV;
    rewind_videos(s);
  }
  if (s->phase == PH_NV) {
    const cJSON *ne = js_arr(st, "nvEps");
    while (ne && ne->child && s->vn) {
      const cJSON *se = cJSON_GetObjectItemCaseSensitive(s->vn, "season"),
                  *ep = cJSON_GetObjectItemCaseSensitive(s->vn, "episode");
      int has = cJSON_IsNumber(se) && cJSON_IsNumber(ep);
      char key[48] = "";
      if (has)
        snprintf(key, sizeof key, "%d:%d", (int)se->valuedouble, (int)ep->valuedouble);
      if (!s->mid) {
        if (!spend(work, 1))
          return 0;
        s->mid = 1;
        s->en = ne->child;
      }
      for (; has && s->en; s->en = s->en->next) {
        if (!spend(work, 1))
          return 0;
        if (cJSON_IsString(s->en) && !strcmp(s->en->valuestring, key)) {
          s->flags[s->k] = 1;
          break;
        }
      }
      s->vn = s->vn->next;
      s->k++;
      s->mid = 0;
    }
    s->phase = PH_WE;
    rewind_videos(s);
  }
  if (s->phase == PH_WE) {
    const cJSON *we = js_arr(st, "watchedEpisodes");
    while (we && we->child && s->vn) {
      const char *id = js_str(s->vn, "id", "");
      if (!s->mid) {
        if (!spend(work, 1))
          return 0;
        s->mid = 1;
        s->en = we->child;
      }
      for (; s->en; s->en = s->en->next) {
        if (!spend(work, 1))
          return 0;
        if (cJSON_IsString(s->en) && !strcmp(s->en->valuestring, id)) {
          s->flags[s->k] = 1;
          break;
        }
      }
      s->vn = s->vn->next;
      s->k++;
      s->mid = 0;
    }
    s->phase = PH_CUR;
    rewind_videos(s);
  }
  return 1;
}
void sb_watched_map(const cJSON *lit, const cJSON *videos, int *flags) {
  Scan s = { .l = lit, .videos = videos, .nv = cJSON_GetArraySize(videos), .flags = flags };
  for (int i = 0; i < s.nv; i++)
    flags[i] = 0;
  rewind_videos(&s);
  long work = LONG_MAX;
  map_run(&s, js_obj(lit, "state"), &work);
  free(s.wp);
}
/* 1: done; 0: out of budget; -1: no memory */
static int scan_run(Scan *s, long *work, time_t now) {
  const cJSON *st = js_obj(s->l, "state");
  int r = map_run(s, st, work);
  if (r <= 0)
    return r;
  if (s->phase == PH_CUR) {
    double to = js_num(st, "timeOffset", 0), d = js_num(st, "duration", 0);
    while (s->cur[0] && s->vn) {
      if (!spend(work, 1))
        return 0;
      if (!strcmp(js_str(s->vn, "id", ""), s->cur)) {
        s->cs = js_num(s->vn, "season", -1);
        s->ce = js_num(s->vn, "episode", 0);
        s->curDone = s->flags[s->k] || (to > 0 && d > 0 && to > d * 0.96);
      }
      s->vn = s->vn->next;
      s->k++;
    }
    s->phase = PH_BEST;
    rewind_videos(s);
  }
  while (s->cs > 0 && s->curDone && s->vn) {
    if (!spend(work, 1))
      return 0;
    const cJSON *v = s->vn;
    double se = js_num(v, "season", -1), ep = js_num(v, "episode", 0);
    int seen = s->flags[s->k];
    time_t released;
    s->vn = v->next;
    s->k++;
    if (!js_str(v, "id", "")[0] || seen || se <= 0 || !(se > s->cs || (se == s->cs && ep > s->ce)) ||
        sb_video_is_tba(v) || !sb_video_release_at(v, &released) || released > now)
      continue;
    if (!s->haveBest || se < s->bs || (se == s->bs && ep < s->be)) {
      s->haveBest = 1;
      s->bs = se;
      s->be = ep;
      snprintf(s->bestId, sizeof s->bestId, "%s", js_str(v, "id", ""));
    }
  }
  return 1;
}

#define SCANS 8
static Scan *scans[SCANS];
static unsigned scanStamp;
static void scan_free(int i) {
  if (!scans[i])
    return;
  if (scans[i]->own)
    free(scans[i]->flags);
  free(scans[i]->wp);
  free(scans[i]);
  scans[i] = NULL;
}
void sb_next_scan_forget(const char *id) {
  char key[64];
  snprintf(key, sizeof key, "%s", id);
  for (int i = 0; i < SCANS; i++)
    if (scans[i] && !strcmp(scans[i]->id, key))
      scan_free(i);
}
void sb_next_scan_reset(void) {
  for (int i = 0; i < SCANS; i++)
    scan_free(i);
}
int sb_next_scans_open(void) {
  int n = 0;
  for (int i = 0; i < SCANS; i++)
    n += scans[i] != NULL;
  return n;
}
static Scan *scan_new(const cJSON *l, const cJSON *videos, unsigned lv, unsigned mrev, const char *id,
                      const char *cur) {
  Scan *s = calloc(1, sizeof *s);
  if (!s)
    return NULL;
  int nv = cJSON_GetArraySize(videos);
  s->flags = calloc(nv > 0 ? (size_t)nv : 1, sizeof *s->flags);
  if (!s->flags) {
    free(s);
    return NULL;
  }
  s->own = 1;
  snprintf(s->id, sizeof s->id, "%s", id);
  snprintf(s->cur, sizeof s->cur, "%s", cur);
  s->lv = lv;
  s->mrev = mrev;
  s->l = l;
  s->videos = videos;
  s->nv = nv;
  s->cs = -1;
  rewind_videos(s);
  return s;
}
int sb_next_scan_step(const cJSON *l, const cJSON *videos, unsigned lv, unsigned mrev, long *work, time_t now,
                      UpNextPick *pick) {
  pick->next[0] = 0;
  pick->se = pick->ep = 0;
  for (int i = 0; i < SCANS; i++)
    if (scans[i] && scans[i]->lv != lv)
      scan_free(i);
  char id[64], cur[80];
  snprintf(id, sizeof id, "%s", js_str(l, "_id", ""));
  snprintf(cur, sizeof cur, "%s", js_str(js_obj(l, "state"), "video_id", ""));
  int at = -1, nv = cJSON_GetArraySize(videos);
  for (int i = 0; i < SCANS; i++)
    if (scans[i] && !strcmp(scans[i]->id, id) && !strcmp(scans[i]->cur, cur)) {
      at = i;
      break;
    }
  if (at >= 0 && (scans[at]->mrev != mrev || scans[at]->videos != videos || scans[at]->l != l || scans[at]->nv != nv)) {
    scan_free(at);
    at = -1;
  }
  if (*work <= 0 || (at < 0 && *work < setup_cost(nv)))
    return 0;
  if (at < 0) {
    for (int i = 0; i < SCANS && at < 0; i++)
      if (!scans[i])
        at = i;
    if (at < 0) {
      at = 0;
      for (int i = 1; i < SCANS; i++)
        if (scans[i]->stamp < scans[at]->stamp)
          at = i;
      scan_free(at);
    }
    scans[at] = scan_new(l, videos, lv, mrev, id, cur);
    if (!scans[at])
      return -1;
  }
  Scan *s = scans[at];
  s->stamp = ++scanStamp;
  int r = scan_run(s, work, now);
  if (r == 1 && s->haveBest) {
    snprintf(pick->next, sizeof pick->next, "%s", s->bestId);
    pick->se = (int)s->bs;
    pick->ep = (int)s->be;
  }
  if (r != 0)
    scan_free(at);
  return r;
}
