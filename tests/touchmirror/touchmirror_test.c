/* tests/touchmirror: a phone page drawn mirrored (right to left) is touched where it is seen: its rectangles are the
   mirrored ones (core/hit.c), a row follows the finger the other way and a control reads from its right edge
   (core/touch.c); a swipe from the screen's side is Back only when it goes across. core/touch.c and core/hit.c are
   built as they are; what they ask of the drawing and the app is stubbed. */
#include "core/hit.h"
#include "core/touch.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                    \
    }                                             \
  } while (0)

/* ---- what the engine asks of the rest of the app ---- */
static int mirrored;
static const float AXIS = 200; /* a 400 dp wide page, mirrored about its middle */
static Uint32 clock_ms;
Uint32 SDL_GetTicks(void) {
  return clock_ms;
}
int form_touch(void) {
  return 1;
}
float gfx_touch_dp(void) {
  return 1;
}
void gfx_xform_point(float *x, float *y) {
  (void)x;
  (void)y;
}
int gfx_mirrored(void) {
  return mirrored;
}
void gfx_mirror_span(float *x0, float *x1) {
  if (mirrored) {
    float a = 2 * AXIS - *x1, b = 2 * AXIS - *x0;
    *x0 = a;
    *x1 = b;
  }
}
int gfx_clip_get(float *x, float *y, float *w, float *h) {
  (void)x;
  (void)y;
  (void)w;
  (void)h;
  return 0;
}
static int rtl, backOk, backs;
int app_rtl(void) {
  return rtl;
}
int app_swipe_back_ok(void) {
  return backOk;
}
void app_touch(void) {}
void app_back(void) {
  backs++;
}
void app_pointer_button(int down, float x, float y) {
  (void)down;
  (void)x;
  (void)y;
}
int app_pointer_menu(float x, float y) {
  (void)x;
  (void)y;
  return 0;
}
void plat_haptic(int kind) {
  (void)kind;
}
int player_open(void) {
  return 0;
}
void player_touch(int phase, float x, float y) {
  (void)phase;
  (void)x;
  (void)y;
}
void player_touch_cancel(void) {}
float gfx_layout_w = 400, gfx_layout_h = 800;

static int taps;
static void tapped(int a, int b) {
  (void)b;
  taps += a;
}
static float frac_seen = -1;
static void on_frac(float f) {
  frac_seen = f;
}

static int held;
static void holder(int a, int b) {
  (void)a;
  (void)b;
  held++;
}

