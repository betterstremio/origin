/* core/addon_guide.c itself, with the network and the clock in this file's hands */
#include <time.h>
static time_t clock_; /* the time of day the module reads */
static time_t test_time(time_t *t) {
  (void)t;
  return clock_;
}
#define time test_time
#include "core/addon_guide.c"
#undef time
#include <assert.h>

static char asked[8][400];
static NetCb cbs[8];
static void *uds[8];
static int nasked;
static cJSON *answer;
unsigned net_get(const char *url, NetCb cb, void *ud) {
  assert(nasked < 8);
  snprintf(asked[nasked], sizeof asked[0], "%s", url);
  cbs[nasked] = cb;
  uds[nasked++] = ud;
  return 1;
}
struct cJSON *net_json(const unsigned char *body) {
  return answer = cJSON_Parse((const char *)body);
}
void net_json_free(struct cJSON *j) {
  cJSON_Delete(j);
}
void addon_join(char *out, size_t cap, const char *base, const char *tail) {
  snprintf(out, cap, "%s%s", base, tail);
}
void addon_extra_add(char *ex, size_t cap, const char *name, const char *value) {
  size_t l = strlen(ex);
  snprintf(ex + l, cap - l, "%s%s=%s", l ? "&" : "", name, value);
}
/* the oldest request still out is answered; its address must end in want */
static void answer_(const char *want, int status, const char *body) {
  size_t a = strlen(asked[0]), b = strlen(want);
  if (!nasked || a < b || strcmp(asked[0] + a - b, want)) {
    printf("FAILED: asked %s, not %s\n", nasked ? asked[0] : "nothing", want);
    exit(1);
  }
  NetCb cb = cbs[0];
  void *ud = uds[0];
  nasked--;
  memmove(asked, asked + 1, sizeof asked - sizeof asked[0]);
  memmove(cbs, cbs + 1, sizeof cbs - sizeof cbs[0]);
  memmove(uds, uds + 1, sizeof uds - sizeof uds[0]);
  cb(status, (const unsigned char *)body, strlen(body), ud);
}
static void shows(const char *id, const char *want) {
  LiveShow s[8];
  char got[300] = "";
  int n = addon_guide_shows(id, clock_, s, 8);
  assert(!!n == addon_guide_has(id, clock_));
  for (int i = 0; i < n; i++)
    snprintf(got + strlen(got), sizeof got - strlen(got), "%s%s", i ? "," : "", s[i].title);
  if (strcmp(got, want)) {
    printf("FAILED: %s: %s, not %s\n", id, got, want);
    exit(1);
  }
}
#define SHOW(t, a, b) "{\"title\":\"" t "\",\"startTime\":\"" a ":00.000Z\",\"endTime\":\"" b ":00.000Z\"}"
#define CH(id, v) "{\"id\":\"" id "\",\"type\":\"tv\",\"videos\":[" v "]}"

