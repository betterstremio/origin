/* "Who's watching?" (see profiles.h). At launch it covers a Home already built for the last profile, so choosing
   that one again costs one press and nothing else; another profile comes back from this device's kept copy. */
#include "core/kidsgate.h"
#include "core/kidslock.h"
#include "core/stprof.h"
#include "screens/btrailer.h"
#include "screens/kidspanel.h"
#include "screens/phone.h"
#include <stdlib.h>

#include "core/tmdb.h"
#include "core/form.h"
#include "core/touch.h"
#include <SDL2/SDL.h>
#include "screens/profiles.h"
#include "screens/login.h"
#include "screens/board.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/nuvio.h"
#include "core/prof.h"
#include "core/sync.h"
#include "core/stremio.h"
#include "core/store.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include "ui/osk.h"
#include "ui/textcase.h"
#include <strings.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "platform/plat.h"

#define MAXP 8
/* a profile's name as typed here: letters, whatever the alphabet (never more than NvProfile holds) */
#define NAME_LETTERS 20
static struct {
  int open, was, mode, idx, pinMode, addMode, pad, busy;
  int direct, setPin, rename; /* opened straight on the add form, or on the pad that chooses the PIN (Settings) */
  char addName[sizeof((NvProfile *)0)->name];
  Osk osk;
  double at, outAt;
  char pin[12], pinFirst[12], err[96]; /* pinFirst: the PIN being chosen, typed once and waiting to be typed again */
  void (*onPin)(int); /* the pad only proves the PIN (to remove a profile, say): this runs with the profile's index */
  /* what the pad does with a complete PIN, when it is not the profile's own to prove: done(ok, why) says how it went (a
     failure keeps the pad open for another try). NULL: the profile's PIN is checked (prof_verify_pin) */
  void (*submit)(int index, const char *pin, NvDoneCb done, void *ud);
  int kids; /* the pad asks for a Kids profile's parent PIN */
  NvProfile pinFor;
  float foc[MAXP];
  void (*back)(void); /* opened by the profile panel: Back out of the pad or the form returns there */
  double shakeAt; /* a wrong PIN: the message shakes */
} P;
static Screen overlay;
static void open_now(int mode);
static void kids_pad(int choose);
extern void app_go_tab(Scr s);

