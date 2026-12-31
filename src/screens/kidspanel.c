/* The parent's panel of a Kids profile (see kidspanel.h). */
#include "screens/kidspanel.h"
#include "screens/profiles.h"
#include "screens/confirmcard.h"
#include "core/app.h"
#include "core/form.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/kidslock.h"
#include "core/prof.h"
#include "core/touch.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum { R_SWITCH, R_AGE, R_LIVE, R_PIN, R_STOP, R_DONE, NROWS };
static const int AGES[] = { 0, 6, 7, 10, 12, 13, 14, 16 };
#define NAGES ((int)(sizeof AGES / sizeof *AGES))
#define IDLE_S 60
static struct {
  int open, idx, age, live, moved; /* moved: the limits are not the ones the pages were made with */
  double at, touched;
} K;
static Screen ov;

static void hide(void) {
  K.open = 0;
  if (app_overlay == &ov)
    app_overlay = NULL;
}
void kidspanel_end(int remade) {
  int moved = K.moved;
  hide();
  device_kids_parent_end();
  K.moved = 0;
  if (moved && !remade)
    kids_changed();
}
static void leave(void) {
  kidspanel_end(0);
}
static void not_saved(void) {
  toast(T("Could not save this. Try again"), 3000, NULL);
}
static void set(int age, int live) {
  int r = device_kids_set(age, live);
  if (r == 1) {
    K.age = age;
    K.live = live;
    K.moved = 1;
  } else
    not_saved();
}
static void age_step(int d) {
  int i = 0;
  while (i + 1 < NAGES && AGES[i + 1] <= K.age)
    i++;
  set(AGES[(i + NAGES + d) % NAGES], K.live);
}
static void on_stop(int yes, void *ud) {
  (void)ud;
  if (app_overlay == &confirmCard)
    app_overlay = NULL;
  if (!yes) {
    kidspanel_show();
    return;
  }
  int r = device_kids_stop();
  if (r != 1) {
    not_saved();
    kidspanel_show();
    return;
  }
  K.moved = 0;
  kids_changed();
  toast(T1("{s} is no longer a Kids profile", "s", prof_name()), 4000, NULL);
}
static void act(int i, int d) {
  if (i == R_AGE) {
    age_step(d);
    return;
  }
  if (i == R_LIVE) {
    set(K.age, !K.live);
    return;
  }
  if (i == R_SWITCH) {
    hide();
    profiles_open(PF_SWITCH);
  } else if (i == R_PIN) {
    hide();
    kids_change_pin();
  } else if (i == R_STOP) {
    hide();
    confirm_show(T1("Make {s} a regular profile?", "s", prof_name()),
                 T("Everything the account has will be shown in it, for all ages."), T("Confirm"), T("Cancel"), on_stop,
                 NULL);
  } else
    leave();
}
static int key(int k) {
  if (!K.open)
    return 1;
  K.touched = app_now();
  if (k == K_BACK)
    leave();
  else if (k == K_UP && K.idx > 0)
    K.idx--;
  else if (k == K_DOWN && K.idx < NROWS - 1)
    K.idx++;
  else if (k == K_OK)
    act(K.idx, 1);
  else if ((k == K_LEFT || k == K_RIGHT) && (K.idx == R_AGE || K.idx == R_LIVE))
    act(K.idx, k == K_LEFT ? -1 : 1);
  return 1;
}
static void tick(float dt) {
  (void)dt;
  if (K.open && (app_now() - K.touched > IDLE_S || !device_kids_parent()))
    leave();
}
static void h_foc(int i, int b) {
  (void)b;
  K.idx = i;
}
static void h_act(int i, int b) {
  (void)b;
  if (!K.open)
    return;
  K.touched = app_now();
  K.idx = i;
  act(i, 1);
}
static void draw(void) {
  if (!K.open)
    return;
  int ph = form_touch(), rtl = app_rtl();
  float op = (float)(app_now() - K.at) / 0.2f, W = ph ? SB_W - 32 : 980, RH = ph ? 56 : 92, G = ph ? 8 : 12;
  if (W > 980)
    W = 980;
  float st = 0, sb = 0, sl = 0, sr = 0;
  if (ph) {
    form_safe(&st, &sb, &sl, &sr);
    W = fminf(W, SB_W - 2 * fmaxf(sl, sr) - 16);
  }
  int low =
      ph && SB_H - st - sb < 110 + NROWS * (RH + G); /* a phone on its side: smaller rows, the names on one line */
  if (low) {
    G = 4;
    RH = clampf((SB_H - st - sb - 48) / NROWS - G, 30, 48);
  }
  float H = NROWS * (RH + G), x = SB_W / 2 - W / 2, y = SB_H / 2 - H / 2 + (ph ? 24 : 50), pad = ph ? 18 : 36;
  if (low)
    y = st + (SB_H - st - sb - H - 40) / 2 + 40;
  int px = ph ? 17 : 32;
  gfx_opacity_push(op > 1 ? 1 : op);
  gfx_rect(0, 0, SB_W, SB_H, PAGE | 0xff000000u);
  hit_shield(0, 0, SB_W, SB_H);
  if (low) {
    char head[160];
    snprintf(head, sizeof head, "%s%s%s", prof_name(), *prof_name() ? " \xc2\xb7 " : "", T("Kids profile"));
    text_draw(head, SB_W / 2, y - 34, 19, 700, WHITE_A(255), -0.2f, W, ALIGN_CENTER);
  } else {
    text_draw(prof_name(), SB_W / 2, y - (ph ? 92 : 168), ph ? 26 : 52, 700, WHITE_A(255), -0.4f, W, ALIGN_CENTER);
    text_draw(T("Kids profile"), SB_W / 2, y - (ph ? 54 : 92), ph ? 15 : 28, 500, WHITE_A(180), 0, W, ALIGN_CENTER);
  }
  char age[8];
  snprintf(age, sizeof age, "%d+", K.age);
  const char *lb[NROWS] = { T("Switch profile"),
                            T("Kids maximum age"),
                            T("Allow unrated Live TV in Kids"),
                            T("Change the parent PIN"),
                            T("No longer a Kids profile"),
                            T("Done") },
             *val[NROWS] = { NULL, age, T(K.live ? "On" : "Off"), NULL, NULL, NULL };
  for (int i = 0; i < NROWS; i++, y += RH + G) {
    int foc = ph ? touch_pressed(h_foc, h_act, i, 0) : i == K.idx;
    uint32_t ink = foc ? RGB(10, 10, 16) : WHITE_A(235);
    float vw = val[i] ? text_width(val[i], px, 600, 0) : 0, ty = y + RH / 2 - text_line_height(px) / 2.0f;
    gfx_rrect(x, y, W, RH, ph ? 14 : 22, foc ? WHITE_A(240) : WHITE_A(22));
    text_draw(lb[i], rtl ? x + W - pad : x + pad, ty, px, 600, ink, 0, W - 3 * pad - vw,
              rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    if (val[i])
      text_draw(val[i], rtl ? x + pad : x + W - pad, ty, px, 600, ink, 0, 0, rtl ? ALIGN_LEFT : ALIGN_RIGHT);
    hit_add(x, y, W, RH, h_foc, h_act, i, 0);
  }
  gfx_opacity_pop();
}
static Screen ov = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL };
void kidspanel_show(void) {
  if (!device_kids_parent())
    return;
  if (!K.open)
    K.at = app_now();
  K.open = 1;
  K.idx = 0;
  K.touched = app_now();
  K.age = device_kids_limit();
  K.live = device_kids_live();
  app_overlay = &ov;
}
