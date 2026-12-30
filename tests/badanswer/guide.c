/* The parental guide (core/parental.c): a web page in place of the answer is not kept as a title without a guide. */
#include "core/parental.c"

static int fails;
#define CHECK(c)                                           \
  do {                                                     \
    if (!(c)) {                                            \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                             \
    }                                                      \
  } while (0)
static const char *dir;
static int asked, called;
static NetCb pend;
static void *pendUd;
unsigned net_get(const char *url, NetCb cb, void *ud) {
  asked++;
  pend = cb;
  pendUd = ud;
  return 1;
}
cJSON *net_json(const unsigned char *b) {
  return b ? cJSON_Parse((const char *)b) : NULL;
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
const char *store_data_dir(void) {
  return dir;
}
const char *T(const char *s) {
  return s;
}
static ParGuide got;
static void on_guide(const ParGuide *g, void *ud) {
  called++;
  got = *g;
}
static void answer(const char *b) {
  pend(200, (const unsigned char *)b, strlen(b), pendUd);
}
int main(int argc, char **argv) {
  dir = argv[1];
  parental_get("tt0944947", on_guide, NULL);
  answer("<html>Service busy</html>");
  CHECK(asked == 1 && called == 1 && got.n == 0);
  parental_get("tt0944947", on_guide, NULL);
  CHECK(asked == 2);
  answer(
      "{\"parentsGuide\":[{\"category\":\"VIOLENCE\",\"severityBreakdowns\":[{\"severityLevel\":\"none\",\"voteCount\":1},"
      "{\"severityLevel\":\"severe\",\"voteCount\":90}]}]}");
  CHECK(called == 2 && got.n == 1);
  parental_get("tt0944947", on_guide, NULL);
  CHECK(asked == 2 && called == 3 && got.n == 1);
  parental_get("tt0000001", on_guide, NULL); /* an answer with no guide is one, and kept */
  answer("{}");
  parental_get("tt0000001", on_guide, NULL);
  CHECK(asked == 3 && called == 5 && got.n == 0);
  if (fails) {
    fprintf(stderr, "%d FAILED\n", fails);
    return 1;
  }
  printf("badanswer guide: ok\n");
  return 0;
}
