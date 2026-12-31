/* The card a long press opens on a phone: it grows out of the card that was held, over the dimmed page, and plays
   the title's preview in its picture (the TV's previews: core/bgtrailer.c picks a clip or the trailer, btrailer.c
   plays it behind the rectangle this card makes see-through). Under the picture: the name, the year and length, the
   description, and Play, My List, Details. A tap outside or Back closes it. */
#include "screens/phone.h"
#include "screens/btrailer.h"
#include "core/form.h"
#include "core/i18n.h"
#include "core/hit.h"
#include "core/keys.h"
#include "core/stremio.h"
#include "core/videos.h"
#include "screens/vidfeed.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/icon.h"
#include "ui/img.h"
#include "ui/widgets.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

static struct {
  int open, closing;
  Item it;
  float fx, fy, fw, fh;
  Tween k;
  double at;
  unsigned req;
} K;
static Screen peekScreen;

int phone_peek_on(void) {
  return K.open && !K.closing;
}
const Item *phone_peek_item(void) {
  return phone_peek_on() ? &K.it : NULL;
}
float phone_peek_since(void) {
  return K.open ? (float)(app_now() - K.at) : 0;
}

static void on_meta(cJSON *m, void *ud) { /* the description and the year line, when the row's card came without them */
  if (!m || (unsigned)(uintptr_t)ud != K.req || !K.open)
    return;
  Item t = K.it;
  sb_fill_item(&t, m, K.it.type);
  if (!K.it.description[0])
    snprintf(K.it.description, sizeof K.it.description, "%s", t.description);
  if (!K.it.metaLine[0])
    snprintf(K.it.metaLine, sizeof K.it.metaLine, "%s", t.metaLine);
  if (!K.it.logo[0])
    snprintf(K.it.logo, sizeof K.it.logo, "%s", t.logo);
  if (!K.it.background[0])
    snprintf(K.it.background, sizeof K.it.background, "%s", t.background);
}
void phone_peek_open(const Item *it, float x, float y, float w, float h) {
  K.it = *it;
  K.fx = x;
  K.fy = y;
  K.fw = w;
  K.fh = h;
  K.open = 1;
  K.closing = 0;
  K.at = app_now();
  K.req++;
  tween_set(&K.k, 0);
  tween_to(&K.k, 1, 0.28f, EASE_STD);
  if (!K.it.description[0] || !K.it.metaLine[0])
    sb_meta(K.it.type, K.it.id, on_meta, (void *)(uintptr_t)K.req);
  app_overlay = &peekScreen;
}
void phone_peek_shut_now(void) {
  if (!K.open)
    return;
  K.open = K.closing = 0;
  tween_set(&K.k, 0);
  if (app_overlay == &peekScreen)
    app_overlay = NULL;
}
static void shut(void) {
  if (!K.open || K.closing)
    return;
  K.closing = 1;
  tween_to(&K.k, 0, 0.2f, EASE_CSS_EASEIN);
}
static void close_act(int a, int b) {
  (void)a;
  (void)b;
  shut();
}
static void play_act(int a, int b) {
  (void)a;
  (void)b;
  Item it = K.it;
  shut();
  app_overlay = NULL;
  K.open = 0;
  if (it.cw || it.video) {
    app_open_item(&it);
    return;
  }
  DetailParams d;
  memset(&d, 0, sizeof d);
  d.it = it;
  d.openStreams = 1;
  app_go(SCR_DETAIL, &d, 0);
}
static void info_act(int a, int b) {
  (void)a;
  (void)b;
  Item it = K.it;
  shut();
  app_overlay = NULL;
  K.open = 0;
  if (it.video == VID_CHANNEL) {
    app_go(SCR_CHAN, &it, 0);
    return;
  }
  DetailParams d;
  memset(&d, 0, sizeof d);
  d.it = it;
  app_go(SCR_DETAIL, &d, 0);
}
static void channel_act(int a, int b) { /* the page of the channel this video is from */
  (void)a;
  (void)b;
  Item ch;
  int any = vid_channel_of(&K.it, &ch);
  shut();
  app_overlay = NULL;
  K.open = 0;
  if (any)
    app_go(SCR_CHAN, &ch, 0);
}
static void list_act(int a, int b) {
  (void)a;
  (void)b;
  int had = lib_has(K.it.id), done = lib_toggle(&K.it);
  toast(T(!done ? "Could not load title" : had ? "Removed from your Library" : "Added to your Library"), 1800, NULL);
}

