/* tests/gfxnest: an offscreen target begun inside another (#298: the controls' picture holding the subtitles' layer, a
   glass sheet's capture holding the backdrop's bake) gives back, at its end, the target it was begun in, and the last
   end gives back the screen whole: its framebuffer, viewport, scale, clip and offsets. src/ui/gfx.c as it is, over a GL
   that only remembers where each draw would have gone */
#include "ui/gfx.h"
#include "ui/atlas.h"
#include "ui/etc.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>

int gfx_in_target(void); /* (gfx.c's own) */

static int fails;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                                     \
      fails++;                                                                                                         \
    }                                                                                                                  \
  } while (0)

/* ---- the GL: state, and one record per draw ---- */
static GLuint curFbo, curTex, names = 100;
static GLint vp[4], sc[4];
static int scOn;
static float uScale, uView[2];
static float firstX, firstY; /* the first vertex of the last upload (Vtx starts with x, y) */
typedef struct {
  GLuint fbo, tex;
  GLint vp[4], sc[4];
  int scOn;
  float scale, vw, vh, x, y;
} Draw;
static Draw draws[256];
static int nd;
static const Draw *last(void) {
  return nd ? &draws[nd - 1] : NULL;
}
enum { LOC_SCALE = 1, LOC_VIEW, LOC_TEX };

