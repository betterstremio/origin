#ifndef SB_CATGRID_H
#define SB_CATGRID_H
#include "core/app.h"
typedef struct {
  CatalogDef def;
  char title[96];
  int tmdbCol; /* a TMDB collection's id (Search's collection card): its films, not an addon's catalog */
} CatParams;
extern Screen catScreen;
/* the same page on a phone (screens/phone_cat.c): the list is this one's */
const ItemList *cat_items(void);
const char *cat_title(void);
int cat_loading(void);
int cat_no_answer(void); /* nothing came: it failed, it is not empty */
void cat_retry(void); /* asks again for a list with nothing in it */
unsigned cat_gen(void); /* changes when the list starts again */
void cat_need(int last); /* the card `last` is on screen: the next page when it is near the end */
int cat_opts(void); /* what can be chosen in it (a genre, a year): how many, 0 nothing */
const char *cat_opt_name(int i);
int cat_opt(void); /* the chosen one, -1 none */
void cat_set_opt(int i);
#endif
