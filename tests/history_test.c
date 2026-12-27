/* Run from a fresh temporary working directory. No real account or HTTP requests. */
#include "core/history.h"
#include "core/store.h"
#include "core/net.h"
#include "ui/qrcard.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static cJSON *grant, *inactive, *waiting;
static int disconnected;
static StoreScopeDone writeDone;
static void *writeUd;
static cJSON *writeFresh;
static int writeDelay, writes;
static StoreScopeObserver observe;
void store_scope_observe(StoreScopeObserver fn) { observe = fn; }
int store_flush(void) { return 1; }
int store_sign_out(void) {
  return 1;
}
int store_disconnect_scoped_key(const char *k) {
  disconnected++;
  cJSON_Delete(grant);
  grant = NULL;
  return 1;
}
/* The writer thread of the store, answered by hand: the next write fails while failWrites is above 0. */
int store_scope_replace_later(const char *scope, const char *k, const cJSON *old, const cJSON *fresh, int delay,
                              StoreScopeDone done, void *ud) {
  /* (the store answers a file that already holds the new grant as saved) */
  assert(!strcmp(scope, "A") && (cJSON_Compare(old, inactive, 1) || cJSON_Compare(fresh, inactive, 1)) && !writeDone);
  writeDone = done;
  writeUd = ud;
  writeDelay = delay;
  writeFresh = cJSON_Duplicate(fresh, 1);
  writes++;
  return 1;
}
static int failWrites;
static void finish_write(void) {
  StoreScopeDone done = writeDone;
  writeDone = NULL;
  int result = STORE_SCOPE_RETRY;
  if (failWrites)
    failWrites--;
  else {
    cJSON_Delete(inactive);
    inactive = writeFresh;
    writeFresh = NULL;
    result = STORE_SCOPE_SAVED;
  }
  cJSON_Delete(writeFresh);
  writeFresh = NULL;
  done(result, writeUd);
}
static void land_write(void) { /* the writer thread wrote the file; its answer is not delivered yet */
  cJSON_Delete(inactive);
  inactive = writeFresh;
  writeFresh = NULL;
}
static void answer_write(int result) {
  StoreScopeDone done = writeDone;
  writeDone = NULL;
  done(result, writeUd);
}
static NetCb reply;
static void *context;
static QrCardOpts card;
static double now;
static int sent;
static char url[512], data[1024], hdr[800];
static int kids;
int device_kids_active(void) { return kids; }
double app_now(void) { return now; }
const char *update_current(void) { return "1.2.3"; }
const char *T(const char *s) { return s; }
static char toasted[128];
void toast(const char *s, int ms, const char *k) {
  snprintf(toasted, sizeof toasted, "%s", s);
}
void qrcard_show(const QrCardOpts *o) { card = *o; }
void qrcard_close(void) {}
const char *store_data_dir(void) { return "."; }
static cJSON **node_at(const char *k) {
  return strcmp(k, "watchHistoryWaiting") ? &grant : &waiting;
}
cJSON *store_node(const char *k) {
  return *node_at(k);
}
void store_remove(const char *k) {
  cJSON_Delete(*node_at(k));
  *node_at(k) = NULL;
}
int store_set_node(const char *k, cJSON *j) {
  store_remove(k);
  *node_at(k) = j;
  return 1;
}
cJSON *net_json(const unsigned char *s) { return cJSON_Parse((const char *)s); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
unsigned net_post_hdr_t(const char *u, const char *b, const char *type, const char *h, int t, NetCb cb, void *ud) {
  snprintf(url, sizeof url, "%s", u);
  snprintf(data, sizeof data, "%s", b);
  snprintf(hdr, sizeof hdr, "%s", h);
  reply = cb;
  context = ud;
  return ++sent;
}
/* what the service has when it is asked (Trakt, before a title goes a second time): answered at once. NULL: the test
   answers by itself */
static const char *history = "[]";
static int looks;
static char lookUrl[512];
unsigned net_get_hdr(const char *u, const char *h, NetCb cb, void *ud) {
  snprintf(lookUrl, sizeof lookUrl, "%s", u);
  looks++;
  assert(!strncmp(u, "https://api.trakt.tv/sync/history?", 34) && strstr(h, "Bearer "));
  if (history)
    cb(200, (const unsigned char *)history, strlen(history), ud);
  else {
    reply = cb;
    context = ud;
  }
  return 1;
}
unsigned net_get_timeout(const char *u, int t, NetCb cb, void *ud) {
  return net_post_hdr_t(u, "", "", "", t, cb, ud);
}
unsigned net_post_json(const char *u, const char *b, NetCb cb, void *ud) {
  return net_post_hdr_t(u, b, "", "", 0, cb, ud);
}
static void answer(const char *json) { reply(200, (const unsigned char *)json, strlen(json), context); }

static void tick(void) { /* (a title that may have been taken is looked for first, and goes a moment later) */
  int was = looks;
  history_tick();
  if (looks != was) {
    now += 3;
    history_tick();
  }
}

int main(void) {
  /* no registration on the device: Simkl through the build's own app, Trakt not at all */
  assert(history_registered(HISTORY_SIMKL) && !history_registered(HISTORY_TRAKT));
  history_connect(HISTORY_SIMKL, NULL);
  assert(sent == 1 && strstr(url, "/oauth2/device?client_id=builtin&"));
  answer("{}");
  history_cancel();
  sent = 0;
  FILE *f = fopen("history-apps.json", "wx");
  assert(f);
  fputs("{\"trakt_client_id\":\"test\",\"trakt_client_secret\":\"fake\",\"simkl_client_id\":\"sim\"}", f);
  fclose(f);
  assert(history_registered(HISTORY_TRAKT));
  history_completed("tt123", 0, 0, 0);
  assert(!sent);
  for (int service = HISTORY_TRAKT; service <= HISTORY_SIMKL; service++) {
    history_connect(service, NULL);
    assert(strstr(url, service == HISTORY_TRAKT ? "https://auth.trakt.tv/oauth/device/code" :
                  "/oauth2/device?client_id=sim&app-name=stremio-origin&app-version=1.2.3"));
    answer("{\"user_code\":\"ABC\",\"device_code\":\"xyz\"}");
    now += 6;
    assert(!card.check(card.ud));
    assert(strstr(url, service == HISTORY_TRAKT ? "https://auth.trakt.tv/oauth/device/token" :
                  "/oauth2/token?client_id=sim&app-name=stremio-origin&app-version=1.2.3"));
    answer("{\"access_token\":\"mock\",\"scope\":\"media:write\"}");
    assert(card.check(card.ud));
    card.onClose(card.ud);
    assert(history_service() == service);
    int before = sent;
    kids = 1; /* Kids mode: nothing a child watches is sent */
    history_completed("tt123", 0, 0, 0);
    history_connect(service, NULL);
    kids = 0;
    history_completed("unmapped", 0, 0, 0);
    history_completed("tt123", 1, 1, 0);
    assert(sent == before);
    history_completed("tt123", 0, 0, 0);
    assert(strstr(hdr, "Bearer mock"));
    if (service == HISTORY_TRAKT)
      assert(strstr(hdr, "trakt-api-key: test"));
    else
      assert(strstr(url, "/sync/history?client_id=sim&app-name=stremio-origin&app-version=1.2.3"));
    assert(strstr(url, "/sync/history") && strstr(data, "movies") && strstr(data, "tt123"));
    history_completed("tt456", 1, 2, 3);
    cJSON *payload = cJSON_Parse(data);
    assert(payload && strstr(data, "\"number\":2") && strstr(data, "\"number\":3"));
    cJSON_Delete(payload);
    history_disconnect();
    assert(!history_service());
  }
  history_connect(HISTORY_SIMKL, NULL);
  answer("{\"user_code\":\"ABC\",\"device_code\":\"xyz\"}");
  now += 6;
  assert(!card.check(card.ud));
  card.onClosing(card.ud);
  answer("{\"access_token\":\"late\",\"scope\":\"media:write\"}");
  assert(!history_service());
  assert(disconnected == 2);
  history_connect(HISTORY_SIMKL, NULL);
  answer("{\"user_code\":\"ABC\",\"device_code\":\"xyz\"}");
  now += 6;
  assert(!card.check(card.ud));
  reply(400, (const unsigned char *)"{\"error\":\"expired_token\"}", 27, context);
  assert(!strcmp(toasted, "Code expired. Try again"));
  history_connect(HISTORY_SIMKL, NULL);
  answer("{\"user_code\":\"ABC\",\"device_code\":\"xyz\"}");
  now += 6;
  assert(!card.check(card.ud));
  reply(401, (const unsigned char *)"{\"error\":\"invalid_client\"}", 28, context);
  assert(strstr(toasted, "app registration"));
  int terminal[] = {404, 409, 410, 418};
  for (int i = 0; i < 4; i++) {
    history_connect(HISTORY_TRAKT, NULL);
    answer("{\"user_code\":\"ABC\",\"device_code\":\"xyz\"}");
    now += 6;
    assert(!card.check(card.ud));
    reply(terminal[i], NULL, 0, context);
    int before = sent;
    now += 6;
    assert(!card.check(card.ud) && sent == before);
  }
  grant = cJSON_Parse("{\"service\":\"trakt\",\"client\":\"test\",\"token\":\"old\",\"refresh\":\"rotate\",\"expires\":1}");
  int before = sent;
  history_completed("tt001", 0, 0, 0);
  history_completed("tt002", 0, 0, 0);
  assert(sent == before + 1 && !strcmp(url, "https://auth.trakt.tv/oauth/token"));
  observe("A", "B");
  inactive = grant;
  grant = NULL;
  answer("{\"access_token\":\"new\",\"refresh_token\":\"rotated\"}");
  assert(!grant && writeDone && writes == 1 && sent == before + 1);
  failWrites = 1; /* the first write of the rotated token fails */
  finish_write();
  assert(writeDone && writes == 2 && writeDelay > 0 && sent == before + 1);
  assert(
      !strcmp(cJSON_GetObjectItem(inactive, "refresh")->valuestring, "rotate")); /* (still the spent one in the file) */
  finish_write(); /* the same token, written again: no second exchange, the queued completions go out */
  assert(!writeDone && !grant && sent == before + 2 && strstr(hdr, "Bearer new"));
  assert(strstr(data, "tt001") && strstr(data, "tt002")); /* (in one request) */
  assert(!strcmp(cJSON_GetObjectItem(inactive, "refresh")->valuestring, "rotated"));
  cJSON_Delete(inactive);
  inactive = NULL;
  /* A back and away again while the retried write is out: setting A aside writes its file again with the spent grant
     after the new one landed, so the answer no longer tells what the file holds and the write is asked again. */
  grant = cJSON_Parse("{\"service\":\"trakt\",\"client\":\"test\",\"token\":\"old\",\"refresh\":\"rotate\",\"expires\":1}");
  before = sent;
  history_completed("tt004", 0, 0, 0);
  observe("A", "B");
  inactive = grant;
  grant = NULL;
  answer("{\"access_token\":\"new\",\"refresh_token\":\"rotated\"}");
  failWrites = 1;
  finish_write();
  assert(writeDone && writes == 4 && writeDelay > 0);
  observe("B", "A");
  grant = cJSON_Duplicate(inactive, 1); /* A's file is read back: still the spent grant */
  land_write(); /* the delayed write runs while A is in use */
  observe("A", "B");
  cJSON_Delete(inactive);
  inactive = grant; /* A set aside again: its file is written from the state */
  grant = NULL;
  answer_write(STORE_SCOPE_SAVED);
  assert(writeDone && writes == 5 && writeDelay == 0 && sent == before + 1);
  finish_write();
  assert(!writeDone && sent == before + 2 && strstr(hdr, "Bearer new") && strstr(data, "tt004"));
  assert(!strcmp(cJSON_GetObjectItem(inactive, "refresh")->valuestring, "rotated"));
  /* A back and away again after the new grant was read back with it: it goes on with A, and the completion is sent */
  cJSON_Delete(inactive);
  grant = cJSON_Parse("{\"service\":\"trakt\",\"client\":\"test\",\"token\":\"old\",\"refresh\":\"rotate\",\"expires\":1}");
  before = sent;
  history_completed("tt005", 0, 0, 0);
  observe("A", "B");
  inactive = grant;
  grant = NULL;
  answer("{\"access_token\":\"new\",\"refresh_token\":\"rotated\"}");
  land_write();
  observe("B", "A");
  grant = cJSON_Duplicate(inactive, 1);
  observe("A", "B");
  cJSON_Delete(grant);
  grant = NULL;
  answer_write(STORE_SCOPE_SAVED);
  assert(writeDone && writes == 7);
  finish_write();
  assert(!writeDone && sent == before + 2 && strstr(data, "tt005"));
  cJSON_Delete(inactive);
  inactive = NULL;
  grant = cJSON_Parse("{\"service\":\"simkl\",\"client\":\"sim\",\"token\":\"old\",\"refresh\":\"first\",\"expires\":1}");
  history_completed("tt002", 0, 0, 0);
  assert(strstr(url, "/oauth2/token?client_id=sim"));
  before = sent;
  kids = 1; /* (turned on while the new token was on its way: the title that waited is not sent) */
  answer("{\"access_token\":\"old\",\"refresh_token\":\"first\",\"expires_in\":-600}");
  kids = 0;
  assert(sent == before);
  cJSON_Delete(grant);
  grant = cJSON_Parse("{\"service\":\"simkl\",\"client\":\"sim\",\"token\":\"old\",\"refresh\":\"first\",\"expires\":1}");
  history_completed("tt003", 0, 0, 0);
  assert(strstr(url, "/oauth2/token?client_id=sim") && strstr(data, "grant_type=refresh_token"));
  answer("{\"access_token\":\"updated\",\"refresh_token\":\"second\",\"expires_in\":600}");
  assert(strstr(hdr, "Bearer updated") && strstr(data, "tt003"));
  history_disconnect();
  /* an anime's later season: Simkl is told that the numbers are TVDB's */
  const char *simkl = "{\"service\":\"simkl\",\"client\":\"sim\",\"token\":\"ok\"}";
  grant = cJSON_Parse(simkl);
  toasted[0] = 0;
  history_completed("tt2560140", 1, 2, 4);
  assert(!strcmp(data, "{\"shows\":[{\"ids\":{\"imdb\":\"tt2560140\"},\"use_tvdb_anime_seasons\":true,\"seasons\":["
                       "{\"number\":2,\"episodes\":[{\"number\":4}]}]}]}"));
  /* it has the episode already: it adds nothing, and nothing is wrong */
  answer(
      "{\"added\":{\"movies\":0,\"shows\":0,\"episodes\":0},\"not_found\":{\"movies\":[],\"shows\":[],\"episodes\":[]}}");
  assert(!toasted[0] && !waiting);
  /* it does not know the title: said, also when it took another one of the same request */
  history_completed("tt031", 0, 0, 0);
  answer("{\"added\":{\"movies\":1},\"not_found\":{\"movies\":[{\"ids\":{\"imdb\":\"tt031\"}}]}}");
  assert(!strcmp(toasted, "Could not sync watch history") && !waiting);
  /* it is busy with another app's write, or rests this one: sent again, nothing said */
  const char *busy[] = { "{\"error\":\"rate_limit\",\"code\":400}", "{\"error\":\"RATE_LIMIT\"}",
                         "{\"error\":\"client_id_failed\"}" };
  for (int i = 0; i < 3; i++) {
    toasted[0] = 0;
    history_completed("tt032", 0, 0, 0);
    before = sent;
    reply(i == 2 ? 412 : 400, (const unsigned char *)busy[i], strlen(busy[i]), context);
    assert(!toasted[0] && cJSON_GetArraySize(waiting) == 1);
    now += 31;
    tick();
    assert(sent == before + 1 && strstr(data, "tt032"));
    answer("{\"added\":{\"movies\":1},\"not_found\":{\"movies\":[]}}");
    assert(!toasted[0] && !waiting);
  }
  /* it rests this app for hours: said once, and what was watched still waits */
  toasted[0] = 0;
  history_completed("tt034", 0, 0, 0);
  reply(412, (const unsigned char *)busy[2], strlen(busy[2]), context);
  for (int h = 0, said = 0; h < 12; h++) {
    now += 3700;
    before = sent;
    tick();
    assert(sent == before + 1);
    reply(412, (const unsigned char *)busy[2], strlen(busy[2]), context);
    said += toasted[0] != 0;
    assert(said == (h >= 5) && cJSON_GetArraySize(waiting) == 1);
    toasted[0] = 0;
  }
  now += 3700;
  tick();
  answer("{\"added\":{\"movies\":1},\"not_found\":{\"movies\":[]}}");
  assert(!toasted[0] && !waiting);
  history_completed("tt033", 0, 0, 0); /* any other 400 is a no */
  reply(400, (const unsigned char *)"{\"error\":\"empty_field\"}", 23, context);
  assert(!strcmp(toasted, "Could not sync watch history") && !waiting);
  history_disconnect();
  /* the token is due and the service cannot be reached, or is busy: nothing is said, and what waits goes out with the
     first answer, once */
  const char *due =
      "{\"service\":\"trakt\",\"client\":\"test\",\"token\":\"old\",\"refresh\":\"rotate\",\"expires\":1}";
  int passing[] = { 0, 429, 502, 503, 200 /* (a hotspot's own page) */ };
  for (int i = 0; i < 5; i++) {
    grant = cJSON_Parse(due);
    toasted[0] = 0;
    before = sent;
    history_completed("tt010", 0, 0, 0);
    reply(passing[i], (const unsigned char *)"<html>", 6, context);
    tick();
    assert(!toasted[0] && grant && sent == before + 1 && cJSON_GetArraySize(waiting) == 1);
    history_completed("tt011", 1, 2, 3); /* (the next one tries by itself) */
    assert(sent == before + 2);
    reply(503, NULL, 0, context);
    assert(cJSON_GetArraySize(waiting) == 2);
    now += 31;
    tick();
    tick();
    assert(sent == before + 3 && !strcmp(url, "https://auth.trakt.tv/oauth/token"));
    reply(503, NULL, 0, context);
    now += 31; /* (the second wait is longer) */
    tick();
    assert(sent == before + 3);
    now += 31;
    kids = 1;
    tick();
    assert(sent == before + 3);
    kids = 0;
    tick();
    assert(sent == before + 4);
    answer("{\"access_token\":\"new\",\"refresh_token\":\"rotated\",\"expires_in\":9999}");
    tick();
    assert(sent == before + 5 && strstr(data, "tt010") && strstr(data, "tt011") && strstr(hdr, "Bearer new") &&
           !toasted[0]);
    assert(cJSON_GetArraySize(waiting) == 2); /* (until the service says so) */
    answer("{\"added\":{\"movies\":1,\"episodes\":1}}");
    assert(!waiting);
    now += 100000;
    tick();
    assert(sent == before + 5);
    history_disconnect();
  }
  /* the token is good and the network is not: the titles wait, over a restart too, and go with the day they were seen
   */
  const char *good = "{\"service\":\"trakt\",\"client\":\"test\",\"token\":\"ok\"}";
  grant = cJSON_Parse(good);
  toasted[0] = 0;
  before = sent;
  history_completed("tt020", 1, 1, 1);
  assert(sent == before + 1 && !strstr(data, "watched_at"));
  reply(0, NULL, 0, context);
  history_completed("tt020", 1, 1, 2);
  reply(503, NULL, 0, context);
  assert(!toasted[0] && cJSON_GetArraySize(waiting) == 2);
  cJSON_SetNumberValue(cJSON_GetObjectItem(cJSON_GetArrayItem(waiting, 0), "t"), 1790000000); /* (seen days ago) */
  now += 31;
  tick();
  assert(sent == before + 3);
  assert(!strcmp(data, "{\"shows\":[{\"ids\":{\"imdb\":\"tt020\"},\"seasons\":[{\"number\":1,\"episodes\":["
                       "{\"number\":1,\"watched_at\":\"2026-09-21T14:13:20.000Z\"},{\"number\":2}]}]}]}"));
  reply(401, NULL, 0, context); /* the sign-in is no longer good: they wait for a new one */
  assert(!strcmp(toasted, "Reconnect watch history in Settings") && cJSON_GetArraySize(waiting) == 2);
  now += 4000;
  tick();
  assert(sent == before + 3);
  observe("A", "B"); /* another profile, then this one again */
  observe("B", "A");
  tick();
  assert(sent == before + 4);
  observe("A", "B"); /* put aside while the answer is out: told once all the same */
  cJSON *aside = waiting;
  waiting = NULL;
  answer("{\"added\":{\"movies\":0,\"episodes\":2}}");
  observe("B", "A");
  waiting = aside;
  now += 10;
  tick();
  assert(sent == before + 4 && !waiting);
  toasted[0] = 0;
  history_completed("tt021", 0, 0, 0);
  reply(404, NULL, 0, context); /* a plain no: said, and not asked for ever */
  assert(!waiting && !strcmp(toasted, "Could not sync watch history"));
  for (int i = 0; i < 210; i++) {
    char id[24];
    snprintf(id, sizeof id, "tt9%05d", i);
    history_completed(id, 0, 0, 0);
    reply(0, NULL, 0, context);
  }
  assert(cJSON_GetArraySize(waiting) == 200 &&
         !strcmp(cJSON_GetObjectItem(cJSON_GetArrayItem(waiting, 0), "i")->valuestring, "tt900010"));
  before = sent;
  for (int i = 0; i < 40; i++) {
    int k = sent;
    now += 31;
    tick();
    if (sent != k)
      answer("{\"added\":{\"movies\":50}}");
  }
  assert(!waiting && sent == before + 4);
  history_completed("tt022", 0, 0, 0);
  reply(0, NULL, 0, context);
  assert(waiting);
  history_disconnect(); /* what waited is not another account's */
  assert(!waiting);
  /* a grant that is refused, at once or after a fault */
  int refused[] = { 400, 401 };
  for (int i = 0; i < 2; i++) {
    grant = cJSON_Parse(due);
    before = sent;
    history_completed("tt012", 0, 0, 0);
    if (i) {
      reply(0, NULL, 0, context);
      now += 31;
      tick();
    }
    toasted[0] = 0;
    reply(refused[i], (const unsigned char *)"{}", 2, context);
    assert(!strcmp(toasted, "Reconnect watch history in Settings"));
    now += 80000;
    tick();
    assert(sent == before + 1 + i && cJSON_GetArraySize(waiting) == 1); /* (it waits for the new sign-in) */
    history_disconnect();
  }
  /* the token ends before its day (that day came from a clock that was ahead): renewed once, and what was seen goes */
  const char *ahead = "{\"service\":\"trakt\",\"client\":\"test\",\"token\":\"early\",\"refresh\":\"rotate\","
                      "\"expires\":9999999999}";
  for (int i = 0; i < 2; i++) {
    grant = cJSON_Parse(ahead);
    if (i)
      cJSON_SetValuestring(cJSON_GetObjectItem(grant, "token"), "earl2");
    toasted[0] = 0;
    before = sent;
    history_completed("tt017", 0, 0, 0);
    assert(sent == before + 1 && strstr(hdr, "Bearer earl"));
    reply(401, NULL, 0, context);
    assert(!toasted[0] && cJSON_GetArraySize(waiting) == 1);
    tick();
    tick();
    assert(sent == before + 2 && !strcmp(url, "https://auth.trakt.tv/oauth/token") && strstr(data, "rotate"));
    if (i) { /* (the sign-in was taken back: said, once) */
      reply(400, (const unsigned char *)"{}", 2, context);
      assert(!strcmp(toasted, "Reconnect watch history in Settings"));
      now += 4000;
      tick();
      assert(sent == before + 2 && cJSON_GetArraySize(waiting) == 1);
      history_disconnect();
      continue;
    }
    answer("{\"access_token\":\"new\",\"refresh_token\":\"rotated\",\"expires_in\":9999}");
    tick();
    assert(sent == before + 3 && strstr(hdr, "Bearer new") && strstr(data, "tt017"));
    reply(401, NULL, 0, context); /* the new one is turned down too: not for ever */
    assert(!strcmp(toasted, "Reconnect watch history in Settings"));
    now += 4000;
    tick();
    assert(sent == before + 3);
    now += 86400;
    tick();
    assert(sent == before + 4 && strstr(url, "/sync/history"));
    answer("{\"added\":{\"movies\":1}}");
    assert(!waiting);
    history_disconnect();
  }
  /* a service that stays down is asked once an hour in the end, and nothing is lost or said */
  grant = cJSON_Parse(due);
  before = sent;
  toasted[0] = 0;
  history_completed("tt013", 0, 0, 0);
  double began = now;
  for (int seen = before; now < began + 86400; now += 10) {
    if (sent != seen) {
      seen = sent;
      reply(503, NULL, 0, context);
    }
    tick();
  }
  assert(sent - before > 24 && sent - before < 36 && !toasted[0] && cJSON_GetArraySize(waiting) == 1);
  /* disconnected while it waits: over */
  history_completed("tt014", 0, 0, 0);
  reply(0, NULL, 0, context);
  before = sent;
  history_disconnect();
  now += 31;
  tick();
  assert(sent == before);
  /* disconnected while one is on its way, and it fails: it does not wait for the next account */
  grant = cJSON_Parse("{\"service\":\"simkl\",\"client\":\"c\",\"token\":\"t\"}");
  before = sent;
  history_completed("tt016", 0, 0, 0);
  assert(sent == before + 1);
  history_disconnect();
  assert(!waiting);
  reply(503, NULL, 0, context);
  assert(!waiting);
  now += 31;
  tick();
  assert(sent == before + 1);
  /* the service took a title, and its answer was lost: it is looked for before it goes again, also after the app was
     closed. What it has does not go twice; what it does not have goes */
  time_t t = time(NULL);
  struct tm tm;
  char iso[40], has[600];
  gmtime_r(&t, &tm);
  strftime(iso, sizeof iso, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
  int lost[] = { 0, 504, 200 }, taken[] = { 429, 401 };
  for (int i = 0; i < 3; i++) {
    grant = cJSON_Parse(good);
    before = sent;
    looks = 0;
    history_completed("tt100", 0, 0, 0);
    reply(lost[i], (const unsigned char *)"<html>", 6, context);
    history_completed("tt101", 1, 2, 3);
    reply(lost[i], NULL, 0, context);
    history_completed("tt102", 1, 2, 3);
    reply(lost[i], NULL, 0, context);
    assert(sent == before + 3 && cJSON_GetArraySize(waiting) == 3);
    snprintf(has, sizeof has,
             "[{\"watched_at\":\"%s\",\"type\":\"movie\",\"movie\":{\"ids\":{\"imdb\":\"tt100\"}}},"
             "{\"watched_at\":\"%s\",\"type\":\"episode\",\"episode\":{\"season\":2,\"number\":3},"
             "\"show\":{\"ids\":{\"imdb\":\"tt101\"}}},"
             "{\"watched_at\":\"2020-01-01T00:00:00.000Z\",\"type\":\"episode\",\"episode\":{\"season\":2,"
             "\"number\":3},\"show\":{\"ids\":{\"imdb\":\"tt102\"}}}]",
             iso, iso);
    history = has;
    now += 31;
    history_tick();
    assert(looks == 1 && sent == before + 3 && cJSON_GetArraySize(waiting) == 1);
    now += 3;
    history_tick();
    assert(looks == 1 && sent == before + 4 && strstr(data, "tt102") && !strstr(data, "tt100") &&
           !strstr(data, "tt101"));
    now += 3600; /* closed before the answer came: the next start asks first too */
    observe("A", "B");
    observe("B", "A");
    history = NULL;
    history_tick();
    assert(looks == 2 && sent == before + 4);
    reply(503, NULL, 0, context); /* (it cannot say: later) */
    now += 40;
    history = "[]";
    history_tick();
    now += 3;
    history_tick();
    assert(looks == 3 && sent == before + 5 && strstr(data, "tt102"));
    reply(201, (const unsigned char *)"{\"added\":{\"episodes\":1}}", 26, context);
    assert(!waiting);
    history_disconnect();
  }
  for (int i = 0; i < 2; i++) { /* a plain no: it was not taken, and nothing is looked for */
    grant = cJSON_Parse(good);
    looks = 0;
    history_completed("tt103", 0, 0, 0);
    reply(taken[i], NULL, 0, context);
    before = sent;
    now += 90000;
    history_tick();
    assert(!looks && sent == before + 1);
    history_disconnect();
  }
  grant = cJSON_Parse("{\"service\":\"simkl\",\"client\":\"c\",\"token\":\"t\"}"); /* (it leaves out what it has) */
  history_completed("tt104", 0, 0, 0);
  reply(0, NULL, 0, context);
  before = sent;
  now += 31;
  history_tick();
  assert(!looks && sent == before + 1);
  history_disconnect();
  /* the page of a filter or a hotspot is not the service's no, whatever its status says */
  int pages[] = { 403, 401, 404, 451 };
  const char *page = "\r\n<!DOCTYPE html><title>Blocked</title>";
  for (int i = 0; i < 4; i++) {
    grant = cJSON_Parse(good);
    toasted[0] = 0;
    history_completed("tt105", 0, 0, 0);
    reply(0, NULL, 0, context);
    before = sent;
    now += 31;
    history_tick();
    now += 3;
    history_tick();
    assert(sent == before + 1);
    reply(pages[i], (const unsigned char *)page, strlen(page), context);
    assert(cJSON_GetArraySize(waiting) == 1 && !toasted[0]);
    history_disconnect();
  }
  grant = cJSON_Parse(due); /* (nor its no to a new token) */
  history_completed("tt106", 0, 0, 0);
  reply(401, (const unsigned char *)page, strlen(page), context);
  assert(cJSON_GetArraySize(waiting) == 1 && !toasted[0]);
  history_disconnect();
  /* the account signs out while a title is on its way (its grant and what waited leave the store, nothing else is said
     here): the title is not the next account's */
  for (int i = 0; i < 2; i++) {
    grant = cJSON_Parse(good);
    history_completed("tt107", 0, 0, 0);
    store_remove("watchHistoryGrant");
    store_remove("watchHistoryWaiting");
    if (i) { /* (the next one is there before the answer) */
      history_tick();
      grant = cJSON_Parse("{\"service\":\"trakt\",\"client\":\"test\",\"token\":\"other\"}");
    }
    reply(0, NULL, 0, context);
    assert(!waiting);
    history_disconnect();
  }
  /* another profile comes into use while it waits: the token is renewed for the one that is away */
  grant = cJSON_Parse(due);
  history_completed("tt015", 0, 0, 0);
  observe("A", "B");
  inactive = grant;
  grant = NULL;
  reply(0, NULL, 0, context);
  before = sent;
  now += 31;
  tick();
  assert(sent == before + 1);
  answer("{\"access_token\":\"new\",\"refresh_token\":\"rotated\"}");
  finish_write();
  assert(sent == before + 2 && strstr(data, "tt015"));
  grant = cJSON_Parse("{\"service\":\"trakt\",\"client\":\"test\",\"token\":\"other\"}");
  reply(503, NULL, 0, context); /* (a title of the one that is away does not wait in the list of the one in use) */
  assert(!waiting);
  cJSON_Delete(grant);
  grant = NULL;
  assert(!strcmp(cJSON_GetObjectItem(inactive, "refresh")->valuestring, "rotated"));
  cJSON_Delete(inactive);
  inactive = NULL;
  remove("history-apps.json");
  puts("history tests passed");
}