void glActiveTexture(GLenum t) { (void)t; }
void glAttachShader(GLuint p, GLuint s) { (void)p, (void)s; }
void glBindBuffer(GLenum t, GLuint b) { (void)t, (void)b; }
void glBindFramebuffer(GLenum t, GLuint f) { (void)t, curFbo = f; }
void glBindTexture(GLenum t, GLuint x) { (void)t, curTex = x; }
void glBlendFuncSeparate(GLenum a, GLenum b, GLenum c, GLenum d) { (void)a, (void)b, (void)c, (void)d; }
void glBufferData(GLenum t, GLsizeiptr n, const void *d, GLenum u) { (void)t, (void)n, (void)d, (void)u; }
void glBufferSubData(GLenum t, GLintptr o, GLsizeiptr n, const void *d) {
  (void)t, (void)o;
  if (n >= (GLsizeiptr)(2 * sizeof(float))) {
    memcpy(&firstX, d, sizeof(float));
    memcpy(&firstY, (const char *)d + sizeof(float), sizeof(float));
  }
}
GLenum glCheckFramebufferStatus(GLenum t) { return (void)t, GL_FRAMEBUFFER_COMPLETE; }
void glClear(GLbitfield m) { (void)m; }
void glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { (void)r, (void)g, (void)b, (void)a; }
void glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) { (void)r, (void)g, (void)b, (void)a; }
void glCompileShader(GLuint s) { (void)s; }
void glCompressedTexImage2D(GLenum t, GLint l, GLenum f, GLsizei w, GLsizei h, GLint b, GLsizei n, const void *d) {
  (void)t, (void)l, (void)f, (void)w, (void)h, (void)b, (void)n, (void)d;
}
void glCompressedTexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLsizei n,
                               const void *d) {
  (void)t, (void)l, (void)x, (void)y, (void)w, (void)h, (void)f, (void)n, (void)d;
}
GLuint glCreateProgram(void) { return names++; }
GLuint glCreateShader(GLenum t) { return (void)t, names++; }
void glDeleteFramebuffers(GLsizei n, const GLuint *f) { (void)n, (void)f; }
void glDeleteTextures(GLsizei n, const GLuint *t) { (void)n, (void)t; }
void glDisable(GLenum c) {
  if (c == GL_SCISSOR_TEST)
    scOn = 0;
}
void glDisableVertexAttribArray(GLuint i) { (void)i; }
void glDrawArrays(GLenum m, GLint f, GLsizei n) {
  (void)m, (void)f, (void)n;
  if (nd == 256)
    return;
  Draw *d = &draws[nd++];
  d->fbo = curFbo;
  d->tex = curTex;
  memcpy(d->vp, vp, sizeof vp);
  memcpy(d->sc, sc, sizeof sc);
  d->scOn = scOn;
  d->scale = uScale;
  d->vw = uView[0];
  d->vh = uView[1];
  d->x = firstX;
  d->y = firstY;
}
void glEnable(GLenum c) {
  if (c == GL_SCISSOR_TEST)
    scOn = 1;
}
void glEnableVertexAttribArray(GLuint i) { (void)i; }
void glFinish(void) {}
void glFramebufferTexture2D(GLenum t, GLenum a, GLenum tt, GLuint x, GLint l) { (void)t, (void)a, (void)tt, (void)x, (void)l; }
static void gen(GLsizei n, GLuint *o) {
  for (GLsizei i = 0; i < n; i++)
    o[i] = names++;
}
void glGenBuffers(GLsizei n, GLuint *b) { gen(n, b); }
void glGenFramebuffers(GLsizei n, GLuint *f) { gen(n, f); }
void glGenTextures(GLsizei n, GLuint *t) { gen(n, t); }
GLint glGetAttribLocation(GLuint p, const GLchar *n) { return (void)p, (void)n, 0; }
void glGetIntegerv(GLenum p, GLint *d) {
  if (p == GL_VIEWPORT)
    memcpy(d, vp, sizeof vp);
  else
    *d = 0;
}
void glGetProgramiv(GLuint p, GLenum n, GLint *v) { (void)p, (void)n, *v = 1; }
void glGetProgramInfoLog(GLuint p, GLsizei n, GLsizei *l, GLchar *s) { (void)p, (void)n, (void)l, (void)s; }
void glGetShaderiv(GLuint s, GLenum n, GLint *v) { (void)s, (void)n, *v = 1; }
void glGetShaderInfoLog(GLuint p, GLsizei n, GLsizei *l, GLchar *s) { (void)p, (void)n, (void)l, (void)s; }
const GLubyte *glGetString(GLenum n) { return (void)n, (const GLubyte *)"test"; }
GLint glGetUniformLocation(GLuint p, const GLchar *n) {
  (void)p;
  return !strcmp(n, "uScale") ? LOC_SCALE : !strcmp(n, "uView") ? LOC_VIEW : !strcmp(n, "uTex") ? LOC_TEX : -1;
}
void glLinkProgram(GLuint p) { (void)p; }
void glPixelStorei(GLenum p, GLint v) { (void)p, (void)v; }
void glScissor(GLint x, GLint y, GLsizei w, GLsizei h) { sc[0] = x, sc[1] = y, sc[2] = w, sc[3] = h; }
void glShaderSource(GLuint s, GLsizei n, const GLchar *const *t, const GLint *l) { (void)s, (void)n, (void)t, (void)l; }
void glTexImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *p) {
  (void)t, (void)l, (void)i, (void)w, (void)h, (void)b, (void)f, (void)ty, (void)p;
}
void glTexParameteri(GLenum t, GLenum p, GLint v) { (void)t, (void)p, (void)v; }
void glTexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, const void *p) {
  (void)t, (void)l, (void)x, (void)y, (void)w, (void)h, (void)f, (void)ty, (void)p;
}
void glUniform1f(GLint l, GLfloat v) {
  if (l == LOC_SCALE)
    uScale = v;
}
void glUniform1i(GLint l, GLint v) { (void)l, (void)v; }
void glUniform2f(GLint l, GLfloat a, GLfloat b) {
  if (l == LOC_VIEW)
    uView[0] = a, uView[1] = b;
}
void glUseProgram(GLuint p) { (void)p; }
void glVertexAttribPointer(GLuint i, GLint n, GLenum t, GLboolean k, GLsizei s, const void *p) {
  (void)i, (void)n, (void)t, (void)k, (void)s, (void)p;
}
void glViewport(GLint x, GLint y, GLsizei w, GLsizei h) { vp[0] = x, vp[1] = y, vp[2] = w, vp[3] = h; }

/* ---- what gfx.c takes from the rest of the app ---- */
Uint32 SDL_GetTicks(void) { return 0; }
unsigned app_frame(void) { return 0; }
int atlas_put(const unsigned char *a, int w, int h, int p, int k, AtlasSlot *o) {
  (void)a, (void)w, (void)h, (void)p, (void)k, (void)o;
  return 0;
}
int atlas_valid(const AtlasSlot *s) { return (void)s, 0; }
void atlas_touch(const AtlasSlot *s) { (void)s; }
GLuint atlas_tex(int p) { return (void)p, 0; }
int atlas_page_of(GLuint t) { return (void)t, -1; }
void atlas_uv(const AtlasSlot *s, float *u0, float *v0, float *u1, float *v1) { (void)s, *u0 = *v0 = *u1 = *v1 = 0; }
void atlas_solid_uv(int p, float *u, float *v) { (void)p, *u = *v = 0; }
int atlas_pages(void) { return 0; }
size_t etc_size(int w, int h, int a) { return (size_t)w * h * (a ? 1 : 2) / 2; }

