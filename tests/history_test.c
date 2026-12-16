/* Run from a fresh temporary working directory. No real account or HTTP requests. */
#include "core/history.h"
#include "core/store.h"
#include "core/net.h"
#include "ui/qrcard.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static cJSON *grant;
static NetCb reply;
static void *context;
static QrCardOpts card;
static double now;
static int sent;
static char url[512], data[1024], hdr[800];
double app_now(void) { return now; }
const char *T(const char *s) { return s; }
void toast(const char *s, int ms, const char *k) {}
void qrcard_show(const QrCardOpts *o) { card = *o; }
void qrcard_close(void) {}
const char *store_data_dir(void) { return "."; }
cJSON *store_node(const char *k) { return grant; }
void store_remove(const char *k) { cJSON_Delete(grant); grant = NULL; }
int store_set_node(const char *k, cJSON *j) { store_remove(k); grant = j; return 1; }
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
unsigned net_get_timeout(const char *u, int t, NetCb cb, void *ud) {
  return net_post_hdr_t(u, "", "", "", t, cb, ud);
}
unsigned net_post_json(const char *u, const char *b, NetCb cb, void *ud) {
  return net_post_hdr_t(u, b, "", "", 0, cb, ud);
}
static void answer(const char *json) { reply(200, (const unsigned char *)json, strlen(json), context); }

int main(void) {
  FILE *f = fopen("history-apps.json", "wx");
  assert(f);
  fputs("{\"trakt_client_id\":\"test\",\"trakt_client_secret\":\"fake\",\"simkl_client_id\":\"sim\"}", f);
  fclose(f);
  history_completed("tt123", 0, 0, 0);
  assert(!sent);
  for (int service = HISTORY_TRAKT; service <= HISTORY_SIMKL; service++) {
    history_connect(service, NULL);
    assert(strstr(url, service == HISTORY_TRAKT ? "/oauth/device/code" : "/oauth/pin?"));
    answer("{\"user_code\":\"ABC\",\"device_code\":\"xyz\"}");
    now += 6;
    assert(!card.check(card.ud));
    assert(strstr(url, service == HISTORY_TRAKT ? "/oauth/device/token" : "/oauth/pin/ABC?"));
    answer("{\"access_token\":\"mock\"}");
    assert(card.check(card.ud));
    card.onClose(card.ud);
    assert(history_service() == service);
    int before = sent;
    history_completed("unmapped", 0, 0, 0);
    history_completed("tt123", 1, 1, 0);
    assert(sent == before);
    history_completed("tt123", 0, 0, 0);
    assert(strstr(hdr, "Bearer mock") && strstr(hdr, service == HISTORY_TRAKT ? "trakt-api-key: test" : "simkl-api-key: sim"));
    assert(strstr(url, "/sync/history") && strstr(data, "movies") && strstr(data, "tt123"));
    history_completed("tt456", 1, 2, 3);
    cJSON *payload = cJSON_Parse(data);
    assert(payload && strstr(data, "\"number\":2") && strstr(data, "\"number\":3"));
    cJSON_Delete(payload);
    history_disconnect();
    assert(!history_service());
  }
  history_connect(HISTORY_SIMKL, NULL);
  answer("{\"user_code\":\"ABC\"}");
  now += 6;
  assert(!card.check(card.ud));
  card.onClose(card.ud);
  answer("{\"access_token\":\"late\"}");
  assert(!history_service());
  remove("history-apps.json");
  puts("history tests passed");
}
