/* tests/reader: the list a screen reader gets of a phone's page (core/reader.c): a button is called by the words on it
   or, a poster, by its name; what a sheet covers is not there; the order is the page's; a thing keeps its number while
   the page scrolls; a double tap reaches the target, and coming to a card at the edge brings the next ones in. */
#define SB_SCREEN_READER 1
#define SB_READER_ITEMS 1
#include "../../src/core/reader.c"

static int fails;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                    \
    }                                             \
  } while (0)

/* ---- the rest of the app ---- */
static Uint32 clock_ms = 1000;
static int rtl, on = 1, told, taps, lastA, backs;
static char said[200];
Uint32 SDL_GetTicks(void) {
  return clock_ms;
}
void (*text_seen)(const char *s, float x, float y, float w, float h, uint32_t color);
void (*icon_seen)(const char *name, float x, float y, float size, uint32_t color);
float gfx_layout_w = 400, gfx_layout_h = 800;
int form_touch(void) {
  return 1;
}
int a11y_on(void) {
  return on;
}
float gfx_touch_dp(void) {
  return 1;
}
float gfx_opacity_now(void) {
  return 1;
}
void gfx_xform_point(float *x, float *y) {
  (void)x, (void)y;
}
int gfx_mirrored(void) {
  return 0;
}
void gfx_mirror_span(float *x0, float *x1) {
  (void)x0, (void)x1;
}
int gfx_clip_get(float *x, float *y, float *w, float *h) {
  (void)x, (void)y, (void)w, (void)h;
  return 0;
}
int app_rtl(void) {
  return rtl;
}
int app_swipe_back_ok(void) {
  return 0;
}
void app_touch(void) {}
void app_back(void) {
  backs++;
}
void app_key(int k, int down, int repeat) {
  (void)k, (void)down, (void)repeat;
}
void app_pointer_button(int down, float x, float y) {
  const Hit *h = hit_at(x, y);
  if (!down && h && h->act)
    h->act(h->a, h->b);
}
int app_pointer_menu(float x, float y) {
  (void)x, (void)y;
  return 0;
}
void plat_haptic(int kind) {
  (void)kind;
}
void plat_announce(const char *s) {
  snprintf(said, sizeof said, "%s", s);
}
void plat_reader_changed(int how) {
  told = how;
}
int player_open(void) {
  return 0;
}
void player_reader_back(void) {}
void player_reader_seen(float x, float y) {
  (void)x, (void)y;
}
void player_touch(int t, float x, float y) {
  (void)t, (void)x, (void)y;
}
void player_touch_cancel(void) {}
const char *T(const char *s) {
  return s;
}

/* ---- a page ---- */
static void act(int a, int b) {
  (void)b;
  taps++;
  lastA = a;
}
static void held(int a, int b) {
  (void)b;
  taps += 100;
  lastA = a;
}
static void shut(int a, int b) {
  (void)a, (void)b;
}
static void word(const char *s, float x, float y, float w) {
  if (text_seen)
    text_seen(s, x, y, w, 20, 0xffffffffu);
}
static void sign(const char *n, float x, float y) {
  if (icon_seen)
    icon_seen(n, x, y, 24, 0xffffffffu);
}
static Scroller row;
static int sheet, note, clockN, wideRow = 10;
static void page(void) {
  char t[32];
  reader_begin();
  hit_begin();
  touch_begin_frame();
  /* a row of posters under its title, and a clock */
  word("Films", 16, 100, 60);
  snprintf(t, sizeof t, "12:%02d", clockN);
  word(t, 300, 100, 50);
  touch_region(0, 130, 400, 150, &row, NULL);
  for (int i = 0; i < wideRow; i++) {
    float x = 16 + i * 110 - row.off;
    if (x > 400 || x + 100 < 0)
      continue;
    char n[16];
    snprintf(n, sizeof n, "Film %d", i);
    hit_add_hold(x, 130, 100, 150, NULL, act, held, i, 0);
    reader_name(n);
  }
  scroller_limits(&row, 0, 16 + wideRow * 110 - 400);
  /* a button with a sign and a word, drawn before its target; one with only a sign; the bar at the bottom */
  sign("play", 20, 310);
  word("Play now", 50, 310, 80);
  hit_act(16, 300, 200, 44, act, 100, 0);
  sign("nav_set", 340, 310);
  hit_act(330, 300, 44, 44, act, 101, 0);
  word("under the bar", 16, 760, 90);
  /* chips drawn before their targets: of the second only the start is on the screen, the third is off it */
  for (int i = 0; i < 3; i++) {
    word(i == 0 ? "Chip one" : i == 1 ? "Chip two" : "Chip three", 296 + i * 110, 610, 60);
    if (280 + i * 110 < 400)
      hit_act(280 + i * 110, 600, fminf(100, 400 - 280 - i * 110), 44, act, 300 + i, 0);
  }
  hit_act(300, 650, 100, 40, act, 310, 0); /* (nothing of theirs) */
  reader_name("Below");
  if (note) { /* a message lies over the chips */
    reader_hush(1);
    word("Saved for later", 290, 612, 80);
    reader_hush(0);
  }
  hit_shield(0, 740, 400, 60);
  word("Home", 60, 760, 40);
  hit_act(0, 740, 200, 60, act, 102, 0);
  reader_chosen(1);
  word("Search", 260, 760, 50);
  hit_act(200, 740, 200, 60, act, 103, 0);
  reader_chosen(0);
  if (sheet) {
    hit_act(0, 0, 400, 800, shut, 0, 0);
    hit_shield(0, 400, 400, 400);
    word("Really?", 16, 420, 80);
    word("Yes", 40, 500, 30);
    hit_act(16, 490, 368, 44, act, 200, 0);
  }
  reader_end();
  clock_ms += 100;
}
static const ReadItem *find(const char *label) {
  static ReadItem all[MAXITEMS];
  int n = reader_items(all, MAXITEMS);
  for (int i = 0; i < n; i++)
    if (!strcmp(all[i].label, label))
      return &all[i];
  return NULL;
}
static int place(const char *label) {
  static ReadItem all[MAXITEMS];
  int n = reader_items(all, MAXITEMS);
  for (int i = 0; i < n; i++)
    if (!strcmp(all[i].label, label))
      return i;
  return -1;
}
static void frames(int n) {
  while (n--) {
    reader_tick();
    scroller_tick(&row, 0.1f);
    page();
  }
}

