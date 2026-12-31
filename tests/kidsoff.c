/* For the tests that link core/stremio.c: no Kids profile in use (core/kidsgate.h lets everything through). */
#include "core/kidsgate.h"
int kidsoff_on; /* 1: a test plays one in use, for the code that only asks kg_on */
int kg_on(void) {
  return kidsoff_on;
}
int kg_no_key(void) {
  return 0;
}
int kg_down(void) {
  return 0;
}
void kg_again(void) {}
int kg_state(const char *type, const char *id) {
  (void)type;
  (void)id;
  return 1;
}
void kg_want(const char *type, const char *id) {
  (void)type;
  (void)id;
}
unsigned kg_version(void) {
  return 1;
}
int kg_meta(cJSON *m, const char *type, const char *id) {
  (void)m;
  (void)type;
  (void)id;
  return 1;
}
void kg_list(ItemList *l, int enough, KgCb cb, void *ud) {
  (void)enough;
  cb(l, ud);
}
void kg_list_by(ItemList *l, int enough, KgCb cb, void *ud, int (*rank)(void *ud)) {
  (void)rank;
  kg_list(l, enough, cb, ud);
}
void kg_list_first(ItemList *l, int enough, KgCb cb, void *ud) {
  (void)enough;
  cb(l, ud);
}
void kg_search_new(void) {}
void kg_now(ItemList *l) {
  (void)l;
}
int kg_item(Item *it) {
  (void)it;
  return 1;
}