int profiles_is_open(void) {
  return P.open;
}
static void close_now(void) {
  if (!P.open)
    return;
  P.open = 0;
  P.outAt = app_now();
  if (app_overlay == &overlay)
    app_overlay = NULL;
}
static void leave_for(int index) {
  int mode = P.mode;
  close_now();
  if (mode == PF_SIGNIN) {
    login_profile_go(index);
    return;
  }
  if (kids_active() && !device_kids_parent())
    return;
  if (index == prof_current()) {
    kidspanel_end(0);
    return; /* the one already behind */
  }
  if (kids_active() && device_kids_let_go() != 1) {
    kidspanel_end(0);
    toast(T("Could not save this. Try again"), 3000, NULL);
    return;
  }
  if (!prof_kept(index)) {
    static char arg[32];
    snprintf(arg, sizeof arg, "load:%d", index);
    board_invalidate_all();
    app_go(SCR_LOGIN, arg, 1);
    return;
  } /* first time on this device: the loading screen while it comes down */
  prof_select(index);
  kidspanel_end(1);
  device_kids_sync(); /* (a Kids profile: held from now on) */
  board_invalidate_all();
  topNav.idx = NAV_HOME;
  int home = SCR == SCR_HOME;
  app_go_tab(SCR_HOME); /* (Back does not go to the pages the last profile had open) */
  if (home)
    board_rebuild();
  sync_after_switch();
}
static void on_pin(int ok, const char *err, void *ud) {
  (void)ud;
  P.busy = 0;
  if (!P.open || !P.pinMode)
    return;
  if (ok) {
    void (*f)(int) = P.onPin;
    int idx = P.pinFor.index;
    if (f) {
      close_now();
      f(idx);
      return;
    }
    leave_for(idx);
    return;
  }
  P.pin[0] = P.pinFirst[0] = 0;
  snprintf(P.err, sizeof P.err, "%s", T(err ? err : "Wrong PIN"));
  P.shakeAt = app_now();
}
static int can_add(void) {
  return prof_can_add() && !kids_active();
}
static void back_out(void) {
  void (*b)(void) = P.back;
  P.back = NULL;
  close_now();
  if (b)
    b();
} /* Back out of the pad or the form opened by the panel: the panel again */
static int tile_count(void) {
  int n = prof_count();
  if (n > MAXP)
    n = MAXP;
  return n + can_add();
}
static void on_added(int ok, const char *err, void *ud) {
  (void)ud;
  P.busy = 0;
  if (!P.open || !P.addMode)
    return;
  if (!ok) {
    snprintf(P.err, sizeof P.err, "%s", T(err ? err : "Couldn\xe2\x80\x99t add the profile"));
    return;
  }
  P.addMode = 0;
  P.err[0] = 0;
  osk_close(&P.osk);
  NvProfile p;
  for (int i = 0; i < prof_count() && i < MAXP; i++)
    if (prof_get(i, &p) && !strcasecmp(p.name, P.addName))
      P.idx = i;
}
static void add_open(void) {
  P.addMode = 1;
  P.addName[0] = 0;
  P.err[0] = 0;
  if (osk_system()) {
    osk_system_open(P.addName, KB_NAME);
    return;
  }
  osk_open(&P.osk);
  P.osk.shift = 1;
}
static void add_submit(void) {
  size_t n = strlen(P.addName);
  while (n && P.addName[n - 1] == ' ')
    P.addName[--n] = 0;
  if (!n) {
    snprintf(P.err, sizeof P.err, "%s", T("Enter a name"));
    return;
  }
  if (P.rename) { /* the profile in use gets this name */
    if (!prof_rename(prof_current(), P.addName)) {
      snprintf(P.err, sizeof P.err, "%s", T("Another profile has that name"));
      return;
    }
    close_now();
    return;
  }
  P.busy = 1;
  prof_add(P.addName, on_added, NULL);
}
static void choose(int i) {
  if (i >= prof_count()) {
    add_open();
    return;
  }
  NvProfile p;
  if (!prof_get(i, &p))
    return;
  if (!p.pin) {
    leave_for(p.index);
    return;
  }
  P.pinFor = p;
  P.pinMode = 1;
  P.pad = 0;
  P.pin[0] = 0;
  P.err[0] = 0;
}
static void pad_press(int k) {
  if (P.busy)
    return;
  size_t n = strlen(P.pin);
  P.err[0] = 0;
  if (k == 9) {
    if (n)
      P.pin[n - 1] = 0;
    return;
  }
  if (k == 11) {
    if (P.setPin) { /* choosing the PIN of the profile in use: this device keeps it */
      if (n < 4) {
        snprintf(P.err, sizeof P.err, "%s", T("Use 4 to 8 digits"));
        P.shakeAt = app_now();
        return;
      }
      if (!P.pinFirst[0]) { /* the first time: the same PIN once more before it is kept (a wrong digit would lock it) */
        snprintf(P.pinFirst, sizeof P.pinFirst, "%s", P.pin);
        P.pin[0] = 0;
        return;
      }
      if (strcmp(P.pin, P.pinFirst)) {
        P.pin[0] = P.pinFirst[0] = 0;
        snprintf(P.err, sizeof P.err, "%s", T("The PINs don\xe2\x80\x99t match"));
        P.shakeAt = app_now();
        return;
      }
      if (P.submit) {
        P.busy = 1;
        P.submit(P.pinFor.index, P.pin, on_pin, NULL);
        return;
      }
      prof_pin_set(P.pinFor.index, P.pin);
      close_now();
      return;
    }
    if (n) {
      P.busy = 1;
      if (P.submit)
        P.submit(P.pinFor.index, P.pin, on_pin, NULL);
      else
        prof_verify_pin(P.pinFor.index, P.pin, on_pin, NULL);
    }
    return;
  }
  if (n < 8) {
    P.pin[n] = k == 10 ? '0' : (char)('1' + k);
    P.pin[n + 1] = 0;
  }
}
static int current_locked(void) {
  NvProfile p;
  for (int i = 0; i < prof_count(); i++)
    if (prof_get(i, &p) && p.index == prof_current())
      return p.pin;
  return 0;
}
int profiles_back_leaves(void) {
  return P.open && app_splash_done && !P.addMode && !P.pinMode && P.mode == PF_START && current_locked();
}
static int key(int k) {
  if (!P.open || (P.mode == PF_START && !app_splash_done))
    return 1;
  if (P.addMode) {
    if (P.busy)
      return 1;
    if (k == K_BACK && (!P.addName[0] || osk_system() || !P.osk.open)) { /* (no keys drawn: Escape cancels) */
      P.addMode = 0;
      P.err[0] = 0;
      osk_close(&P.osk);
      if (osk_system())
        nkb_close();
      if (P.direct)
        close_now();
      return 1;
    }
    if (osk_system()) {
      if (k == K_OK && nkb_on() && !SDL_IsTextInputActive() && (!P.addName[0] || P.err[0]))
        osk_system_open(P.addName, KB_NAME); /* OK reopens the field after a validation or server error. */
      else if (k == K_OK) {
        if (nkb_on())
          nkb_close();
        P.err[0] = 0;
        add_submit();
      }
      return 1;
    } /* a phone's or a TV's system keyboard: Enter (Done) adds it */
#if SB_WINDOWED
    if (k == K_OK && plat_text_input() && !app_ptr_pressing()) {
      P.err[0] = 0;
      add_submit();
      return 1;
    } /* a keyboard's Enter: done (a click types the key under it) */
#endif
    P.err[0] = 0;
    char was[sizeof P.addName];
    memcpy(was, P.addName, sizeof was);
    int r = osk_key(&P.osk, k, P.addName, sizeof P.addName);
    if (text_utf8_count(P.addName) > NAME_LETTERS && strlen(P.addName) > strlen(was))
      memcpy(P.addName, was, sizeof was);
    if (r == 2)
      add_submit();
    return 1;
  }
  if (P.pinMode) {
    if (k == K_BACK) {
      P.pinMode = 0;
      P.err[0] = 0;
      if (P.back)
        back_out();
      else if (P.setPin || P.onPin)
        close_now();
      return 1;
    }
    k = app_mirror_key(k); /* (the pad is not mirrored: Left is Left again in a language from right to left) */
    int c = P.pad % 3, r = P.pad / 3;
    if (k == K_LEFT && c > 0)
      P.pad--;
    else if (k == K_RIGHT && c < 2)
      P.pad++;
    else if (k == K_UP && r > 0)
      P.pad -= 3;
    else if (k == K_DOWN && r < 3)
      P.pad += 3;
    else if (k == K_OK)
      pad_press(P.pad);
    return 1;
  }
  int n = tile_count();
  if (k == K_LEFT && P.idx > 0)
    P.idx--;
  else if (k == K_RIGHT && P.idx < n - 1)
    P.idx++;
  else if (k == K_OK)
    choose(P.idx);
  else if (k == K_BACK) {
    if (P.mode == PF_SIGNIN) {
      close_now();
      login_back_to_form();
    } else if (P.mode == PF_START && current_locked()) {
#if !SB_MAC_UI && !SB_WINDOWED && !SB_NO_SELF_QUIT
      app_quit(); /* (tvOS: the remote's Menu goes to the system first, remote_tvos.m; a keyboard's Escape: nothing) */
#endif
    } else
      close_now();
  }
  return 1;
}
/* the parent chose "Switch profile" or a new PIN, and went away: a minute with nothing moved or typed closes the page,
   and with it the parent's turn (as the panel does) */