int main(void) {
  /* a rectangle at 20..120 is at 280..380 when mirrored: a tap there acts, at 20..120 it does not */
  for (mirrored = 0; mirrored < 2; mirrored++) {
    hit_begin();
    hit_act(20, 50, 100, 100, tapped, 1, 0);
    float seen = mirrored ? 330 : 70, notSeen = mirrored ? 70 : 330;
    CHECK(hit_at(seen, 100) != NULL);
    CHECK(hit_at(notSeen, 100) == NULL);
    const Hit *h = hit_at(seen, 100);
    CHECK(h && h->mir == mirrored);
  }

  /* a row 0..400 wide: the finger moves 60 dp to the right; the content follows it (the offset falls) as it always
     did, and in a mirrored page it goes the other way round (the offset rises: the page is turned about) */
  for (mirrored = 0; mirrored < 2; mirrored++) {
    Scroller s;
    memset(&s, 0, sizeof s);
    s.off = 100;
    s.min = 0;
    s.max = 500;
    touch_begin_frame();
    hit_begin();
    touch_region(0, 50, 400, 100, &s, NULL);
    clock_ms += 1000;
    touch_down(100, 100);
    clock_ms += 10;
    touch_move(130, 100);
    clock_ms += 10;
    touch_move(160, 100);
    clock_ms += 10;
    touch_move(190, 100);
    float moved = s.off - 100;
    touch_cancel();
    printf("mirrored %d: the offset moved %.0f for a finger 90 dp to the right\n", mirrored, moved);
    /* (the first 8 dp of slop are not followed: the drag starts from where the finger is then) */
    CHECK(mirrored ? moved > 40 : moved < -40);
  }

  /* a control from 20 to 120: its fraction counts from the left edge, or from the right edge when mirrored */
  for (mirrored = 0; mirrored < 2; mirrored++) {
    touch_begin_frame();
    hit_begin();
    touch_track(20, 50, 100, 100, on_frac);
    /* 25 dp in from the control's first edge: its left one, its right one when mirrored */
    float x = mirrored ? 380 - 25 : 20 + 25;
    frac_seen = -1;
    touch_down(x, 100);
    CHECK(frac_seen > 0.2f && frac_seen < 0.3f);
    touch_up(x, 100);
  }
  /* a finger that lands on the screen's leading side (the right one, right to left): up or down scrolls the page as
     anywhere else, across goes Back and moves nothing, and a scroll that turns across afterwards is not Back */
  mirrored = 0;
  for (rtl = 0; rtl < 2; rtl++) {
    Scroller s;
    float x = rtl ? 395 : 5, in = rtl ? -1 : 1;
    backOk = 1;
    for (int way = 0; way < 3; way++) {
      memset(&s, 0, sizeof s);
      s.off = 100;
      s.max = 500;
      backs = 0;
      touch_begin_frame();
      hit_begin();
      touch_region(0, 0, 400, 800, NULL, &s);
      clock_ms += 1000;
      touch_down(x, 400);
      for (int i = 1; i <= 10; i++) {
        clock_ms += 10;
        if (way == 0)
          touch_move(x + in * i, 400 - i * 12);
        else if (way == 1)
          touch_move(x + in * i * 12, 400 - i);
        else
          touch_move(x + in * (i > 2 ? i * 20 : 0), 400 - (i > 2 ? 2 : i) * 12);
      }
      clock_ms += 10;
      touch_up(way == 0 ? x + in * 10 : x + in * (way == 1 ? 120 : 200), way == 0 ? 280 : way == 1 ? 390 : 376);
      if (way == 1)
        CHECK(s.off == 100 && s.vel == 0 && backs == 1);
      else
        CHECK(s.off > 105 && backs == 0);
      CHECK(!s.drag);
    }
  }
  rtl = backOk = 0;

  /* a scroller lent to a screen that reads the finger itself (the player's trays): it follows the finger, past an end
     less and less, flies on when let go so, stands when not; a finger that lands on it as it flies stops it */
  {
    Scroller s;
    memset(&s, 0, sizeof s);
    s.max = 1000;
    s.off = 300;
    touch_cancel();
    clock_ms += 1000;
    touch_drag_begin(&s, 500, 400);
    for (int i = 1; i <= 5; i++) {
      clock_ms += 10;
      touch_drag_move(500 - i * 20);
    }
    CHECK(s.off == 400 && s.drag);
    touch_drag_end(1);
    CHECK(!s.drag && s.vel > 1000);
    CHECK(scroller_catch(&s) && s.vel == 0 && !scroller_catch(&s));
    touch_drag_move(0); /* (let go: it moves nothing any more) */
    CHECK(s.off == 400);
    s.off = 0;
    touch_drag_begin(&s, 100, 400);
    clock_ms += 10;
    touch_drag_move(300);
    CHECK(s.off < -20 && s.off > -200);
    touch_drag_end(0);
    CHECK(s.vel == 0);
  }

  /* a long press tells the page where its rectangle is as the page drew it (before the mirror) */
  for (mirrored = 0; mirrored < 2; mirrored++) {
    hit_begin();
    touch_begin_frame();
    hit_add_hold(20, 50, 100, 100, NULL, tapped, holder, 0, 0);
    float x = mirrored ? 330 : 70, rx, ry, rw, rh;
    held = 0;
    clock_ms += 2000;
    touch_down(x, 100);
    clock_ms += 1000;
    touch_tick();
    CHECK(held == 1);
    touch_hold_rect(&rx, &ry, &rw, &rh);
    CHECK(rx == 20 && rw == 100);
    touch_up(x, 100);
  }
  /* a text field is marked as one (a desktop window's text cursor), and only the rectangle it was asked for */
  mirrored = 0;
  hit_begin();
  hit_act(0, 0, 100, 50, tapped, 0, 0);
  hit_act(0, 60, 100, 50, tapped, 1, 0);
  hit_text_last();
  CHECK(hit_at(10, 70) && hit_at(10, 70)->text == 1);
  CHECK(hit_at(10, 10) && hit_at(10, 10)->text == 0);
  hit_begin(); /* (a rectangle used again is not a field from the frame before) */
  hit_act(0, 0, 100, 50, tapped, 0, 0);
  hit_act(0, 60, 100, 50, tapped, 1, 0);
  CHECK(hit_at(10, 70) && hit_at(10, 70)->text == 0);
  /* the cutoff for touches queued before a leave: stale up to it, retired after the drain, a newer leave kept, and no
     stamp is stale once it is retired, even one more than half the 32-bit clock past it */
  CHECK(!touch_cutoff_stale(100) && touch_cutoff_get() == 0);
  touch_cutoff_set(1000);
  CHECK(touch_cutoff_stale(999) && touch_cutoff_stale(1001 - 2) && !touch_cutoff_stale(1002));
  unsigned seen = touch_cutoff_get();
  touch_cutoff_set(5000); /* a second leave while the first queue was read */
  touch_cutoff_retire(seen);
  CHECK(touch_cutoff_get() != 0 && touch_cutoff_stale(4000));
  seen = touch_cutoff_get();
  touch_cutoff_retire(seen);
  CHECK(touch_cutoff_get() == 0);
  CHECK(!touch_cutoff_stale(5000u + 0x90000000u) && !touch_cutoff_stale(4000));
  printf(fails ? "%d FAILED\n" : "touchmirror: all passed\n", fails);
  return fails != 0;
}