/* ---- checks ---- */
#define RED 0xffff0000u
static GLuint scrFbo; /* the screen: the window (0), or the hidden window's picture */
static int scrX;      /* the screen's left edge in a letterboxed surface */
/* a rect drawn at 200,200 (inside every clip below): it reaches GL as one draw, or not at all */
static void draw_one(void) {
  gfx_rect(200, 200, 40, 40, RED);
  gfx_flush();
}
/* the last draw went to fbo through viewport vx,0 w x h at w/1920 scale, scissored to sc (NULL: none), its first
   corner at x,y in layout units */
static void expect(int line, GLuint fbo, int vx, int w, int h, const int *sc, float x, float y) {
  const Draw *d = last();
  int ok = d && d->fbo == fbo && d->vp[0] == vx && d->vp[1] == 0 && d->vp[2] == w && d->vp[3] == h && d->vw == w &&
           d->vh == h && d->scale == w / 1920.0f && d->scOn == !!sc && d->x == x && d->y == y;
  for (int i = 0; ok && sc && i < 4; i++)
    ok = d->sc[i] == sc[i];
  if (!ok) {
    fprintf(stderr,
            "FAIL line %d: wanted fbo %u viewport %d,0 %dx%d; got fbo %u viewport %d,%d %dx%d scale %.3f view %.0fx%.0f "
            "scissor %d %d,%d %dx%d at %.0f,%.0f\n",
            line, fbo, vx, w, h, d ? d->fbo : 0, d ? d->vp[0] : 0, d ? d->vp[1] : 0, d ? d->vp[2] : 0, d ? d->vp[3] : 0,
            d ? d->scale : 0, d ? d->vw : 0, d ? d->vh : 0, d ? d->scOn : 0, d ? d->sc[0] : 0, d ? d->sc[1] : 0,
            d ? d->sc[2] : 0, d ? d->sc[3] : 0, d ? d->x : 0, d ? d->y : 0);
    fails++;
  }
}
/* the screen with a page's clip (100,100 800x600) and offset (10,20) */
static void screen_state(void) {
  gfx_clip_push(100, 100, 800, 600);
  gfx_offset_push(10, 20);
}
static void on_screen(int line) {
  int n = nd;
  draw_one();
  CHECK(nd == n + 1);
  int sc[4] = { 100 + scrX, 380, 800, 600 };
  expect(line, scrFbo, scrX, 1920, 1080, sc, 210, 220);
}
/* a target's own drawing starts with no clip and no offset */
static void in_target(const GfxTarget *t, int line) {
  int n = nd;
  draw_one();
  CHECK(nd == n + 1);
  expect(line, t->fbo, 0, t->w, t->h, NULL, 200, 200);
}
/* the 1280x720 picture of the controls, with a clip (100,100 800x600) and an offset (5,7) of its own */
static void in_snap(const GfxTarget *t, int line) {
  int n = nd;
  draw_one();
  CHECK(nd == n + 1);
  int sc[4] = { 66, 253, 534, 401 }; /* (the clip at 1280/1920, from the bottom) */
  expect(line, t->fbo, 0, 1280, 720, sc, 205, 207);
}

/* the player's picture of the controls holding the subtitles' layer, made the first time there (player.c hand_snap) */
static void nested(void) {
  gfx_begin(0);
  screen_state();
  on_screen(__LINE__);
  GfxTarget snap, late;
  CHECK(gfx_target_create(&snap, 1280, 720));
  CHECK(curFbo == scrFbo); /* (made on the screen: the screen stays bound) */
  CHECK(gfx_target_begin(&snap, 0));
  in_target(&snap, __LINE__);
  gfx_clip_push(100, 100, 800, 600);
  gfx_offset_push(5, 7);
  in_snap(&snap, __LINE__);
  static GfxLayer sub; /* (gfx.c keeps the layers it has shown: static, as the app's are) */
  memset(&sub, 0, sizeof sub);
  CHECK(gfx_layer_begin(&sub, 7) == 1); /* (its picture made now, inside the open one) */
  in_target(&sub.t, __LINE__);
  int n = nd;
  gfx_layer_end(&sub, .5f, 0, 0);
  CHECK(nd == n + 1 && last()->tex == sub.t.tex && last()->fbo == snap.fbo); /* the layer, shown in the picture */
  in_snap(&snap, __LINE__); /* #298: this went to the screen, which kept 1280x720 */
  CHECK(gfx_target_create(&late, 64, 36)); /* a picture made while one is open: drawing goes on into the open one */
  in_snap(&snap, __LINE__);
  gfx_offset_pop();
  gfx_clip_pop();
  gfx_target_end();
  on_screen(__LINE__);
  gfx_offset_pop();
  gfx_clip_pop();
  gfx_end();
  gfx_layer_free(&sub);
  gfx_target_free(&late);
  gfx_target_free(&snap);
}