static void parent_away(void) {
  static unsigned was;
  static double moved;
  unsigned now = 1;
  for (const char *t = P.addMode ? P.addName : P.pin; *t; t++)
    now = now * 31 + (unsigned char)*t;
  now = now * 31 + (unsigned)(P.idx * 64 + P.pad * 4 + P.pinMode * 2 + P.addMode);
  if (now != was || P.busy || !P.open || !device_kids_parent()) {
    was = now;
    moved = app_now();
  } else if (app_now() - moved > 60) {
    osk_close(&P.osk);
    if (P.addMode && osk_system())
      nkb_close();
    close_now();
  }
}
static void tick(float dt) {
  osk_tick(&P.osk, dt);
  float a = dt * 14 > 1 ? 1 : dt * 14;
  for (int i = 0; i < MAXP; i++)
    P.foc[i] += ((i == P.idx && !P.pinMode ? 1.0f : 0.0f) - P.foc[i]) * a;
  parent_away();
}
static void h_foc(int i, int b) {
  (void)b;
  if (!P.pinMode)
    P.idx = i;
  else
    P.pad = i;
}
static void h_back(int a, int b) {
  (void)a;
  (void)b;
  if (P.open)
    key(K_BACK);
}
static void h_field(int a, int b) { /* the keyboard back, when the system put it away */
  (void)a;
  (void)b;
  if (P.open && !P.busy)
    osk_system_open(P.addName, KB_NAME);
}
static void h_save(int a, int b) {
  (void)a;
  (void)b;
  if (P.open && !P.busy) {
    P.err[0] = 0;
    nkb_close(); /* (the form may be gone after this; a tap on the field brings the keyboard back) */
    add_submit();
  }
}
static void h_act(int i, int b) {
  (void)b;
  if (!P.open)
    return;
  if (P.pinMode)
    pad_press(i);
  else {
    P.idx = i;
    choose(i);
  }
}
/* the profile's picture in its circle (as Nuvio: the whole picture, cropped round); 0 while it loads or when there is
 * none */
