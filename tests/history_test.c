/* Run from a fresh temporary working directory. No real account or HTTP requests. */
#include "core/history.h"
#include "core/store.h"
#include "core/net.h"
#include "ui/qrcard.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static cJSON *grant, *inactive;
static int retired;
static StoreScopeObserver observe;
void store_scope_observe(StoreScopeObserver fn) { observe = fn; }
int store_flush(void) { return 1; }
int store_sign_out(void) { retired++; return 1; }
int store_scope_replace(const char *scope, const char *k, const cJSON *old, const cJSON *fresh) {
  assert(!strcmp(scope, "A") && cJSON_Compare(old, inactive, 1));
  cJSON_Delete(inactive);
  inactive = cJSON_Duplicate(fresh, 1);
  return !!inactive;
}
static NetCb reply;
static void *context;
static QrCardOpts card;
static double now;
static int sent;
static char url[512], data[1024], hdr[800];
double app_now(void) { return now; }
const char *update_current(void) { return "1.2.3"; }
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
  assert(retired == 2);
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
  assert(!grant && sent == before + 3 && strstr(hdr, "Bearer new"));
  assert(!strcmp(cJSON_GetObjectItem(inactive, "refresh")->valuestring, "rotated"));
  cJSON_Delete(inactive);
  inactive = NULL;
  grant = cJSON_Parse("{\"service\":\"simkl\",\"client\":\"sim\",\"token\":\"old\",\"refresh\":\"first\",\"expires\":1}");
  history_completed("tt003", 0, 0, 0);
  assert(strstr(url, "/oauth2/token?client_id=sim") && strstr(data, "grant_type=refresh_token"));
  answer("{\"access_token\":\"updated\",\"refresh_token\":\"second\",\"expires_in\":600}");
  assert(strstr(hdr, "Bearer updated") && strstr(data, "tt003"));
  history_disconnect();
  remove("history-apps.json");
  puts("history tests passed");
}
