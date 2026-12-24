/* Nuvio's Home settings, alone: tests/nuvio/run.sh builds this with nuvio_home.c and cJSON. */
#include "core/nuvio_home.h"
#include "core/json.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sb_addon_key(const cJSON *a, char *out, size_t cap) {
  const char *id = js_str(js_obj(a, "manifest"), "id", NULL);
  snprintf(out, cap, "%s", id && *id ? id : js_str(a, "transportUrl", ""));
}

static int fails, checks;
#define CHECK(c, what)                               \
  do {                                               \
    checks++;                                        \
    if (!(c)) {                                      \
      fails++;                                       \
      printf("FAIL %s (line %d)\n", what, __LINE__); \
    }                                                \
  } while (0)

static cJSON *J(const char *s) {
  cJSON *j = cJSON_Parse(s);
  if (!j) {
    printf("bad json: %s\n", s);
    exit(2);
  }
  return j;
}
static cJSON *num(double v) {
  cJSON *n = cJSON_CreateNumber(0);
  n->valuedouble = v;
  return n;
}
static int ok(const char *s) {
  cJSON *j = J(s);
  int r = nv_home_items_ok(j);
  cJSON_Delete(j);
  return r;
}
#define ITEM(extra) "[{\"addon_id\":\"a\",\"type\":\"movie\",\"catalog_id\":\"top\"" extra "}]"

static void validation(void) {
  CHECK(nv_home_items_ok(NULL) == 0, "no list is refused");
  CHECK(ok("{}") == 0 && ok("\"x\"") == 0 && ok("null") == 0, "a list that is not an array is refused");
  CHECK(ok("[]") == 1, "an empty list is fine");
  CHECK(ok("[{}]") == 0, "an empty object is refused");
  CHECK(ok("[1]") == 0 && ok("[null]") == 0 && ok("[[]]") == 0, "an item that is not an object is refused");
  CHECK(ok("[{\"type\":\"movie\",\"catalog_id\":\"top\"}]") == 0, "no addon_id is refused");
  CHECK(ok("[{\"addon_id\":\"a\",\"catalog_id\":\"top\"}]") == 0, "no type is refused");
  CHECK(ok("[{\"addon_id\":\"a\",\"type\":\"movie\"}]") == 0, "no catalog_id is refused");
  CHECK(ok("[{\"addon_id\":1,\"type\":\"movie\",\"catalog_id\":\"top\"}]") == 0, "a number addon_id is refused");
  CHECK(ok("[{\"addon_id\":\"a\",\"type\":null,\"catalog_id\":\"top\"}]") == 0, "a null type is refused");
  CHECK(ok("[{\"addon_id\":\"a\",\"type\":\"movie\",\"catalog_id\":[]}]") == 0, "an array catalog_id is refused");
  CHECK(ok(ITEM("")) == 1, "the three ids are enough");
  CHECK(ok(ITEM(",\"enabled\":false")) == 1 && ok(ITEM(",\"enabled\":null")) == 1, "enabled: a bool or null");
  CHECK(ok(ITEM(",\"enabled\":\"no\"")) == 0 && ok(ITEM(",\"enabled\":0")) == 0, "enabled: nothing else");
  CHECK(ok(ITEM(",\"is_collection\":\"yes\"")) == 0, "is_collection must be a bool");
  CHECK(ok(ITEM(",\"custom_title\":\"Mine\"")) == 1 && ok(ITEM(",\"custom_title\":null")) == 1, "custom_title");
  CHECK(ok(ITEM(",\"custom_title\":5")) == 0, "custom_title must be a string");
  CHECK(ok(ITEM(",\"order\":0")) == 1 && ok(ITEM(",\"order\":-7")) == 1 && ok(ITEM(",\"order\":null")) == 1,
        "order: a whole number or null");
  CHECK(ok(ITEM(",\"order\":2147483647")) == 1 && ok(ITEM(",\"order\":-2147483648")) == 1, "order: the 32-bit ends");
  CHECK(ok(ITEM(",\"order\":2147483648")) == 0 && ok(ITEM(",\"order\":-2147483649")) == 0, "order: past 32 bits");
  CHECK(ok(ITEM(",\"order\":1e10")) == 0, "order: far past 32 bits");
  CHECK(ok(ITEM(",\"order\":1.5")) == 0 && ok(ITEM(",\"order\":0.1")) == 0, "order: not whole");
  CHECK(ok(ITEM(",\"order\":\"1\"")) == 0 && ok(ITEM(",\"order\":true")) == 0, "order: not a number");
  cJSON *l = J(ITEM(""));
  cJSON_AddItemToObject(cJSON_GetArrayItem(l, 0), "order", num(NAN));
  CHECK(nv_home_items_ok(l) == 0, "order: NaN is refused");
  cJSON_Delete(l);
  l = J(ITEM(""));
  cJSON_AddItemToObject(cJSON_GetArrayItem(l, 0), "order", num(INFINITY));
  CHECK(nv_home_items_ok(l) == 0, "order: infinity is refused");
  cJSON_Delete(l);
  CHECK(ok("[{\"addon_id\":\"\",\"type\":\"collection\",\"catalog_id\":\"c1\",\"is_collection\":true,\"enabled\":true,"
           "\"order\":3,\"custom_title\":\"Picks\"}]") == 1,
        "a collection item is accepted");
  CHECK(ok("[{\"addon_id\":\"a\",\"type\":\"movie\",\"catalog_id\":\"top\"},{\"addon_id\":\"a\"}]") == 0,
        "one bad item refuses the whole list");
}