int profile_avatar_draw(const char *av, float x, float y, float D) {
  return profile_avatar_draw_r(av, x, y, D, D / 2);
}
int profile_avatar_draw_r(const char *av, float x, float y, float D, float r) {
  GLuint t = av && *av ? img_get_shaped(av, (int)D, (int)D, r, 1) : 0;
  if (t)
    gfx_image(t, x, y, D, D, 0, WHITE_A(255), 0, 0, 1, 1);
  return t != 0;
} /* (rounded square: the bar and the profile panel, as Netflix's) */
static int tag_of(const NvProfile *p) { /* under its name: 1 a PIN, 2 a Kids profile */
  return device_kids_marked(p->index) ? 2 : p->pin != 0;
}
#define PH_NAME_W(D) ((D) * 1.2f) /* a phone: a name stays clear of the next one's */
static void disc(float x, float y, float D, unsigned color, const char *name, const char *av, float foc, int lock) {
  float s = 1 + 0.12f * foc, cx = x + D / 2, cy = y + D / 2, r = D * 0.14f; /* rounded as the bar's and the menu's */
  gfx_scale_push(s, s, cx, cy);
  gfx_opacity_push(0.62f + 0.38f * foc); /* the others a step back */
  gfx_rrect(x, y, D, D, r, RGB((color >> 16) & 255, (color >> 8) & 255, color & 255));
  if (!profile_avatar_draw_r(av, x, y, D, r)) { /* no picture (yet): its colour and the initial */
    char ini[8] = { 0 };
    {
      const unsigned char *u = (const unsigned char *)name;
      int len = !*u ? 0 : (*u & 0x80) ? ((*u & 0xe0) == 0xc0 ? 2 : (*u & 0xf0) == 0xe0 ? 3 : 4) : 1;
      memcpy(ini, name, (size_t)len);
    }
    if (ini[0] >= 'a' && ini[0] <= 'z')
      ini[0] -= 32;
    float px = D * 0.46f;
    text_draw(ini, cx, cy - text_line_height(px) / 2, px, 600, WHITE_A(255), 0, 0, ALIGN_CENTER);
  }
  gfx_opacity_pop();
  gfx_scale_pop();
  int ph = form_touch();
  float ny = y + D + (ph ? 10 : 34);
  int npx = ph ? 15 : 32;
  text_draw(name, cx, ny + 8 * foc, npx, foc > 0.5f ? 600 : 500, WHITE_A(foc > 0.5f ? 255 : 160), 0,
            ph ? PH_NAME_W(D) : D + 40, ALIGN_CENTER);
  if (lock)
    text_draw(T(lock == 2 ? "Kids" : "PIN"), cx, ny + text_line_height(npx) + 4, ph ? 11 : 22, 600, WHITE_A(150), 1, 0,
              ALIGN_CENTER);
}
/* the size, from px down to min, at which s fits in w */
static int fit_px(const char *s, int px, int min, int weight, float tracking, float w) {
  while (px > min && text_width(s, px, weight, tracking) > w)
    px--;
  return px;
}
static void add_tile(float x, float y, float D, float foc) {
  float s = 1 + 0.12f * foc, cx = x + D / 2, cy = y + D / 2, r = D * 0.14f, l = D * 0.34f, t = D * 0.035f;
  gfx_scale_push(s, s, cx, cy);
  gfx_ring(x, y, D, D, r, 2, WHITE_A((int)(110 + 120 * foc)));
  gfx_rrect(cx - l / 2, cy - t / 2, l, t, t / 2, WHITE_A((int)(170 + 85 * foc)));
  gfx_rrect(cx - t / 2, cy - l / 2, t, l, t / 2, WHITE_A((int)(170 + 85 * foc))); /* a drawn plus, not a glyph */
  gfx_scale_pop();
  const char *add = T("Add profile");
  int ph = form_touch(), wt = foc > 0.5f ? 600 : 500;
  float w = ph ? PH_NAME_W(D) : D + 40;
  text_draw(add, cx, y + D + (ph ? 10 : 34) + 8 * foc, fit_px(add, ph ? 15 : 32, ph ? 11 : 22, wt, 0, w), wt,
            WHITE_A(foc > 0.5f ? 255 : 160), 0, w, ALIGN_CENTER);
}
static void draw(void) {
  if (!P.was)
    return;
  double t = app_now();
  float op;
  if (P.open) {
    op = (float)(t - P.at) / 0.2f;
    if (op > 1)
      op = 1;
  } else {
    op = 1 - (float)(t - P.outAt) / 0.18f;
    if (op <= 0)
      return;
  }
  int first = P.mode == PF_START && P.open; /* (at launch it does not fade in over the last profile's Home) */
  if (first)
    login_backdrop_draw();
  gfx_opacity_push(op);
  if (!first)
    login_backdrop_draw(); /* a page of its own: nobody's rows and titles show behind the question */
  if (P.open)
    hit_shield(0, 0, SB_W, SB_H);
  if (P.open && form_touch() && (P.pinMode || P.addMode || P.mode != PF_START))
    phone_back_arrow(h_back); /* (at the start a profile is chosen: the last one is as near as Back) */
  if (P.addMode) {
    int ph = form_touch();
    float bar = phone_top_inset() + PH_TOPBAR / 2; /* (a phone: the title in the bar beside the way back) */
    float kw = ph ? fminf(SB_W - 32, 440) : 10 * 76 + 9 * 8, fx = SB_W / 2 - kw / 2,
          fy = ph ? bar + PH_TOPBAR / 2 + 12 : 270, fh = ph ? 52 : 92;
    char shown[sizeof P.addName + 1];
    snprintf(shown, sizeof shown, "%s|", P.addName);
    text_draw(P.rename ? T("Rename profile") : T("Add profile"), SB_W / 2, ph ? bar - text_line_height(22) / 2.0f : 130,
              ph ? 22 : 60, 700, WHITE_A(255), -0.5f, ph ? SB_W - 128 : 0, ALIGN_CENTER);
    gfx_rrect(fx, fy, kw, fh, ph ? 12 : 20, WHITE_A(26));
    int npx = fit_px(shown, ph ? 18 : 38, ph ? 12 : 24, 600, 0, kw - 40);
    text_draw(shown, SB_W / 2, fy + fh / 2 - text_line_height(npx) / 2, npx, 600, WHITE_A(240), 0, kw - 40,
              ALIGN_CENTER);
    if (P.busy || P.err[0])
      text_draw(P.busy ? T("Adding\xe2\x80\xa6") : P.err, SB_W / 2, fy + fh + 14, ph ? 14 : 26, 500,
                P.busy ? WHITE_A(190) : RGB(0xff, 0x9a, 0x9a), 0, SB_W - 32, ALIGN_CENTER);
    if (!ph)
      osk_draw(&P.osk, fx, fy + fh + 66, kw);
    else if (P.open) {
      hit_act(fx, fy, kw, fh, h_field, 0, 0);
      phone_button(T(P.rename ? "Save" : "Add"), NULL, fx, fy + fh + 44, kw, 48, 1, h_save, 0, 0);
    }
  } else if (!P.pinMode && form_touch()) { /* a phone: three a row, smaller where they would not fit (large text) */
    int n = tile_count(), cols = 3;
    float D = 92, G = 28, W = SB_W - 32, top = phone_top_inset() + 72; /* (the title's place over them) */
    if (3 * D + 2 * G > W) {
      G = 16;
      D = (W - 2 * G) / 3;
    }
    float RH = D + 54;
    while (top + (n + cols - 1) / cols * RH > SB_H && (cols + 1) * (D + G) - G <= W)
      cols++; /* (a phone on its side: more in a row, so that every row is on the page) */
    int rows = (n + cols - 1) / cols;
    float y0 = fmaxf(SB_H / 2 - rows * RH / 2, top);
    const char *who = T("Who\xe2\x80\x99s watching?");
    text_draw(who, SB_W / 2, y0 - 64, fit_px(who, 26, 16, 800, -0.4f, W), 800, WHITE_A(255), -0.4f, W, ALIGN_CENTER);
    for (int i = 0; i < n; i++) {
      NvProfile p;
      int real = prof_get(i, &p);
      int r = i / cols, inRow = r == rows - 1 ? n - r * cols : cols, c = app_rtl() ? inRow - 1 - i % cols : i % cols;
      float rw = inRow * D + (inRow - 1) * G;
      float px = SB_W / 2 - rw / 2 + c * (D + G), py = y0 + r * RH;
      if (real)
        disc(px, py, D, p.color, p.name, p.avatar, 0, tag_of(&p));
      else
        add_tile(px, py, D, 0);
      if (P.open)
        hit_act(px, py, D, D + 30, h_act, i, 0);
    }
  } else if (!P.pinMode) {
    int n = tile_count();
    float D = n <= 5 ? 190 : 140, G = n <= 5 ? 64 : 40, W = n * D + (n - 1) * G, x = SB_W / 2 - W / 2,
          y = SB_H / 2 - D / 2 - 30;
    text_draw(T("Who\xe2\x80\x99s watching?"), SB_W / 2, y - 150, 56, 600, WHITE_A(255), -0.4f, 0, ALIGN_CENTER);
    for (int i = 0; i < n; i++) {
      NvProfile p;
      int real = prof_get(i, &p);
      float px = app_rtl() ? x + W - D - i * (D + G) : x + i * (D + G);
      if (real)
        disc(px, y, D, p.color, p.name, p.avatar, P.foc[i], tag_of(&p));
      else
        add_tile(px, y, D, P.foc[i]);
      if (P.open)
        hit_add(px, y, D, D, h_foc, h_act, i, 0);
    }
  } else {
    static const char *const L[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "<", "0", "OK" };
    int ph = form_touch();
    float K = 1, mid = SB_H / 2;
    if (ph) { /* a phone: the same pad, smaller, and no highlight (a finger presses the key itself) */
      float st, sb, sl, sr;
      form_safe(&st, &sb, &sl, &sr);
      K = (SB_H - st - sb - 24) / 680;
      if (K < 0.6f) /* a low window: smaller still, so that all of it is there, between the bars */
        mid = (st + SB_H - sb) / 2;
      else
        K = 0.6f;
    }
    float KW = 130 * K, KH = 92 * K, G = 14 * K, pw = 3 * KW + 2 * G, x0 = SB_W / 2 - pw / 2, y0 = mid - 110 * K;
    text_draw(P.setPin ? T(P.pinFirst[0] ? "Enter it again" : "Choose a PIN") : T("Enter PIN"), SB_W / 2, y0 - 240 * K, (int)(52 * K), 700, WHITE_A(255),
              -0.5f, 0, ALIGN_CENTER);
    text_draw(P.pinFor.name, SB_W / 2, y0 - 240 * K + text_line_height((int)(52 * K)) + 4, (int)(30 * K), 500,
              WHITE_A(190), 0, 800, ALIGN_CENTER);
    size_t n = strlen(P.pin);
    float DS = 26 * K, DG = 22 * K, dw = n ? n * DS + (n - 1) * DG : 0;
    for (size_t i = 0; i < n; i++)
      gfx_rrect(SB_W / 2 - dw / 2 + i * (DS + DG), y0 - 66 * K, DS, DS, DS / 2, WHITE_A(P.busy ? 110 : 240));
    if (P.err[0] || (P.busy && n)) {
      float t = (float)(app_now() - P.shakeAt), sx = t < 0.3f ? 14 * sinf(t * 63) * (1 - t / 0.3f) : 0;
      text_draw(P.err[0] ? P.err : T("Checking…"), SB_W / 2 + sx,
                y0 - (n ? 34 : 66) * K, /* (under the dots while there are some) */
                (int)(26 * K), 500, P.err[0] ? RGB(0xff, 0x9a, 0x9a) : WHITE_A(170), 0, SB_W - 32, ALIGN_CENTER);
    } /* a wrong PIN shakes once (3 swings, 0.3 s); while it is checked, the dots dim and say so */
    for (int i = 0; i < 12; i++) {
      float x = x0 + (i % 3) * (KW + G), y = y0 + (i / 3) * (KH + G);
      int foc = ph ? touch_pressed(h_foc, h_act, i, 0) : i == P.pad;
      gfx_rrect(x, y, KW, KH, 20 * K, foc ? WHITE_A(240) : WHITE_A(26));
      text_draw(L[i], x + KW / 2, y + KH / 2 - text_line_height((int)(36 * K)) / 2, (int)(36 * K), 700,
                foc ? RGB(10, 10, 16) : WHITE_A(235), 0, 0, ALIGN_CENTER);
      if (P.open)
        hit_add(x, y, KW, KH, h_foc, h_act, i, 0);
    }
  }
  gfx_opacity_pop();
}
int profiles_pin_up(void) {
  return P.open && P.pinMode;
}
/* the pad, from a keyboard or a remote's number keys: digits, and Backspace takes one off. The highlight goes to OK,
   which is what comes next */
