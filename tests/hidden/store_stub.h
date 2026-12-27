/* A store of one tree in memory, for the tests of this folder. */
#include "core/store.h"
#include <stddef.h>

static cJSON *root;
static unsigned serial = 1;
cJSON *store_node(const char *key) {
  return cJSON_GetObjectItemCaseSensitive(root, key);
}
int store_set_node(const char *key, cJSON *n) {
  if (store_node(key) != n) {
    cJSON_DeleteItemFromObjectCaseSensitive(root, key);
    cJSON_AddItemToObject(root, key, n);
  }
  serial++;
  return 1;
}
cJSON *store_branch(const char *key, int array) {
  if (!store_node(key))
    store_set_node(key, array ? cJSON_CreateArray() : cJSON_CreateObject());
  return store_node(key);
}
void store_remove(const char *key) {
  cJSON_DeleteItemFromObjectCaseSensitive(root, key);
  serial++;
}
unsigned store_serial(void) {
  return serial;
}
/* a store as it would be read at the start (or after another profile's was swapped in) */
static void store_is(const char *json) {
  cJSON_Delete(root);
  root = cJSON_Parse(json);
  serial++;
}
