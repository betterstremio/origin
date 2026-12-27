/* The rows of Home, Shows, Movies and Catalogue without the titles put away as "Not interested": the first page, the
   ones after it, and a card put away while its row is on screen. The board's own code (its row handling only: the
   drawing and the network are not linked), with made-up addon answers. */
#include "screens/board.c"
#include "store_stub.h"
#include <assert.h>

Scr SCR = SCR_HOME;
static int asked, askedSkip;
double app_now(void) {
  return 1000;
}
int app_ptr_hold(void) {
  return 0;
}
int form_touch(void) {
  return 0;
}
const char *T(const char *en) {
  return en;
}
void focus_pop(FocusPop *f) {
  (void)f;
}
void accent_tint_fetch(const char *id, const char *poster, const char *logo) {
  (void)id, (void)poster, (void)logo;
}
void anime_page_ask(const AnimeRow *r, AlCb cb, void *ud) {
  (void)r, (void)cb, (void)ud;
}
void itemlist_clear(ItemList *l) {
  free(l->items);
  memset(l, 0, sizeof *l);
}
void itemlist_free(ItemList *l) {
  if (l)
    free(l->items);
  free(l);
}
void sb_catalog_page(const CatalogDef *def, int skip, void (*cb)(ItemList *, int, void *), void *ud) {
  (void)def, (void)cb, (void)ud;
  asked++;
  askedSkip = skip;
}
void sb_catalog_url(const char *url, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  (void)url, (void)type, (void)n, (void)cb, (void)ud;
}
void sb_catalog_url_no_anime(const char *url, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  (void)url, (void)type, (void)n, (void)cb, (void)ud;
}
const char *sb_logo_of(const Item *it, char *buf, size_t cap) {
  (void)it, (void)buf, (void)cap;
  return "";
}
const char *sb_poster_of(const Item *it, char *buf, size_t cap) {
  (void)it, (void)buf, (void)cap;
  return "";
}
int sb_search_defs_type(const char *q, CatalogDef *out, int max, int live) {
  (void)q, (void)out, (void)max, (void)live;
  return 0;
}
int sb_type_channel(const char *type) {
  return !strcmp(type, "tv") || !strcmp(type, "channel");
}

static Item film(int k) {
  Item it;
  memset(&it, 0, sizeof it);
  snprintf(it.id, sizeof it.id, "tt%d", k);
  snprintf(it.type, sizeof it.type, "movie");
  return it;
}
/* films from..to, as an addon answers a page */
static ItemList *page(int from, int to) {
  ItemList *l = calloc(1, sizeof *l);
  l->n = l->total = to - from + 1;
  l->items = calloc((size_t)l->n, sizeof *l->items);
  for (int k = from; k <= to; k++)
    l->items[k - from] = film(k);
  return l;
}
static void put_away(int from, int to) {
  for (int k = from; k <= to; k++) {
    Item it = film(k);
    hidden_add(&it);
  }
}
/* the board of that kind with n rows of a catalogue that pages, nothing in them yet */
static Board *rows(int at, int kind, int n) {
  Board *b = &boards[at];
  memset(b, 0, sizeof *b);
  b->kind = kind;
  b->winRow = -1;
  b->n = n;
  for (int i = 0; i < n; i++) {
    b->rows[i].recsIdx = -1;
    b->rows[i].hasDef = 1;
    b->rows[i].def.skip = 1;
  }
  asked = askedSkip = 0;
  return b;
}
static int has(const Row *r, int k) {
  Item it = film(k);
  for (int i = 0; i < r->items.n; i++)
    if (!strcmp(r->items.items[i].id, it.id))
      return 1;
  return 0;
}
static void test_first_page(void) {
  store_is("{}");
  put_away(1, 18);
  Board *b = rows(0, 0, 2);
  Row *r = &b->rows[0];
  on_catalog(page(1, 20), 0, tok(b, 0));
  assert(r->items.n == 2 && !has(r, 18) && has(r, 19) && !r->hidden && r->more);
  row_more(b, 0); /* two cards: the next page is asked, after all that the addon sent */
  assert(asked == 1 && askedSkip == 20);
  on_catalog(page(1, 5), 0, tok(b, 1)); /* nothing left: as a row that came back empty */
  assert(b->rows[1].hidden && !b->rows[1].items.n);
}
static void test_next_pages(void) {
  store_is("{}");
  put_away(21, 41);
  Board *b = rows(0, 0, 1);
  Row *r = &b->rows[0];
  on_catalog(page(1, 20), 0, tok(b, 0));
  r->paging = 1;
  on_page(page(21, 40), 1, tok(b, 0)); /* all of it put away: not the end of the catalogue */
  assert(r->items.n == 20 && r->more && r->skipAt == 40);
  r->paging = 1;
  on_page(page(41, 60), 1, tok(b, 0));
  assert(r->items.n == 39 && !has(r, 41) && has(r, 42) && r->skipAt == 60);
  r->paging = 1;
  on_page(page(41, 60), 1, tok(b, 0)); /* the same page again: that is the end */
  assert(r->items.n == 39 && !r->more);
}
/* a collection's page, Continue Watching and My List are the viewer's own: they keep the title */
static void test_kept(void) {
  store_is("{}");
  put_away(1, 1);
  Board *b = rows(2, 2, 1);
  colPend = 2;
  on_catalog(page(1, 3), 0, tok(b, 0));
  assert(b->rows[0].items.n == 3);
  b = rows(0, 0, 3);
  b->rows[0].isCw = 1;
  b->rows[1].isMl = 1;
  assert(!row_hides(b, &b->rows[0]) && !row_hides(b, &b->rows[1]) && row_hides(b, &b->rows[2]));
}
static void test_put_away_on_screen(void) {
  store_is("{}");
  Board *b = rows(0, 0, 3), *movies = rows(1, 1, 1);
  on_catalog(page(1, 10), 0, tok(b, 0));
  on_catalog(page(5, 5), 0, tok(b, 1));
  on_catalog(page(20, 30), 0, tok(b, 2));
  on_catalog(page(1, 10), 0, tok(movies, 0));
  b->rows[0].col = 4;
  asked = 0;
  Item five = film(5), ten = film(10);
  hidden_add(&five);
  board_title_hidden(&five);
  /* the card after it takes its place, the other rows and tabs lose it too, and a row it was alone in closes */
  assert(b->rows[0].items.n == 9 && b->rows[0].col == 4 && !strcmp(b->rows[0].items.items[4].id, "tt6"));
  assert(b->rows[1].closing && !has(&movies->rows[0], 5) && b->rowIdx == 0 && asked == 1);
  b->rows[0].col = 8; /* the last one: the focus steps back */
  hidden_add(&ten);
  board_title_hidden(&ten);
  assert(b->rows[0].items.n == 8 && b->rows[0].col == 7);
  /* the focus in a row that closes goes to the next one there is */
  b = rows(0, 0, 3);
  on_catalog(page(1, 1), 0, tok(b, 0));
  on_catalog(page(1, 1), 0, tok(b, 1));
  on_catalog(page(1, 3), 0, tok(b, 2));
  Item one = film(1);
  hidden_add(&one);
  board_title_hidden(&one);
  assert(b->rows[0].closing && b->rows[1].closing && b->rowIdx == 2 && b->rows[2].items.n == 2);
}
int main(void) {
  test_first_page();
  test_next_pages();
  test_kept();
  test_put_away_on_screen();
  puts("rows without the hidden titles passed");
  return 0;
}
