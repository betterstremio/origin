#ifndef SB_CATGRID_H
#define SB_CATGRID_H
#include "core/app.h"
typedef struct {
  CatalogDef def;
  char title[96];
  int hides; /* a row of what is offered: the titles put away as "Not interested" are left out */
  int tmdbCol; /* a TMDB collection's id (Search's collection card): its films, not an addon's catalog */
} CatParams;
extern Screen catScreen;
void cat_title_hidden(const Item *it); /* put away as "Not interested": its card goes */
#endif