int main(void) {
  CHECK(gfx_init(1920, 1080));

  /* 1. nested, on the window, then on a hidden window's picture letterboxed in a wider surface */
  nested();
  scrFbo = 77;
  scrX = 40;
  gfx_set_screen_fbo(scrFbo);
  gfx_resize(2000, 1080);
  nested();

  /* 2. a layer shown at a place (the Settings preview): the same spot when it is made and when it is kept */
  static GfxLayer sub; /* (gfx.c keeps the layers it has shown: static, as the app's are) */
  memset(&sub, 0, sizeof sub);
  gfx_begin(0);
  screen_state();
  CHECK(gfx_layer_begin(&sub, 8) == 1);
  draw_one();
  int n = nd;
  gfx_layer_end(&sub, .5f, 300, 150);
  CHECK(nd == n + 1 && last()->tex == sub.t.tex && last()->fbo == scrFbo && last()->x == 310 && last()->y == 170);
  CHECK(gfx_layer_begin(&sub, 8) == 0);
  n = nd;
  gfx_layer_end(&sub, .5f, 300, 150);
  CHECK(nd == n + 1 && last()->tex == sub.t.tex && last()->fbo == scrFbo && last()->x == 310 && last()->y == 170);
  on_screen(__LINE__);
  gfx_offset_pop();
  gfx_clip_pop();
  gfx_end();

  /* 3. too deep: a begin past the deepest nesting is refused, its drawing dropped, its end pops nothing */
  gfx_begin(0);
  screen_state();
  enum { DEEP = 8 };
  GfxTarget t[DEEP + 1];
  for (int i = 0; i <= DEEP; i++)
    CHECK(gfx_target_create(&t[i], 64 + 32 * i, 36 + 18 * i));
  for (int i = 0; i < DEEP; i++)
    CHECK(gfx_target_begin(&t[i], 0));
  n = nd;
  CHECK(!gfx_target_begin(&t[DEEP], 0));
  draw_one();
  CHECK(nd == n); /* (nothing drawn while refused) */
  gfx_target_end();
  in_target(&t[DEEP - 1], __LINE__);
  unsigned sig = sub.sig;
  CHECK(gfx_layer_begin(&sub, 99) == -1); /* a layer there: drawn straight, its picture keeps what it held */
  CHECK(sub.sig == sig);
  in_target(&t[DEEP - 1], __LINE__);
  gfx_layer_end(&sub, .5f, 0, 0);
  for (int i = DEEP - 1; i >= 0; i--) {
    gfx_target_end();
    if (i)
      in_target(&t[i - 1], __LINE__);
    else
      on_screen(__LINE__);
  }
  gfx_target_end(); /* (one end too many: nothing to give back) */
  on_screen(__LINE__);
  gfx_offset_pop();
  gfx_clip_pop();
  gfx_end();

  /* 4. a target left open is closed at the frame's end, before a resize can come between */
  gfx_begin(0);
  CHECK(gfx_target_begin(&t[0], 0));
  gfx_end();
  CHECK(!gfx_in_target() && curFbo == scrFbo);
  scrFbo = 0;
  scrX = 0;
  gfx_set_screen_fbo(0);
  gfx_resize(1920, 1080);
  gfx_begin(0);
  screen_state();
  on_screen(__LINE__);
  gfx_offset_pop();
  gfx_clip_pop();
  gfx_end();

  if (fails) {
    fprintf(stderr, "gfxnest: %d failed\n", fails);
    return 1;
  }
  puts("gfxnest: ok");
  return 0;
}