static void pin_text(const char *u) {
  for (; *u; u++) {
    if (*u == '\b')
      pad_press(9);
    else if (*u >= '0' && *u <= '9')
      pad_press(*u == '0' ? 10 : *u - '1');
    else
      continue;
    P.pad = 11;
  }
}
/* a keyboard types the new profile's name (Backspace comes as "\b"), or a PIN */
static void text_in(const char *u) {
  if (!P.open || !u)
    return;
  if (P.pinMode && (P.pin[0] || strcmp(u, "\b"))) {
    pin_text(u);
    return;
  }
  if (!strcmp(u, "\b") && (!P.addMode || (!P.addName[0] && !form_touch()))) {
    key(K_BACK);
    return;
  } /* Backspace with nothing to delete: Back */
  if (!P.addMode || P.busy)
    return;
  size_t n = strlen(P.addName);
  if (!strcmp(u, "\b")) {
    if (n) {
      n--;
      while (n && (P.addName[n] & 0xc0) == 0x80)
        n--;
      P.addName[n] = 0;
    }
    P.err[0] = 0;
    return;
  }
  if (!text_utf8_add(P.addName, sizeof P.addName, NAME_LETTERS, u))
    return;
  P.osk.shift = 0;
  P.err[0] = 0;
}
static Screen overlay = { NULL, NULL, key, tick, draw, NULL, NULL, text_in };
void profiles_at_start(void) {
  device_kids_sync();
  if (kids_active()) /* (it comes back as it was left; another profile takes the parent's PIN) */
    return;
  if (!sb_signed_in())
    return;
  if ((prof_count() > 1 && strcmp(store_get("askProfile", "true"), "false")) || current_locked())
    profiles_open(PF_START);
}
void profiles_open(int mode) {
  if (kids_active() && !device_kids_parent()) {
    if (!P.open)
      kids_pad(0);
    return;
  }
  open_now(mode);
}
static void open_now(int mode) {
  fprintf(stderr, "[profiles] open, mode %d\n", mode);
  P.open = 1;
  P.was = 1;
  P.back = NULL;
  P.direct = P.setPin = P.rename = 0;
  P.onPin = NULL;
  P.submit = NULL;
  P.kids = 0;
  P.pinFirst[0] = 0;
  P.mode = mode;
  P.pinMode = 0;
  P.addMode = 0;
  P.osk.open = 0;
  P.osk.a.v = 0;
  P.busy = 0;
  P.err[0] = 0;
  P.idx = 0;
  P.at = app_now();
  NvProfile p;
  for (int i = 0; i < prof_count() && i < MAXP; i++)
    if (prof_get(i, &p) && p.index == prof_current())
      P.idx = i;
  app_overlay = &overlay;
}
/* ---- the profile panel's way in (screens/profpanel.c) ---- */
void profiles_switch(int i) {
  NvProfile p;
  if (prof_get(i, &p))
    leave_for(p.index);
}
void profiles_open_pin(int i, void (*back)(void)) {
  NvProfile p;
  if (!prof_get(i, &p))
    return;
  profiles_open(PF_SWITCH);
  P.back = back;
  P.idx = i;
  P.pinFor = p;
  P.pinMode = 1;
  P.pad = 0;
  P.pin[0] = 0;
  P.err[0] = 0;
}
/* Settings, for a Stremio account: the add form straight away, or the pad that chooses the PIN of the profile in use */
void profiles_open_add(void) {
  if (kids_active())
    return;
  profiles_open(PF_SWITCH);
  P.direct = 1;
  add_open();
}
void profiles_open_set_pin(void) {
  if (kids_active())
    return;
  NvProfile p;
  for (int i = 0; i < prof_count(); i++)
    if (prof_get(i, &p) && p.index == prof_current()) {
      profiles_open(PF_SWITCH);
      P.setPin = 1;
      P.pinFor = p;
      P.pinMode = 1;
      P.pad = 0;
      P.pin[0] = P.pinFirst[0] = 0;
      return;
    }
}
/* the pad for the profile at list position i, to prove its PIN only: done(index) runs when it is right, Back leaves */
void profiles_ask_pin(int i, void (*done)(int index)) {
  NvProfile p;
  if (!prof_get(i, &p))
    return;
  profiles_open_pin(i, NULL);
  P.onPin = done;
}
void profiles_open_rename(void) {
  if (kids_active())
    return;
  profiles_open(PF_SWITCH);
  P.direct = P.rename = 1;
  add_open();
  snprintf(P.addName, sizeof P.addName, "%s", prof_name());
  P.osk.shift = 0;
}

