/* Nuvio's Home settings ("nvHomeCats"): checking a list that came down, and what it says of one catalogue. Pure work on
   the trees it is given (tested alone in tests/nuvio). */
#ifndef SB_NUVIO_HOME_H
#define SB_NUVIO_HOME_H
#include "cJSON.h"

typedef struct {
  const cJSON *ad, *cat;
  int ai, ci, idx, listed, ord;
  const char *title; /* the title Nuvio gives it, or NULL */
} CatRef;

int nv_home_items_ok(const cJSON *items); /* an array of items this build can read */
const cJSON *nv_home_item(const cJSON *items, const cJSON *ad, const char *type, const char *id);
int nv_home_hidden(const cJSON *it);
int nv_home_cmp(const CatRef *a, const CatRef *b);
int nv_home_ref(const cJSON *items, CatRef *r);
#endif
