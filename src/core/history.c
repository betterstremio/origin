/* Outbound completions only. The profile owns the grant, the device owns the app registration. */
#include "core/history.h"
#include "core/app.h"
#include "core/store.h"
#include "core/json.h"
#include "core/net.h"
#include "core/update.h"
#include "core/i18n.h"
#include "core/kidslock.h"
#include "ui/qrcard.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define TRAKT "https://api.trakt.tv"
#define TRAKT_AUTH "https://auth.trakt.tv"
#define SIMKL "https://api.simkl.com"
#define GRANT "watchHistoryGrant"
/* What the service could not be told yet (no network, a busy service), the profile's own like the grant: it is kept
   with the state, so it goes out after the app was closed too */
#define WAITING "watchHistoryWaiting"
#define WAITING_MAX 200
#define BATCH 50 /* titles in one request */
/* Origin's own Simkl application (AUTH V2, sign-in by a code: the id is public and there is no secret). "": none, and
   Connect Simkl then needs the device's own history-apps.json, as Trakt always does (its sign-in takes a secret) */
#ifndef SIMKL_CLIENT_ID
#define SIMKL_CLIENT_ID "0ff1dd67fb2263c25e380255adab956e79ac8d4f56ea9e43675cb351e08329de"
#endif

static struct {
  int service, busy, done;
  char client[128], secret[128], code[256];
  double until, next, interval;
  void (*changed)(void);
} pair;
static uintptr_t generation;
static double boxAt, boxPeek; /* what waits is sent again then (0: now); and looked at again then */

static void simkl_url(char *out, size_t cap, const char *path, const char *client) {
  snprintf(out, cap, SIMKL "%s?client_id=%s&app-name=stremio-origin&app-version=%s",
           path, client, update_current());
}

static unsigned simkl_post(const char *client, const char *path, const char *form, NetCb cb, void *ud) {
  char url[640], agent[128];
  simkl_url(url, sizeof url, path, client);
  snprintf(agent, sizeof agent, "User-Agent: stremio-origin/%s", update_current());
  return net_post_hdr_t(url, form, "application/x-www-form-urlencoded", agent, 12000, cb, ud);
}

static int valid(const char *s, size_t cap) {
  return s && *s && strlen(s) < cap &&
         strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~") == strlen(s);
}

/* Never ship a shared client secret. The device owner's private registration, read from its file. */
static int registration_file(int service, char *client, char *secret) {
  char path[1440], buf[2048];
  snprintf(path, sizeof path, "%s/history-apps.json", store_data_dir());
  FILE *f = fopen(path, "rb");
  if (!f)
    return 0;
  size_t n = fread(buf, 1, sizeof buf - 1, f);
  fclose(f);
  buf[n] = 0;
  cJSON *j = cJSON_Parse(buf);
  const char *id = js_str(j, service == HISTORY_TRAKT ? "trakt_client_id" : "simkl_client_id", "");
  const char *key = js_str(j, "trakt_client_secret", "");
  int ok = valid(id, 128) && (service == HISTORY_SIMKL || valid(key, 128));
  if (ok) {
    strcpy(client, id);
    if (service == HISTORY_TRAKT)
      strcpy(secret, key);
  }
  cJSON_Delete(j);
  return ok;
}

static int registration(int service, char *client, char *secret) {
  if (registration_file(service, client, secret))
    return 1;
  if (service != HISTORY_SIMKL || !valid(SIMKL_CLIENT_ID, 128))
    return 0;
  strcpy(client, SIMKL_CLIENT_ID);
  return 1;
}
int history_registered(int service) {
  char client[128], secret[128];
  return registration(service, client, secret);
}

int history_service(void) {
  const cJSON *g = store_node(GRANT);
  if (!valid(js_str(g, "token", ""), 512) || !valid(js_str(g, "client", ""), 128))
    return HISTORY_OFF;
  const char *service = js_str(g, "service", "");
  return !strcmp(service, "trakt") ? HISTORY_TRAKT : !strcmp(service, "simkl") ? HISTORY_SIMKL : HISTORY_OFF;
}

void history_cancel(void) {
  generation++;
  memset(&pair, 0, sizeof pair);
}

static unsigned moved; /* times another profile came into use, or the account was disconnected */
static int boxOut;
static int out; /* requests on their way for the profile in use */
static unsigned gone; /* `moved` at the last time it was disconnected: what was sent before is no longer of interest */
void history_disconnect(void) {
  history_cancel();
  gone = ++moved;
  boxOut = out = 0;
  store_remove(WAITING);
  boxAt = boxPeek = 0;
  if (!store_disconnect_scoped_key(GRANT))
    toast(T("Could not save disconnect. Retrying…"), 4000, NULL);
}