int main(void) {
  CatalogDef d = { .title = "Channels", .type = "tv", .path = "http://a/catalog/tv/channels", .skip = 1 };
  snprintf(d.url, sizeof d.url, "%s.json", d.path);
  assert(sb_parse_release("2026-09-12T10:00:00Z", &clock_));
  /* a catalogue without a guide asks for nothing */
  assert(!addon_guide_seen(&d, clock_) && !nasked);
  d.guide = 1;
  /* the first half of the day: that day alone, its pages until one is empty; one answer is enough to stop waiting */
  assert(addon_guide_seen(&d, clock_) && addon_guide_seen(&d, clock_) && nasked == 1);
  answer_(
      "/channels/date=2026-09-12.json", 200,
      "{\"metasDetailed\":[" CH(
          "c:1",
          SHOW("Late", "2026-09-12T11:00", "2026-09-12T12:00") "," SHOW("Now", "2026-09-12T09:30", "2026-09-12T11:00") "," SHOW(
              "Gone", "2026-09-12T08:00",
              "2026-09-12T09:30")) "," CH("c:2",
                                          "{\"title\":\"An episode\",\"released\":\"2026-09-12T11:00:00Z\"}") "]}");
  assert(!addon_guide_seen(&d, clock_));
  shows("c:1", "Now,Late");
  shows("c:2", "");
  shows("c:9", "");
  answer_("date=2026-09-12&skip=2.json", 200,
          "{\"metasDetailed\":[" CH("c:3", SHOW("News", "2026-09-12T10:00", "2026-09-12T10:30")) "]}");
  answer_("date=2026-09-12&skip=3.json", 200, "{\"metasDetailed\":[]}");
  assert(!nasked);
  shows("c:3", "News");
  /* nothing more for 15 minutes; then what is new takes the place of what it covers */
  clock_ += 890;
  addon_guide_seen(&d, clock_);
  assert(!nasked);
  clock_ += 20;
  addon_guide_seen(&d, clock_);
  answer_("/channels/date=2026-09-12.json", 200,
          "{\"metasDetailed\":[" CH("c:1", SHOW("Extra", "2026-09-12T11:00", "2026-09-12T11:30")) "]}");
  shows("c:1", "Now,Extra");
  /* the same page again: the addon does not know pages */
  answer_("skip=1.json", 200, "{\"metasDetailed\":[" CH("c:1", SHOW("x", "2026-09-12T11:00", "2026-09-12T11:30")) "]}");
  assert(!nasked);
  shows("c:1", "Now,Extra");
  /* a request that fails: what is kept stays, and it is tried again after one minute, then two */
  clock_ += 901;
  addon_guide_seen(&d, clock_);
  answer_("date=2026-09-12.json", 500, "no");
  shows("c:1", "Now,Extra");
  clock_ += 59;
  assert(!addon_guide_seen(&d, clock_) && !nasked);
  clock_ += 2;
  addon_guide_seen(&d, clock_);
  answer_("date=2026-09-12.json", 0, "");
  clock_ += 100;
  addon_guide_seen(&d, clock_);
  assert(!nasked);
  /* the last half of the day: the next one too; with a category, and as plain "metas" */
  snprintf(d.extra, sizeof d.extra, "genre=News");
  snprintf(d.url, sizeof d.url, "%s/genre=News.json", d.path);
  d.skip = 0;
  assert(sb_parse_release("2026-12-31T20:00:00Z", &clock_));
  assert(addon_guide_seen(&d, clock_));
  answer_("/channels/genre=News&date=2026-12-31.json", 200,
          "{\"metas\":[" CH("c:1", SHOW("Eve", "2026-12-31T19:00", "2027-01-01T00:30")) "]}");
  answer_(
      "/channels/genre=News&date=2027-01-01.json", 200,
      "{\"metas\":[" CH("c:1", SHOW("Eve", "2026-12-31T19:00", "2027-01-01T00:30") "," SHOW(
                                   "Day", "2027-01-01T00:30", "2027-01-01T02:00") "," SHOW("Far", "2027-01-01T23:00",
                                                                                           "2027-01-01T23:30")) "]}");
  assert(!nasked);
  shows("c:1", "Eve,Day");
  /* the clock put back does not stop it for ever */
  clock_ -= 86400;
  addon_guide_seen(&d, clock_);
  assert(nasked == 1);
  /* more channels than are kept, and one with a great many programmes */
  static char big[400000];
  int l = snprintf(big, sizeof big, "{\"metas\":[");
  for (int i = 0; i < 2500; i++)
    l += snprintf(big + l, sizeof big - l, "%s" CH("n:%d", SHOW("T", "2026-12-30T20:00", "2026-12-30T21:00")),
                  i ? "," : "", i);
  l += snprintf(big + l, sizeof big - l, "]}");
  answer_("date=2026-12-30.json", 200, big);
  answer_("date=2026-12-31.json", 200, "{\"metasDetailed\":[]}");
  shows("n:7", "T");
  shows("n:2499", "");
  for (int i = 0; i < nchans; i++) {
    free(chans[i].id);
    free(chans[i].p);
    free(chans[i].text);
  }
  for (int i = 0; i < nguides; i++)
    free(guides[i]);
  puts("an addon's TV guide passed");
  return 0;
}
