#ifndef SB_CATGRID_H
#define SB_CATGRID_H
#include "core/app.h"
typedef struct {
  CatalogDef def;
  char title[96];
  int tmdbCol; /* a TMDB collection's id (Search's collection card): its films, not an addon's catalog */
} CatParams;
extern Screen catScreen;
const CatParams *catgrid_now(void); /* the catalogue it shows, or showed last */
#endif
