/* Settings > Home rows: this profile's own say of which catalogues Home shows and in what order, kept as one value,
   "homeRows": {"own":true, "addon":"<id>", "order":["<row id>",...], "hide":["<row id>",...]}. A row's id is a hash of
   where the catalogue is asked, so it keeps when the addons change places. Pure work on the tree it is given (tested
   alone in tests/addons) */
#ifndef SB_HOMEROWS_H
#define SB_HOMEROWS_H
#include "cJSON.h"
#include <stddef.h>

#define HOMEROWS_KEY "homeRows"
#define CATROWS_KEY "catalogueRows" /* the same for the Catalogue tab ("own" says nothing there) */
#define HOMEROW_ID 9 /* 8 hex digits and the end */
void homerow_id(const char *path, char *out); /* out: HOMEROW_ID bytes */

int homerows_has(const cJSON *node, const char *list, const char *id); /* id's place in "order" or "hide", or -1 */
const char *homerows_addon(const cJSON *node); /* the only addon Home takes catalogues from, or "" for all */
/* a new value for the store, made from the old one (NULL: none yet); NULL when there was no memory */
cJSON *homerows_with_hidden(const cJSON *node, const char *id, int hide);
/* the rows on Home in their new order; one that is not among them (hidden, or of an addon left out) keeps its place. n
   0: the addons' order again */
cJSON *homerows_with_order(const cJSON *node, const char *const *ids, int n);
cJSON *homerows_with_addon(const cJSON *node, const char *addon);
cJSON *homerows_with_own(const cJSON *node,
                         int own); /* a Nuvio account's Home settings are left aside (own), or rule */
#endif