int main(void) {
  frames(6);
  CHECK(told == 3); /* a page that was not there */
  CHECK(find("Films") && !find("Films")->flags);
  CHECK(find("Film 0") && find("Film 0")->flags == (READ_BUTTON | READ_HOLD));
  CHECK(find("Play now") && find("Play now")->flags == READ_BUTTON); /* the word, not the sign's too */
  CHECK(find("Settings") != NULL); /* only a sign: what it stands for */
  CHECK(find("Home") && (find("Home")->flags & READ_ON));
  CHECK(find("Search") && !(find("Search")->flags & READ_ON));
  CHECK(!find("under the bar"));
  CHECK(place("Films") == 0 && place("12:00") == 1 && place("Film 0") == 2 && place("Film 1") == 3);
  CHECK(place("Play now") < place("Settings") && place("Settings") < place("Home"));
  /* the clock goes on: the same thing, other words; nothing to tell but that */
  unsigned id = find("12:00")->id;
  clockN = 1;
  told = 0;
  frames(6);
  CHECK(find("12:01") && find("12:01")->id == id && told == 1);
  /* cut by the side of the screen, with its words past it: it has its name all the same */
  CHECK(find("Chip one") && find("Chip two") && find("Chip two")->a == 301);
  CHECK(!find("Chip three") && find("Below"));
  note = 1;
  frames(2);
  CHECK(find("Chip one") && !find("Saved for later"));
  note = 0;
  /* a double tap, a finger held, Back */
  reader_do(READ_DO_TAP, find("Play now")->id, 0);
  frames(1);
  CHECK(taps == 1 && lastA == 100);
  reader_do(READ_DO_HOLD, find("Film 1")->id, 0);
  frames(1);
  CHECK(taps == 101 && lastA == 1);
  reader_do(READ_DO_TAP, 99999, 0); /* (gone meanwhile) */
  reader_do(READ_DO_BACK, 0, 0);
  frames(1);
  CHECK(taps == 101 && backs == 1);
  /* the card at the edge: the row goes on, the card keeps its number and the next ones are there */
  CHECK(find("Film 3") && !find("Film 5"));
  id = find("Film 3")->id;
  reader_do(READ_DO_SEEN, id, 0);
  frames(8);
  CHECK(row.off > 100 && find("Film 3") && find("Film 3")->id == id && find("Film 5"));
  float at = row.off;
  reader_do(READ_DO_SEEN, find("Play now")->id, 0); /* not in a list: nothing moves */
  frames(4);
  CHECK(row.off == at);
  reader_do(READ_DO_SCROLL, 0, 3);
  frames(8);
  CHECK(row.off == at || row.off < at);
  /* a sheet: only what is on it, and what closes it at the end */
  sheet = 1;
  frames(6);
  CHECK(!find("Films") && !find("Film 3") && !find("Home") && find("Really?") && find("Yes"));
  CHECK(place("Really?") == 0 && place("Yes") == 1 && place("Close") == 2);
  CHECK(find("Close")->y == 0 && find("Close")->h == 400);
  sheet = 0;
  /* right to left: a line starts at its right */
  rtl = 1;
  frames(6);
  CHECK(place("12:01") < place("Films"));
  rtl = 0;
  /* a message is said; with the reader off nothing is noted or told twice */
  reader_say("Saved");
  CHECK(!strcmp(said, "Saved"));
  on = 0;
  frames(2);
  CHECK(told == 0 && reader_items(items, 0) == 0 && nitems == 0 && !text_seen);
  told = 7;
  frames(2);
  CHECK(told == 7);
  printf(fails ? "%d failed\n" : "reader: all ok\n", fails);
  return fails != 0;
}