static int key(int k) {
  if (k == K_BACK) {
    shut();
    return 1;
  }
  return 1;
}
static void tick(float dt) {
  tween_tick(&K.k, dt);
  if (K.closing && K.k.v <= 0.001f) {
    K.open = K.closing = 0;
    if (app_overlay == &peekScreen)
      app_overlay = NULL;
  }
}
static float lerp(float a, float b, float k) {
  return a + (b - a) * k;
}
/* the widths of n buttons that fill `row`, 8 apart, the last one `less` narrower (no icon). 0: the labels do not fit */
static int button_widths(const char **lab, float *w, int n, float row, float less) {
  float eq = (row - 8 * (n - 1)) / n, rest = row - 8 * (n - 1), most = 0;
  for (int i = 0; i < n; i++) {
    w[i] = phone_button_w(lab[i]) - (i == n - 1 ? less : 0);
    rest -= w[i];
    most = fmaxf(most, w[i]);
  }
  for (int i = 0; i < n; i++)
    w[i] = most <= eq ? eq : w[i] + rest / n;
  return rest >= 0;
}
static void draw_page(void) {
  if (!K.open)
    return;
  float k = K.k.v;
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A((int)(175 * k)));
  hit_act(0, 0, SB_W, SB_H, close_act, 0, 0); /* beside the card: it closes */
  float W = SB_W - 32;
  if (W > 520)
    W = 520;
  float mh, pad = 16, top = phone_top_inset() + 16;
  const char *story = phone_story(&K.it);
  int dl, lines = 4;
  /* the buttons: alike when their labels fit so, else each by its label; with no room for that in one row either (large
     text, longer words) Play gets a row of its own */
  const char *lab[3] = { T(K.it.cw ? "Resume" : "Play"), T("My List"),
                         T(K.it.video == VID_CHANNEL ? "Open channel" : "Details") };
  int b0 = K.it.up || (K.it.video == VID_CHANNEL && !K.it.cw); /* (no Play: what is not out, a channel) */
  float row, bw[3] = { 0 };
  int two, bare;
  Item chn;
  int ch = vid_channel_of(&K.it, &chn);
  char vm[320] = "";
  if (K.it.video == VID_CHANNEL && K.it.epName[0]) /* in Continue Watching: which of its videos */
    snprintf(vm, sizeof vm, "%s", K.it.epName);
  else if (K.it.video) {
    char len[48];
    vid_meta(&K.it, 1, vm, 200);
    vid_length(&K.it, len, sizeof len);
    if (len[0])
      snprintf(vm + strlen(vm), sizeof vm - strlen(vm), "%s%s", vm[0] ? "  ·  " : "", len);
  }
  const char *line = K.it.video ? vm : K.it.metaLine;
  /* a phone on its side is too low for all of it: a narrower card (its picture is lower), then fewer lines, then as
     wide as puts the buttons in one row, no year line, and a picture as low as it takes, so that the buttons are always
     on the screen */
  float H, wide = W, st, sb, sl, sr;
  form_safe(&st, &sb, &sl, &sr);
  float room = SB_H - top - fmaxf(16, sb);
  int low = 0;
  for (;;) {
    mh = W * 9 / 16;
    row = W - 2 * pad;
    dl = story[0] && lines ? text_wrap_count(story, row, lines, PH_TX_BODY, 400, 0) : 0;
    two = !b0 && !button_widths(lab, bw, 3, row, 0);
    bare = 0;
    if ((two || b0) && (bare = !button_widths(lab + 1, bw + 1, 2, row, 0)))
      button_widths(lab + 1, bw + 1, 2, row, 26); /* (still too little: Details goes without its icon) */
    H = mh + pad + 30 + (line[0] ? 22 : 0) + (ch ? 52 : 0) + (dl ? dl * 20 + 8 : 0) + 14 + 44 + (two ? 52 : 0) + pad;
    if (H <= room)
      break;
    if (!low) {
      if (W > 340) {
        W -= 20;
        continue;
      }
      if (lines) {
        W = wide;
        lines--;
        continue;
      }
      low = 1;
    }
    if (two && W + 20 <= wide) {
      W += 20;
      continue;
    }
    float left = room - (H - mh); /* what the rest leaves for the picture */
    if (left < 40 && line[0]) {
      line = "";
      continue;
    }
    mh = left < 32 ? 0 : left; /* (lower than its round corners it is left out) */
    H += mh - W * 9 / 16;
    break;
  }
  float X = (SB_W - W) / 2, Y = fmaxf(top, (SB_H - H) / 2);
  Y = fmaxf(0, fminf(Y, SB_H - fmaxf(16, sb) - H));
  /* it grows out of the held card: the frame moves from there, the contents fade in once it is nearly there */
  float x = lerp(K.fx, X, k), y = lerp(K.fy, Y, k), w = lerp(K.fw, W, k), h = lerp(K.fh, H, k);
  gfx_shadow(x, y + 12, w, h, 16, 40, BLACK_A((int)(170 * k)));
  gfx_rrect(x, y, w, h, 16, PH_SURF);
  hit_shield(x, y, w, h);
  float ca = k < 0.6f ? 0 : (k - 0.6f) / 0.4f;
  if (ca <= 0)
    return;
  gfx_opacity_push(ca);
  /* the picture, then the preview over it once it plays */
  char bb[512];
  const char *bu = sb_bg_mid(&K.it, bb, sizeof bb);
  gfx_clip_push(x, y, w, h);
  if (mh > 0) {
    float fade = fminf(50, mh);
    gfx_clip_push(X, Y, W, mh);
    phone_art(bu, X, Y, W, mh + 16, 16);
    gfx_clip_pop(); /* (cut square at the video's lower edge: none of it shows under the preview) */
    gfx_rrect_v(X, Y + mh - fade, W, fade, 0, PH_SURF & 0x00ffffffu, PH_SURF);
    gfx_rrect(X, Y + mh - 1, W, 2, 0, PH_SURF); /* (no line of the picture under the fade, wherever its edge falls) */
  }
  if (k > 0.999f && !K.closing && mh >= 60) { /* (a strip of picture is no place for a film) */
    btr_card_rect(X, Y, W, mh);
    float va = btr_card_alpha();
    if (va > 0.001f)
      gfx_hole(X, Y, W, mh, 16, va);
  }
  float ty = Y + mh + pad - 6;
  char lb[512];
  const char *lu = phone_logo(&K.it, lb, sizeof lb);
  float asp;
  GLuint lt = lu && *lu ? img_get(lu, 300, 100, &asp) : 0;
  if (lt && asp > 0) {
    float lh = 30, lw = lh * asp;
    if (lw > W * 0.6f) {
      lw = W * 0.6f;
      lh = lw / asp;
    }
    gfx_image(lt, X + pad, ty + (30 - lh) / 2, lw, lh, 0, WHITE_A(255), 0, 0, 1, 1);
  } else
    text_draw(phone_name(&K.it), X + pad, ty, 22, 800, PH_TXT, -0.3f, W - 2 * pad, ALIGN_LEFT);
  ty += 34;
  if (line[0]) {
    text_draw(phone_meta(line), X + pad, ty, PH_TX_SMALL + 1, 600, PH_TXT2, 0, W - 2 * pad, ALIGN_LEFT);
    ty += 22;
  }
  if (dl) {
    text_draw_wrapped(story, X + pad, ty, W - 2 * pad, lines, PH_TX_BODY, 400, RGBA(0xf2, 0xf1, 0xf6, 205), 0,
                      ALIGN_LEFT, 20);
    ty += dl * 20 + 8;
  }
  ty += 6;
  float bx = X + pad;
  if (!b0) {
    phone_button(lab[0], "play", bx, ty, two ? row : bw[0], 44, 1, play_act, 0, 0);
    if (two)
      ty += 52;
    else
      bx += bw[0] + 8;
  }
  phone_button(lab[1], lib_has(K.it.id) ? "check" : "plus", bx, ty, bw[1], 44, 0, list_act, 0, 0);
  phone_button(lab[2],
               bare                        ? NULL
               : K.it.video == VID_CHANNEL ? "ph_videos"
                                           : "ph_info",
               bx + bw[1] + 8, ty, bw[2], 44, b0, info_act, 0, 0);
  if (ch)
    phone_button(T("Open channel"), "ph_videos", X + pad, ty + 52, row, 44, 0, channel_act, 0, 0);
  gfx_clip_pop();
  gfx_opacity_pop();
}
static void draw(void) {
  int m = ph_mirror_begin();
  draw_page();
  ph_mirror_end(m);
}
static Screen peekScreen = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL };
