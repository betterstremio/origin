/* Outbound completions only. The profile owns the grant, the device owns the app registration. */
#include "core/history.h"
#include "core/app.h"
#include "core/store.h"
#include "core/json.h"
#include "core/net.h"
#include "core/i18n.h"
#include "ui/qrcard.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define TRAKT "https://api.trakt.tv"
#define SIMKL "https://api.simkl.com"
#define GRANT "watchHistoryGrant"

static struct {
  int service, busy, done;
  char client[128], secret[128], code[256];
  double until, next, interval;
  void (*changed)(void);
} pair;
static uintptr_t generation;

static int valid(const char *s, size_t cap) {
  return s && *s && strlen(s) < cap &&
         strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~") == strlen(s);
}

/* Never ship a shared client secret. Read the device owner's private registration only on opt-in. */
static int registration(int service, char *client, char *secret) {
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

void history_disconnect(void) {
  history_cancel();
  store_remove(GRANT);
}

static int save_token(int service, const char *client, const cJSON *reply) {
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
  if (service == HISTORY_TRAKT && valid(refresh, 512)) {
    cJSON_AddStringToObject(g, "refresh", refresh);
    cJSON_AddNumberToObject(g, "expires", time(NULL) + js_num(reply, "expires_in", 86400));
  }
  return store_set_node(GRANT, g);
}

static void paired(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((uintptr_t)ud != generation)
    return;
  pair.busy = 0;
  if (status == 429)
    pair.interval += 5;
  if (status == 200 && body) {
    cJSON *j = net_json(body);
    pair.done = save_token(pair.service, pair.client, j);
    net_json_free(j);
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
    snprintf(buf, sizeof buf, SIMKL "/oauth/pin/%s?client_id=%s", pair.code, pair.client);
    pair.busy = !!net_get_timeout(buf, 12000, paired, ud);
  } else {
    snprintf(buf, sizeof buf, "{\"code\":\"%s\",\"client_id\":\"%s\",\"client_secret\":\"%s\"}",
             pair.code, pair.client, pair.secret);
    pair.busy = !!net_post_json(TRAKT "/oauth/device/token", buf, paired, ud);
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
  const char *device = trakt ? js_str(j, "device_code", "") : code;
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
    card.url = trakt ? "https://trakt.tv/activate" : "https://simkl.com/pin/";
    card.check = poll_code;
    card.doneTitle = T("Watch history connected");
    card.doneHold = 1.5f;
    card.onClose = dismissed;
    card.ud = ud;
    qrcard_show(&card);
  }
  if (j)
    net_json_free(j);
}

void history_connect(int service, void (*changed)(void)) {
  history_cancel();
  if (!registration(service, pair.client, pair.secret)) {
    toast(T("Set up this service in history-apps.json first"), 4000, NULL);
    return;
  }
  pair.service = service;
  pair.changed = changed;
  char buf[256];
  if (service == HISTORY_SIMKL) {
    snprintf(buf, sizeof buf, SIMKL "/oauth/pin?client_id=%s", pair.client);
    pair.busy = !!net_get_timeout(buf, 12000, got_code, (void *)generation);
  } else {
    snprintf(buf, sizeof buf, "{\"client_id\":\"%s\"}", pair.client);
    pair.busy = !!net_post_json(TRAKT "/oauth/device/code", buf, got_code, (void *)generation);
  }
  toast(pair.busy ? T("Requesting sign-in code…") : T("Could not get a sign-in code"), 2500, NULL);
  pair.busy = 0;
}

static void reported(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  (void)ud;
  cJSON *j = body && status >= 200 && status < 300 ? net_json(body) : NULL;
  const cJSON *added = js_obj(j, "added");
  if (!j || (added && !js_num(added, "movies", 0) && !js_num(added, "episodes", 0)))
    toast(status == 401 ? T("Reconnect watch history in Settings") : T("Could not sync watch history"), 3500, NULL);
  if (j)
    net_json_free(j);
}

static void submit(const char *payload) {
  int service = history_service();
  if (!service)
    return;
  const cJSON *g = store_node(GRANT);
  char headers[800];
  snprintf(headers, sizeof headers, "Authorization: Bearer %s\n%s: %s", js_str(g, "token", ""),
           service == HISTORY_TRAKT ? "trakt-api-version: 2\ntrakt-api-key" : "simkl-api-key", js_str(g, "client", ""));
  if (!net_post_hdr_t(service == HISTORY_TRAKT ? TRAKT "/sync/history" : SIMKL "/sync/history",
                      payload, "application/json", headers, 15000, reported, NULL))
    toast(T("Could not sync watch history"), 3500, NULL);
}

typedef struct {
  char payload[320], refresh[512], client[128];
} Pending;

static void renewed(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  Pending *p = ud;
  /* A sign-out, disconnect or profile switch while waiting must not reconnect the old account. */
  const cJSON *g = store_node(GRANT);
  if (history_service() == HISTORY_TRAKT && !strcmp(js_str(g, "refresh", ""), p->refresh) &&
      !strcmp(js_str(g, "client", ""), p->client)) {
    cJSON *j = status == 200 && body ? net_json(body) : NULL;
    if (save_token(HISTORY_TRAKT, p->client, j))
      submit(p->payload);
    else
      toast(T("Reconnect watch history in Settings"), 3500, NULL);
    if (j)
      net_json_free(j);
  }
  free(p);
}

void history_completed(const char *imdb, int series, int season, int episode) {
  int service = history_service();
  if (!service || !imdb || strncmp(imdb, "tt", 2) || !imdb[2] || strlen(imdb) > 20 ||
      strspn(imdb + 2, "0123456789") != strlen(imdb + 2) || (series && (season < 0 || episode < 1)))
    return;
  char payload[320];
  if (series)
    snprintf(payload, sizeof payload, "{\"shows\":[{\"ids\":{\"imdb\":\"%s\"},"
             "\"seasons\":[{\"number\":%d,\"episodes\":[{\"number\":%d}]}]}]}", imdb, season, episode);
  else
    snprintf(payload, sizeof payload, "{\"movies\":[{\"ids\":{\"imdb\":\"%s\"}}]}", imdb);
  const cJSON *g = store_node(GRANT);
  const char *refresh = js_str(g, "refresh", "");
  if (service != HISTORY_TRAKT || !valid(refresh, 512) || js_num(g, "expires", 0) > time(NULL) + 60) {
    submit(payload);
    return;
  }
  char secret[128], buf[1024];
  Pending *p = calloc(1, sizeof *p);
  if (p && registration(service, p->client, secret) && !strcmp(js_str(g, "client", ""), p->client)) {
    strcpy(p->refresh, refresh);
    strcpy(p->payload, payload);
    snprintf(buf, sizeof buf, "{\"refresh_token\":\"%s\",\"client_id\":\"%s\",\"client_secret\":\"%s\","
             "\"grant_type\":\"refresh_token\",\"redirect_uri\":\"urn:ietf:wg:oauth:2.0:oob\"}", refresh, p->client, secret);
    if (net_post_json(TRAKT "/oauth/token", buf, renewed, p))
      return;
  }
  free(p);
  toast(T("Reconnect watch history in Settings"), 3500, NULL);
}