static const cJSON *AD, *CAT;
static int ref_of(const char *items, CatRef *r) {
  cJSON *l = items ? J(items) : NULL;
  *r = (CatRef){ AD, CAT, 0, 0, 0, 0, 0, NULL };
  int shown = nv_home_ref(l, r);
  if (r->title) {
    static char keep[8][64];
    static int k;
    snprintf(keep[k % 8], 64, "%s", r->title);
    r->title = keep[k++ % 8];
  }
  cJSON_Delete(l);
  return shown;
}
static void refs(void) {
  AD = J("{\"transportUrl\":\"https://x/manifest.json\",\"manifest\":{\"id\":\"addon.a\"}}");
  CAT = J("{\"type\":\"movie\",\"id\":\"top\"}");
  CatRef r;
  CHECK(ref_of(NULL, &r) == 1 && !r.listed && r.ord == 2147483647 && !r.title, "no settings: shown, not listed");
  CHECK(ref_of("[]", &r) == 1 && !r.listed, "an empty list lists nothing");
  CHECK(ref_of("[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":4}]", &r) == 1 &&
            r.listed && r.ord == 4,
        "found by the manifest id");
  CHECK(ref_of("[{\"addon_id\":\"addon.a\",\"type\":\"series\",\"catalog_id\":\"top\",\"order\":4}]", &r) == 1 &&
            !r.listed,
        "another type is another catalogue");
  CHECK(ref_of("[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"new\",\"order\":4}]", &r) == 1 &&
            !r.listed,
        "another catalogue id is another catalogue");
  CHECK(ref_of("[{\"addon_id\":\"other\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":4}]", &r) == 1 &&
            !r.listed,
        "another addon is another catalogue");
  CHECK(ref_of("[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"top\",\"enabled\":false}]", &r) == 0,
        "hidden by Nuvio");
  CHECK(ref_of("[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"top\",\"enabled\":true}]", &r) == 1 &&
            r.listed,
        "enabled is shown");
  CHECK(ref_of("[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"top\",\"custom_title\":\"Mine\"}]",
               &r) == 1 &&
            r.title && !strcmp(r.title, "Mine"),
        "its own title");
  CHECK(ref_of("[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"top\",\"custom_title\":\"\"}]", &r) ==
                1 &&
            !r.title,
        "an empty title is none");
  CHECK(ref_of("[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"top\",\"is_collection\":true,"
               "\"enabled\":false}]",
               &r) == 1 &&
            !r.listed,
        "a collection entry is not a catalogue's");
  CHECK(ref_of("[{\"addon_id\":\"\",\"type\":\"movie\",\"catalog_id\":\"top\",\"enabled\":false}]", &r) == 1 &&
            !r.listed,
        "an entry with no addon is skipped");
  CHECK(ref_of("[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":-5}]", &r) == 1 &&
            r.ord == -5,
        "a negative order");
  const char *odd[] = { "1.5", "1e10", "-3e9", "null", "\"2\"", "true" };
  for (int i = 0; i < 6; i++) {
    char s[200];
    snprintf(s, sizeof s, "[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":%s}]",
             odd[i]);
    CHECK(ref_of(s, &r) == 1 && r.listed && r.ord == 2147483647,
          "an order that is not a whole 32-bit number goes last");
  }
  cJSON *l = J("[{\"addon_id\":\"addon.a\",\"type\":\"movie\",\"catalog_id\":\"top\"}]");
  cJSON_AddItemToObject(cJSON_GetArrayItem(l, 0), "order", num(NAN));
  r = (CatRef){ AD, CAT, 0, 0, 0, 0, 0, NULL };
  CHECK(nv_home_ref(l, &r) == 1 && r.listed && r.ord == 2147483647, "a NaN order goes last");
  cJSON_Delete(l);
  cJSON *noman = J("{\"transportUrl\":\"https://y/manifest.json\"}");
  l = J("[{\"addon_id\":\"https://y/manifest.json\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":9}]");
  r = (CatRef){ noman, CAT, 0, 0, 0, 0, 0, NULL };
  CHECK(nv_home_ref(l, &r) == 1 && r.ord == 9, "found by the addon's key when its manifest has no id");
  cJSON_Delete(l);
  cJSON_Delete(noman);
  cJSON_Delete((cJSON *)AD);
  cJSON_Delete((cJSON *)CAT);
}