static cJSON *make_grant(int service, const char *client, const cJSON *reply) {
  const char *token = js_str(reply, "access_token", "");
  if (!valid(token, 512))
    return 0;
  cJSON *g = cJSON_CreateObject();
  if (!g || !cJSON_AddStringToObject(g, "client", client) ||
      !cJSON_AddStringToObject(g, "service", service == HISTORY_TRAKT ? "trakt" : "simkl") ||
      !cJSON_AddStringToObject(g, "token", token)) {
    cJSON_Delete(g);
    return 0;
  }
  const char *refresh = js_str(reply, "refresh_token", "");
  if (valid(refresh, 512)) {
    cJSON_AddStringToObject(g, "refresh", refresh);
    cJSON_AddNumberToObject(g, "expires", time(NULL) + js_num(reply, "expires_in", 86400));
  }
  return g;
}

static int has_write_scope(const char *scopes) {
  while (*scopes) {
    size_t n = strcspn(scopes, " ");
    if (n == strlen("media:write") && !memcmp(scopes, "media:write", n))
      return 1;
    scopes += n;
    scopes += strspn(scopes, " ");
  }
  return 0;
}

static void paired(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((uintptr_t)ud != generation)
    return;
  pair.busy = 0;
  if (pair.service == HISTORY_TRAKT && (status == 404 || status == 409 || status == 410 || status == 418)) {
    history_cancel();
    qrcard_close();
    toast(status == 418 ? T("Sign-in declined") : T("Code no longer valid. Try again"), 3500, NULL);
    return;
  }
  if (pair.service == HISTORY_SIMKL && (status == 400 || status == 401)) {
    cJSON *j = body ? net_json(body) : NULL;
    const char *err = js_str(j, "error", "");
    int slow = !strcmp(err, "slow_down");
    int expired = !strcmp(err, "expired_token");
    int stop = status == 401 || (!slow && strcmp(err, "authorization_pending"));
    net_json_free(j);
    if (stop) {
      history_cancel();
      qrcard_close();
      toast(expired ? T("Code expired. Try again") : T("Check the Simkl app registration and request a new code"), 3500,
            NULL);
      return;
    }
    if (slow)
      pair.interval += 5;
  }
  if (status == 429)
    pair.interval += 5;
  if (status == 200 && body) {
    cJSON *j = net_json(body);
    if (pair.service == HISTORY_SIMKL && !has_write_scope(js_str(j, "scope", ""))) {
      net_json_free(j);
      history_cancel();
      qrcard_close();
      toast(T("Simkl did not grant permission to update history"), 3500, NULL);
      return;
    }
    cJSON *g = make_grant(pair.service, pair.client, j);
    pair.done = g && store_set_node(GRANT, g);
    net_json_free(j);
    if (pair.done)
      boxAt = boxPeek = 0; /* (what waited for a sign-in goes) */
    if (pair.done && pair.changed)
      pair.changed();
  }
  pair.next = app_now() + pair.interval;
}

static int poll_code(void *ud) {
  if ((uintptr_t)ud != generation)
    return 0;
  if (pair.done)
    return 1;
  if (app_now() >= pair.until) {
    history_cancel();
    qrcard_close();
    toast(T("Code expired. Try again"), 3000, NULL);
    return 0;
  }
  if (pair.busy || app_now() < pair.next)
    return 0;
  char buf[640];
  pair.next = app_now() + pair.interval;
  if (pair.service == HISTORY_SIMKL) {
    snprintf(buf, sizeof buf, "grant_type=urn%%3Aietf%%3Aparams%%3Aoauth%%3Agrant-type%%3Adevice_code"
             "&client_id=%s&device_code=%s", pair.client, pair.code);
    pair.busy = !!simkl_post(pair.client, "/oauth2/token", buf, paired, ud);
  } else {
    snprintf(buf, sizeof buf, "{\"code\":\"%s\",\"client_id\":\"%s\",\"client_secret\":\"%s\"}",
             pair.code, pair.client, pair.secret);
    pair.busy = !!net_post_json(TRAKT_AUTH "/oauth/device/token", buf, paired, ud);
  }
  return 0;
}

static void dismissed(void *ud) {
  if ((uintptr_t)ud == generation)
    history_cancel();
}

static void got_code(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((uintptr_t)ud != generation)
    return;
  int trakt = pair.service == HISTORY_TRAKT;
  cJSON *j = status == 200 && body ? net_json(body) : NULL;
  const char *code = js_str(j, "user_code", "");
  const char *device = js_str(j, "device_code", "");
  if (!valid(code, 32) || !valid(device, sizeof pair.code)) {
    history_cancel();
    toast(T("Could not get a sign-in code"), 3500, NULL);
  } else {
    strcpy(pair.code, device);
    pair.interval = js_num(j, "interval", 5);
    if (pair.interval < 5)
      pair.interval = 5;
    pair.next = app_now() + pair.interval;
    pair.until = app_now() + js_num(j, "expires_in", 600);
    char title[80];
    snprintf(title, sizeof title, "%s — %s", trakt ? "Trakt" : "Simkl", code);
    QrCardOpts card = {0};
    card.title = title;
    card.sub = T("Enter this code to share completed movies and episodes from this profile");
    const char *verify = js_str(j, "verification_url", "");
    const char *auth_base = TRAKT_AUTH "/";
    if (strncmp(verify, auth_base, strlen(auth_base)))
      verify = TRAKT_AUTH "/activate";
    card.url = trakt ? verify : "https://simkl.com/pin/";
    card.check = poll_code;
    card.doneTitle = T("Watch history connected");
    card.doneHold = 1.5f;
    card.onClosing = dismissed;
    card.onClose = dismissed;
    card.ud = ud;
    qrcard_show(&card);
  }
  if (j)
    net_json_free(j);
}

static void switched(const char *from, const char *to);
void history_connect(int service, void (*changed)(void)) {
  store_scope_observe(switched);
  history_cancel();
  if (device_kids_active())
    return;
  if (!registration(service, pair.client, pair.secret)) {
    toast(T("Set up this service in history-apps.json first"), 4000, NULL);
    return;
  }
  pair.service = service;
  pair.changed = changed;
  char buf[640];
  if (service == HISTORY_SIMKL) {
    snprintf(buf, sizeof buf, "client_id=%s&scope=media%%3Awrite", pair.client);
    pair.busy = !!simkl_post(pair.client, "/oauth2/device", buf, got_code, (void *)generation);
  } else {
    snprintf(buf, sizeof buf, "{\"client_id\":\"%s\"}", pair.client);
    pair.busy = !!net_post_json(TRAKT_AUTH "/oauth/device/code", buf, got_code, (void *)generation);
  }
  toast(pair.busy ? T("Requesting sign-in code…") : T("Could not get a sign-in code"), 2500, NULL);
  pair.busy = 0;
}

typedef struct {
  char imdb[24];
  int season, episode; /* episode 0: a film */
  double at; /* when it was seen (unix time) */
  int asked; /* it was sent, and nothing said whether it was taken: a time-out, an answer that got lost */
} Seen;
typedef struct {
  int n, service, kept; /* kept: they are in WAITING, and leave it once they are in */
  int away; /* of a profile that is not in use: WAITING is another one's */
  unsigned moved;
  unsigned long long token; /* token_mark */
  Seen s[];
} Sent;
static int boxTries;
/* told, but their profile was put aside meanwhile: they leave its list when it is back */
static Seen told[BATCH];
static int ntold;

static cJSON *child_of(cJSON *arr, const char *key, int number, const char *imdb) {
  cJSON *o;
  cJSON_ArrayForEach(o, arr)
    if (imdb ? !strcmp(js_str(js_obj(o, "ids"), "imdb", ""), imdb) : (int)js_num(o, key, -1) == number)
      return o;
  o = cJSON_CreateObject();
  if (imdb)
    cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "ids"), "imdb", imdb);
  else
    cJSON_AddNumberToObject(o, key, number);
  cJSON_AddItemToArray(arr, o);
  return o;
}
static cJSON *list_of(cJSON *o, const char *key) {
  cJSON *a = cJSON_GetObjectItemCaseSensitive(o, key);
  return a ? a : cJSON_AddArrayToObject(o, key);
}
static void iso_time(double at, char *out, size_t cap) {
  time_t t = (time_t)at;
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(out, cap, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
}
/* one request for all of them; one seen a while ago says when (the service takes the rest as seen now, whatever this
   device's clock says) */
static char *payload_of(int service, const Seen *s, int n) {
  cJSON *o = cJSON_CreateObject();
  double now = (double)time(NULL);
  for (int i = 0; i < n; i++) {
    cJSON *x;
    if (s[i].episode) {
      x = child_of(list_of(o, "shows"), NULL, 0, s[i].imdb);
      if (service == HISTORY_SIMKL && !cJSON_GetObjectItemCaseSensitive(x, "use_tvdb_anime_seasons"))
        cJSON_AddTrueToObject(x, "use_tvdb_anime_seasons"); /* (else it reads an anime's numbers as AniDB's, where each
                                                               season is a title of its own; other shows: no effect) */
      x = child_of(list_of(x, "seasons"), "number", s[i].season, NULL);
      x = child_of(list_of(x, "episodes"), "number", s[i].episode, NULL);
    } else
      x = child_of(list_of(o, "movies"), NULL, 0, s[i].imdb);
    if (now - s[i].at > 600 && s[i].at > 1.7e9 && !cJSON_GetObjectItemCaseSensitive(x, "watched_at")) {
      char iso[40];
      iso_time(s[i].at, iso, sizeof iso);
      cJSON_AddStringToObject(x, "watched_at", iso);
    }
  }
  char *out = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  return out;
}
static int same_seen(const cJSON *w, const Seen *s) {
  return !strcmp(js_str(w, "i", ""), s->imdb) && (int)js_num(w, "s", 0) == s->season &&
         (int)js_num(w, "e", 0) == s->episode && js_num(w, "t", 0) == s->at;
}
/* WAITING with n more (one that is there already: with its `asked` as it is now), or without them */
static void waiting_change(const Seen *s, int n, int add) {
  const cJSON *old = store_node(WAITING);
  cJSON *a = cJSON_IsArray(old) ? cJSON_Duplicate(old, 1) : cJSON_CreateArray();
  int had = cJSON_GetArraySize(a);
  for (int i = 0; a && i < n; i++) {
    cJSON *w;
    int k = 0;
    cJSON_ArrayForEach(w, a) {
      if (same_seen(w, &s[i]))
        break;
      k++;
    }
    if (w && !add)
      cJSON_DeleteItemFromArray(a, k);
    else if (w) {
      cJSON_DeleteItemFromObjectCaseSensitive(w, "a");
      if (s[i].asked)
        cJSON_AddNumberToObject(w, "a", 1);
    }
    if (w || !add)
      continue;
    if (cJSON_GetArraySize(a) >= WAITING_MAX)
      cJSON_DeleteItemFromArray(a, 0); /* (the oldest goes) */
    w = cJSON_CreateObject();
    cJSON_AddStringToObject(w, "i", s[i].imdb);
    if (s[i].episode) {
      cJSON_AddNumberToObject(w, "s", s[i].season);
      cJSON_AddNumberToObject(w, "e", s[i].episode);
    }
    cJSON_AddNumberToObject(w, "t", s[i].at);
    if (s[i].asked)
      cJSON_AddNumberToObject(w, "a", 1);
    cJSON_AddItemToArray(a, w);
  }
  if (!a || (!cJSON_GetArraySize(a) && !had)) {
    cJSON_Delete(a);
    return;
  }
  if (!cJSON_GetArraySize(a)) {
    cJSON_Delete(a);
    store_remove(WAITING);
  } else if (!store_set_node(WAITING, a))
    cJSON_Delete(a);
}
/* the next try: half a minute, then twice as long each time, up to an hour */
static void box_later(void) {
  boxAt = app_now() + (boxTries > 6 ? 3600 : 30 << boxTries);
  boxTries++;
}
static void keep(const Seen *s, int n) {
  waiting_change(s, n, 1);
  if (!boxOut && boxAt <= app_now()) {
    boxTries = 0;
    box_later();
  }
}

/* The service may end a token before the day it gave: that day was counted from this device's clock, which can have
   been ahead. The first refusal asks for a new token; asking the viewer to connect again is for the one after it, with
   no title taken in between, and for a renewal that is refused */
static unsigned long long refused; /* the token that was turned down (token_mark) */
static int refusals;
static unsigned long long token_mark(const cJSON *g) {
  unsigned long long h = 14695981039346656037ull;
  for (const char *p = js_str(g, "token", ""); *p; p++)
    h = (h ^ (unsigned char)*p) * 1099511628211ull;
  return h;
}
static void token_refused(unsigned long long token) {
  const cJSON *g = store_node(GRANT);
  if (!refusals && valid(js_str(g, "refresh", ""), 512)) {
    refusals = 1;
    refused = token;
    boxAt = boxPeek = 0; /* (what waits asks for the new token) */
    return;
  }
  boxAt = app_now() + 86400;
  toast(T("Reconnect watch history in Settings"), 3500, NULL);
}
/* Signing out of the account takes the grant and WAITING out of the store: a title that is still on its way then is
   forgotten as well (it would wait, and go to the next account) */
static void signed_out(void) {
  if (!out || store_node(GRANT))
    return;
  gone = ++moved;
  out = boxOut = 0;
  boxAt = boxPeek = 0;
}
/* a web page: a filter's, a hotspot's or the service's front, whatever its status says. Not the service's own answer */
static int web_page(const unsigned char *b, size_t n) {
  while (n && (*b <= ' ' || *b == 0xef || *b == 0xbb || *b == 0xbf))
    b++, n--;
  return n && *b == '<';
}
/* Simkl takes one write at a time for each user: while another app's runs it answers 400 "rate_limit", and 412 when it
   rests an app that wrote too much. Both pass */
static int simkl_busy(int status, const unsigned char *body) {
  if (status != 400 && status != 412)
    return 0;
  cJSON *j = body ? net_json(body) : NULL;
  int busy = status == 412 || !strcasecmp(js_str(j, "error", ""), "rate_limit");
  if (j)
    net_json_free(j);
  return busy;
}
/* 412 is also its answer to an app it takes no writes from any more: after some hours of it the viewer is told, once.
   What was watched goes on waiting */
#define REST_S (6 * 3600)
static double restFrom;
static void rested(int status) {
  if (status != 412) {
    if (status >= 200 && status < 300)
      restFrom = 0;
    return;
  }
  double now = app_now();
  if (!restFrom)
    restFrom = now;
  else if (restFrom > 0 && now - restFrom >= REST_S) {
    toast(T("Could not sync watch history"), 3500, NULL);
    restFrom = -1;
  }
}
/* titles the service does not know. What it added says nothing: 0 is also its answer for one it has already */
static int not_found(const cJSON *j) {
  const cJSON *l;
  cJSON_ArrayForEach(l, js_obj(j, "not_found"))
    if (cJSON_IsArray(l) && cJSON_GetArraySize(l))
      return 1;
  return 0;
}
static void reported(int status, const unsigned char *body, size_t len, void *ud) {
  Sent *x = ud;
  signed_out();
  int here = !x->away && x->moved == moved, unsure = status == 0 || status == 408 || status >= 500;
  int passing = unsure || status == 429 || (status >= 400 && body && web_page(body, len)) ||
                (x->service == HISTORY_SIMKL && simkl_busy(status, body));
  cJSON *j = body && status >= 200 && status < 300 ? net_json(body) : NULL;
  int in = j && !not_found(j);
  if (x->moved < gone) {
    if (j)
      net_json_free(j);
    free(x);
    return;
  }
  if (here)
    out--;
  if (x->service == HISTORY_SIMKL)
    rested(status);
  if (x->kept)
    boxOut = 0;
  if (status == 200 && !j)
    passing = unsure = 1; /* (a hotspot's own page, or an answer cut short) */
  if (!here) { /* (its list, in its own file, is seen to when the profile is back) */
    for (int i = 0; x->kept && !passing && status != 401 && i < x->n; i++)
      told[ntold++ % BATCH] = x->s[i];
  } else if (passing || status == 401) { /* it waits: for the service, or for a new sign-in */
    for (int i = 0; i < x->n; i++)
      x->s[i].asked = unsure;
    if (!x->kept)
      keep(x->s, x->n);
    else {
      if (!unsure)
        waiting_change(x->s, x->n, 1);
      box_later();
    }
    if (status == 401 && !passing)
      token_refused(x->token);
  } else {
    if (x->kept)
      waiting_change(x->s, x->n, 0);
    boxTries = refusals = 0;
    boxAt = 0; /* it answers: the rest, or what waited, goes too */
    boxPeek = app_now() + 2;
    if (!in)
      toast(T("Could not sync watch history"), 3500, NULL);
  }
  if (j)
    net_json_free(j);
  free(x);
}

/* Trakt counts a title it is sent twice as two plays, also with the same date ("it is up to your app to verify this").
   So one that may have been taken is looked for in its history before it is sent again. Simkl leaves out a title it
   has. The hours: this device's clock can be wrong, and the first report goes without a date (payload_of) */
#define LOOK_S (6 * 3600)
#define LOOK_MAX 250
static int look_url(const Seen *s, int n, char *url, size_t cap) { /* 0: there is nothing to look for */
  double from = 0, to = 0;
  for (int i = 0; i < n; i++)
    if (s[i].asked) {
      from = !from || s[i].at < from ? s[i].at : from;
      to = s[i].at > to ? s[i].at : to;
    }
  if (!to)
    return 0;
  char a[40], b[40];
  iso_time(from > LOOK_S ? from - LOOK_S : 0, a, sizeof a);
  iso_time(to + LOOK_S, b, sizeof b);
  snprintf(url, cap, TRAKT "/sync/history?start_at=%s&end_at=%s&limit=%d", a, b, LOOK_MAX);
  return 1;
}
static double unix_time(const char *iso) { /* "2026-09-21T14:13:20.000Z" (UTC, by hand: timegm is not everywhere) */
  int y = 0, m = 0, d = 0, h = 0, min = 0, sec = 0;
  if (sscanf(iso, "%d-%d-%dT%d:%d:%d", &y, &m, &d, &h, &min, &sec) < 6 || m < 1 || m > 12)
    return 0;
  y -= m <= 2;
  int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  double days = era * 146097.0 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  return days * 86400 + h * 3600 + min * 60 + sec;
}
/* 1: that play is there (and taken out of the list: it stands for one title) */
static int in_history(cJSON *plays, const Seen *s) {
  cJSON *p;
  cJSON_ArrayForEach(p, plays) {
    const cJSON *e = js_obj(p, "episode"), *t = js_obj(p, s->episode ? "show" : "movie");
    double at = unix_time(js_str(p, "watched_at", ""));
    if (strcmp(js_str(js_obj(t, "ids"), "imdb", ""), s->imdb) || at < s->at - LOOK_S || at > s->at + LOOK_S ||
        (s->episode && ((int)js_num(e, "season", -1) != s->season || (int)js_num(e, "number", -1) != s->episode)))
      continue;
    cJSON_Delete(cJSON_DetachItemViaPointer(plays, p));
    return 1;
  }
  return 0;
}
static void looked(int status, const unsigned char *body, size_t len, void *ud) {
  Sent *x = ud;
  signed_out();
  if (x->moved != moved) { /* (disconnected; or another profile's, whose list says it is still to be looked for) */
    free(x);
    return;
  }
  out--;
  boxOut = 0;
  cJSON *j = status == 200 && body ? net_json(body) : NULL;
  int page = body && web_page(body, len);
  if (status == 401 && !page) {
    box_later();
    token_refused(x->token);
  } else if (page || (status == 200 && !cJSON_IsArray(j)) || status < 200 || status == 408 || status == 429 ||
             status >= 500)
    box_later();
  else { /* (a plain no to the question: sent, and the answer to that is what counts) */
    int left = 0;
    for (int i = 0; i < x->n; i++) {
      if (x->s[i].asked && in_history(j, &x->s[i]))
        continue;
      Seen t = x->s[left];
      x->s[left] = x->s[i];
      x->s[i] = t;
      x->s[left++].asked = 0;
    }
    if (left < x->n)
      waiting_change(x->s + left, x->n - left, 0);
    waiting_change(x->s, left, 1);
    refusals = 0;
    boxAt = 0; /* the rest goes */
    boxPeek = app_now() + 2;
  }
  if (j)
    net_json_free(j);
  free(x);
}

static void submit(int service, const cJSON *g, const Seen *s, int n, int kept, int away) {
  if (device_kids_active() || n < 1)
    return; /* (nor one that waited for a new token while Kids mode was turned on) */
  const char *client = js_str(g, "client", ""), *token = js_str(g, "token", "");
  const char *url = TRAKT "/sync/history";
  char headers[800], simkl[640], look[200];
  int looking = 0;
  if (service == HISTORY_TRAKT) {
    snprintf(headers, sizeof headers, "Authorization: Bearer %s\ntrakt-api-version: 2\ntrakt-api-key: %s",
             token, client);
    looking = look_url(s, n, look, sizeof look);
  } else {
    simkl_url(simkl, sizeof simkl, "/sync/history", client);
    url = simkl;
    snprintf(headers, sizeof headers, "Authorization: Bearer %s", token);
  }
  Sent *x = calloc(1, sizeof *x + sizeof *s * (size_t)n);
  char *payload = payload_of(service, s, n);
  if (x && payload) {
    x->n = n;
    x->service = service;
    x->kept = kept;
    x->away = away;
    x->moved = moved;
    x->token = token_mark(g);
    memcpy(x->s, s, sizeof *s * (size_t)n);
    if (kept)
      boxOut = 1;
    for (int i = 0; kept && !looking && i < n; i++)
      x->s[i].asked = 1;
    if (kept && !looking)
      waiting_change(x->s, n, 1); /* (so that the next start knows, if the app is closed before the answer) */
    if (looking ? net_get_hdr(look, headers, looked, x)
                : net_post_hdr_t(url, payload, "application/json", headers, 15000, reported, x)) {
      out += !away;
      cJSON_free(payload);
      return;
    }
    if (kept)
      boxOut = 0;
  }
  if (kept)
    box_later();
  else if (!away)
    keep(s, n);
  cJSON_free(payload);
  free(x);
}

typedef struct Pending {
  struct Pending *next;
  cJSON *owner;
  char scope[192]; /* empty while the original profile is active */
  cJSON *fresh; /* the rotated grant, kept until it is saved: the old token is already spent */
  int tries;
  unsigned back, asked; /* times the profile came back; that count when the last write was asked */
  int renewals; /* times the token could not be renewed for a passing reason */
  double again; /* when it is asked for once more; 0: a request is out, or its answer is being saved */
  Seen seen[8];
  int count, service;
} Pending;
static Pending *refreshes;

/* The store knows whether a profile was put aside under its own name or as an entire account. */
static void switched(const char *from, const char *to) {
  history_cancel();
  moved++;
  boxAt = boxPeek = 0;
  boxTries = boxOut = out = refusals = 0;
  for (Pending *p = refreshes; p; p = p->next) {
    const cJSON *now = store_node(GRANT);
    if (*p->scope) {
      if (!strcmp(p->scope, to)) {
        p->scope[0] = 0;
        p->back++;
      }
    } else if (from && now && (cJSON_Compare(p->owner, now, 1) || (p->fresh && cJSON_Compare(p->fresh, now, 1))))
      snprintf(p->scope, sizeof p->scope, "%s", from); /* (the new grant, if its file was written before it was read) */
  }
}

static void forget_refresh(Pending *p) {
  for (Pending **link = &refreshes; *link; link = &(*link)->next)
    if (*link == p) {
      *link = p->next;
      break;
    }
  cJSON_Delete(p->fresh);
  cJSON_Delete(p->owner);
  free(p);
}

static void send_queued(Pending *p) {
  submit(p->service, p->fresh, p->seen, p->count, 0, !!*p->scope);
  boxAt = boxPeek = 0; /* (what waited goes with the new token) */
}

/* The profile came back while its file was being written: the answer is applied to the state in use. */
static void save_active(Pending *p) {
  const cJSON *now = store_node(GRANT);
  if (now && cJSON_Compare(now, p->fresh, 1)) { /* (the file was complete before it was read) */
    send_queued(p);
    return;
  }
  if (!now || !cJSON_Compare(now, p->owner, 1))
    return;
  cJSON *copy = cJSON_Duplicate(p->fresh, 1);
  if (!copy || !store_set_node(GRANT, copy)) {
    cJSON_Delete(copy);
    toast(T("Reconnect watch history in Settings"), 3500, NULL);
    return;
  }
  if (!store_flush())
    toast(T("Could not save watch history credentials"), 3500, NULL);
  send_queued(p);
}

static void refresh_saved(int result, void *ud);
static int ask_write(Pending *p, int delayMs) {
  p->asked = p->back;
  return store_scope_replace_later(p->scope, GRANT, p->owner, p->fresh, delayMs, refresh_saved, p);
}

static void refresh_saved(int result, void *ud) {
  Pending *p = ud;
  if (!*p->scope) /* (the profile became the active one while the answer was out) */
    save_active(p);
  else if (p->asked != p->back) {
    /* The profile came back and was set aside again meanwhile: setting it aside wrote its file again, after or before
       this write. Ask again; a file that already holds the new grant is answered as saved. */
    if (ask_write(p, 0))
      return;
    toast(T("Reconnect watch history in Settings"), 3500, NULL);
  } else if (result == STORE_SCOPE_RETRY) {
    /* The token Trakt sent is the only one now: keep it, with what waits for it, and write again. */
    unsigned wait = 2000u << (p->tries < 5 ? p->tries : 5);
    p->tries++;
    if (ask_write(p, (int)wait))
      return;
    toast(T("Reconnect watch history in Settings"), 3500, NULL);
  } else if (result == STORE_SCOPE_SAVED)
    send_queued(p);
  forget_refresh(p);
}

static void renewed(int status, const unsigned char *body, size_t len, void *ud);
/* 1: asked; 0: the request could not be made; -1: this device no longer has the app the grant belongs to */
static int ask_renewal(Pending *p) {
  char client[128], secret[128], buf[1024];
  const char *refresh = js_str(p->owner, "refresh", "");
  if (!registration(p->service, client, secret) || strcmp(js_str(p->owner, "client", ""), client))
    return -1;
  p->again = 0;
  if (p->service == HISTORY_SIMKL) {
    snprintf(buf, sizeof buf, "grant_type=refresh_token&client_id=%s&refresh_token=%s", client, refresh);
    return !!simkl_post(client, "/oauth2/token", buf, renewed, p);
  }
  snprintf(buf, sizeof buf,
           "{\"refresh_token\":\"%s\",\"client_id\":\"%s\",\"client_secret\":\"%s\","
           "\"grant_type\":\"refresh_token\",\"redirect_uri\":\"urn:ietf:wg:oauth:2.0:oob\"}",
           refresh, client, secret);
  return !!net_post_json(TRAKT_AUTH "/oauth/token", buf, renewed, p);
}
static int owner_active(const Pending *p) {
  return !*p->scope && cJSON_Compare(store_node(GRANT), p->owner, 1);
}
/* No network, or a service that is busy or down: the connection is as good as before, so nothing is said and the titles
   wait, in the profile's own list (WAITING). For a profile that is not in use now they wait here: half a minute, then
   twice as long each time, 7 more tries in about an hour. 0: that was the last one */
#define RENEW_WAIT_S 30
#define RENEW_TRIES 7
static int renew_later(Pending *p) {
  if (owner_active(p)) {
    if (p->count)
      keep(p->seen, p->count);
    if (boxAt <= app_now())
      box_later();
    forget_refresh(p);
    return 1;
  }
  if (p->renewals >= RENEW_TRIES)
    return 0;
  p->again = app_now() + (RENEW_WAIT_S << p->renewals++);
  return 1;
}
static void renew_failed(Pending *p, const char *why) {
  if (owner_active(p)) {
    if (p->count)
      keep(p->seen, p->count);
    boxAt = app_now() + 86400; /* (until a new sign-in, or the next start) */
    toast(why, 3500, NULL);
  }
  forget_refresh(p);
}
static void deliver(int service, const cJSON *g, const Seen *s, int n, int kept);
/* what waits of the profile in use, some at a time */
static void box_tick(void) {
  if (boxOut || app_now() < boxAt || app_now() < boxPeek)
    return;
  int service = history_service();
  boxPeek = app_now() + 5;
  if (!service)
    return;
  const cJSON *g = store_node(GRANT), *w;
  for (Pending *p = refreshes; p; p = p->next)
    if (owner_active(p))
      return; /* (a new token is on its way: they go with it) */
  if (ntold && cJSON_IsArray(store_node(WAITING)))
    waiting_change(told, ntold < BATCH ? ntold : BATCH, 0);
  Seen s[BATCH];
  int n = 0;
  cJSON_ArrayForEach(w, store_node(WAITING)) {
    if (n == BATCH)
      break;
    memset(&s[n], 0, sizeof s[n]);
    snprintf(s[n].imdb, sizeof s[n].imdb, "%s", js_str(w, "i", ""));
    s[n].season = (int)js_num(w, "s", 0);
    s[n].episode = (int)js_num(w, "e", 0);
    s[n].asked = !!js_num(w, "a", 0);
    s[n++].at = js_num(w, "t", 0);
  }
  if (n)
    deliver(service, g, s, n, 1);
}
void history_tick(void) {
  signed_out();
  if (device_kids_active())
    return; /* (what waits stays: nothing goes out in Kids mode) */
  box_tick();
  for (Pending *p = refreshes, *next; p; p = next) {
    next = p->next;
    if (!p->again || app_now() < p->again)
      continue;
    if (!*p->scope && !owner_active(p)) { /* disconnected, or connected again, meanwhile */
      forget_refresh(p);
      continue;
    }
    int asked = ask_renewal(p);
    if (asked < 0)
      renew_failed(p, T("Reconnect watch history in Settings"));
    else if (!asked && !renew_later(p))
      renew_failed(p, T("Could not sync watch history"));
  }
}

static void renewed(int status, const unsigned char *body, size_t len, void *ud) {
  Pending *p = ud, *known = refreshes;
  while (known && known != p)
    known = known->next;
  if (!known)
    return;
  cJSON *j = status == 200 && body ? net_json(body) : NULL;
  p->fresh = make_grant(p->service, js_str(p->owner, "client", ""), j);
  net_json_free(j);
  if (p->fresh && *p->scope) {
    /* Another profile is in use: the writer thread owns the update and the answer comes back to refresh_saved(). */
    if (ask_write(p, 0))
      return;
    toast(T("Reconnect watch history in Settings"), 3500, NULL);
  } else if (p->fresh)
    save_active(p);
  else if ((status == 400 || status == 401) &&
           !(body && web_page(body, len))) { /* the grant was refused: only a new sign-in helps */
    renew_failed(p, T("Reconnect watch history in Settings"));
    return;
  } else if (renew_later(p))
    return;
  else {
    renew_failed(p, T("Could not sync watch history"));
    return;
  }
  forget_refresh(p);
}

/* sent now, or once the token is renewed */
static void deliver(int service, const cJSON *g, const Seen *s, int n, int kept) {
  const char *refresh = js_str(g, "refresh", "");
  store_scope_observe(switched);
  if (!valid(refresh, 512) || (js_num(g, "expires", 0) > time(NULL) + 60 && token_mark(g) != refused)) {
    submit(service, g, s, n, kept, 0);
    return;
  }
  for (Pending *p = refreshes; p; p = p->next)
    if (!*p->scope && cJSON_Compare(p->owner, g, 1)) {
      if (p->count < 8)
        p->seen[p->count++] = *s;
      else
        keep(s, 1);
      return;
    }
  Pending *p = calloc(1, sizeof *p);
  if (!p || !(p->owner = cJSON_Duplicate(g, 1))) {
    free(p);
    if (!kept)
      keep(s, n);
    return;
  }
  if (!kept)
    p->seen[p->count++] = *s; /* (those that are kept go from their list) */
  p->service = service;
  p->next = refreshes;
  refreshes = p;
  int asked = ask_renewal(p);
  if (asked < 0)
    renew_failed(p, T("Reconnect watch history in Settings"));
  else if (!asked)
    renew_later(p);
}

void history_completed(const char *imdb, int series, int season, int episode) {
  int service = device_kids_active() ? HISTORY_OFF : history_service(); /* (never what a child watches) */
  if (!service || !imdb || strncmp(imdb, "tt", 2) || !imdb[2] || strlen(imdb) > 20 ||
      strspn(imdb + 2, "0123456789") != strlen(imdb + 2) || (series && (season < 0 || episode < 1)))
    return;
  Seen s;
  memset(&s, 0, sizeof s);
  snprintf(s.imdb, sizeof s.imdb, "%s", imdb);
  s.season = series ? season : 0;
  s.episode = series ? episode : 0;
  s.at = (double)time(NULL);
  deliver(service, store_node(GRANT), &s, 1, 0);
}