/* ---- Kids profiles (core/kidslock.h): the parent's PIN pad ---- */
int kids_active(void) {
  return device_kids_active();
}
int kids_playable(const char *type, const char *id, const char *vid) {
  return !kids_active() || kg_video(type, id, vid);
}
static void home_again(void) { /* another set of titles: every page is made anew, from Home */
  board_invalidate_all();
  topNav.idx = NAV_HOME;
  int home = SCR == SCR_HOME;
  app_go_tab(SCR_HOME);
  if (home)
    board_rebuild();
}
/* the pad's submit: the profile is marked (and that written to disk) here, or the PIN tried. A wrong PIN or a failed
   write leaves all as it was, with the pad open to try again */
static void kids_submit(int index, const char *pin, NvDoneCb done, void *ud) {
  int r;
  if (kids_active())
    r = device_kids_open(pin);
  else
    r = device_kids_start(index, atoi(store_get("kidsAgeSetup", "7")),
                          !strcmp(store_get("kidsLiveSetup", "false"), "true"), pin);
  int s = r == 1 ? 0 : device_kids_exit_wait();
  char n[12];
  snprintf(n, sizeof n, "%d", s < 60 ? s : (s + 59) / 60);
  done(r == 1,
       s > 0 ? T1(s < 60 ? "Too many wrong PINs. Try again in {n} s" : "Too many wrong PINs. Try again in {n} min", "n",
                  n)
       : r == -1 ? "Could not save this. Try again"
                 : NULL,
       ud);
}
static void kids_applied(int id) {
  (void)id;
  memset(P.pinFirst, 0, sizeof P.pinFirst);
  memset(P.pin, 0, sizeof P.pin);
  if (device_kids_parent()) {
    kidspanel_show();
    return;
  }
  store_set("kidsLiveSetup", "false");
  btr_release();
  home_again();
  toast(T1("{s} is a Kids profile now", "s", prof_name()), 4000, NULL);
}
static void kids_pad(int choose) {
  open_now(PF_SWITCH);
  P.pinFor = (NvProfile){ .index = prof_current() };
  snprintf(P.pinFor.name, sizeof P.pinFor.name, "%s",
           FORM_SAYS(T("Parent PIN for this TV"), T("Parent PIN for this computer"), T("Parent PIN for this device")));
  P.kids = 1;
  P.submit = kids_submit;
  P.onPin = kids_applied;
  P.setPin = choose;
  P.pinMode = 1;
  P.pad = 0;
  P.pin[0] = P.pinFirst[0] = 0;
}
void kids_request(void) {
  if (P.open)
    return;
  if (kids_active())
    kids_pad(0); /* (whatever profile is loaded, or none: leaving never depends on the list of profiles) */
  else if (prof_current() > 0)
    kids_pad(1);
}
/* from the parent's panel, the PIN typed: a new one, or another profile */
static void kids_new_pin(int index, const char *pin, NvDoneCb done, void *ud) {
  (void)index;
  int r = device_kids_new_pin(pin);
  done(r == 1, r == 1 ? NULL : "Could not save this. Try again", ud);
}
static void kids_pin_done(int id) {
  (void)id;
  toast(T("The parent PIN was changed"), 3000, NULL);
  kidspanel_show();
}
void kids_change_pin(void) {
  if (!device_kids_parent())
    return;
  kids_pad(1);
  P.submit = kids_new_pin;
  P.onPin = kids_pin_done;
  P.back = kidspanel_show;
}
void kids_changed(void) {
  home_again();
}