static CatRef R(int listed, int ord, int idx) {
  return (CatRef){ NULL, NULL, 0, 0, idx, listed, ord, NULL };
}
static void ordering(void) {
  CatRef l1 = R(1, 1, 5), l2 = R(1, 2, 0), u0 = R(0, 2147483647, 0), u1 = R(0, 2147483647, 1),
         last = R(1, 2147483647, 0);
  CHECK(nv_home_cmp(&l1, &l2) < 0 && nv_home_cmp(&l2, &l1) > 0, "the lower order comes first");
  CHECK(nv_home_cmp(&l2, &u0) < 0 && nv_home_cmp(&u0, &l2) > 0, "a listed one comes before an unlisted one");
  CHECK(nv_home_cmp(&last, &u0) < 0, "a listed one with no usable order still comes before an unlisted one");
  CHECK(nv_home_cmp(&u0, &u1) < 0 && nv_home_cmp(&u1, &u0) > 0, "unlisted ones keep addon order");
  CHECK(nv_home_cmp(&u0, &u0) == 0, "a catalogue equals itself");
  CatRef a = R(1, 3, 2), b = R(1, 3, 7);
  CHECK(nv_home_cmp(&a, &b) < 0, "the same order: addon order");
  CatRef in[6] = { u1, l2, last, l1, u0, a };
  for (int i = 1; i < 6; i++)
    for (int j = i; j > 0 && nv_home_cmp(&in[j], &in[j - 1]) < 0; j--) {
      CatRef t = in[j];
      in[j] = in[j - 1];
      in[j - 1] = t;
    }
  CHECK(in[0].ord == 1 && in[1].ord == 2 && in[2].ord == 3 && in[3].listed && in[3].ord == 2147483647 &&
            !in[4].listed && in[4].idx == 0 && in[5].idx == 1,
        "sorted: by order, then the listed ones with no order, then the rest in addon order");
}

static void local_choice(void) { /* Settings > Home rows, for an account with no Home settings of its own */
  CatRef r = R(0, 2147483647, 3), t = R(0, 2147483647, 9), n = R(0, 2147483647, 1);
  CHECK(nv_home_local("hide", &r) == 0, "a hidden catalogue is left out");
  CHECK(nv_home_local("top", &t) == 1 && t.listed && t.ord == 0, "a catalogue set first is listed with order 0");
  CHECK(nv_home_local("", &n) == 1 && !n.listed && n.ord == 2147483647, "no choice: the catalogue is as it was");
  CHECK(nv_home_local("show", &n) == 1 && !n.listed, "Shown is the same as no choice");
  CHECK(nv_home_local("top", &t) == 1 && nv_home_cmp(&t, &n) < 0,
        "a first one comes before the others, whatever its place");
  CatRef t2 = R(0, 2147483647, 2);
  nv_home_local("top", &t2);
  CHECK(nv_home_cmp(&t2, &t) < 0, "the ones set first keep addon order among themselves");
}

int main(void) {
  local_choice();
  validation();
  refs();
  ordering();
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
