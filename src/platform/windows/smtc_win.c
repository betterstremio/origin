/* Windows' media controls (the System Media Transport Controls, platform/apple/nowplaying.h as on the Apple systems):
   the film's title, state and timeline in the volume flyout and on the lock screen, and the system's play, pause, skip,
   scrub, next and previous (the keyboard's media keys with the window in the back, headsets, the flyout) given back to
   the player through the calls a phone's remote uses (player_cast_state, player_cast). Nothing is shown and nothing is
   taken while no film is open: the controls are off, so the media keys reach the app that does play.
   The WinRT interfaces are reached through their vtables, declared here slot by slot from the Windows SDK's
   windows.media.idl (MinGW ships no header for them), and combase.dll is looked up at run time: a Windows without these
   (or a failure on the way) leaves the app as it was, with its window's own media keys. The system calls the handlers
   on a thread of its own: they only note the command (the queue Apple's Now Playing uses), and nowplaying_tick runs it
   on the app thread. */
#include "platform/apple/nowplaying.h"
#include "platform/apple/nowplaying_queue.h"
#include "platform/plat.h"
#include "screens/player.h"
#include "plat_win.h"
#include <SDL2/SDL.h>
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOMINMAX
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

/* (the same command queue as the Apple systems: one translation unit here, no second copy of it) */
#include "platform/apple/nowplaying_queue.c"

typedef struct HSTRING__ *HStr;
static struct {
  HRESULT(WINAPI *RoInitialize)(int);
  HRESULT(WINAPI *RoGetActivationFactory)(HStr, REFIID, void **);
  HRESULT(WINAPI *RoActivateInstance)(HStr, void **);
  HRESULT(WINAPI *WindowsCreateString)(const wchar_t *, UINT32, HStr *);
  HRESULT(WINAPI *WindowsDeleteString)(HStr);
} R;

/* the GUIDs, from windows.media.idl; the two event handlers' are the parameterized ones WinRT derives (the first is the
   one MinGW's windows.media.h lists, the second derived the same way) */
static const GUID kIidUnknown = { 0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static const GUID kIidAgile = { 0x94ea2b94, 0xe9cc, 0x49e0, { 0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90 } };
static const GUID kIidInterop = { 0xddb0472d, 0xc911, 0x4a1f, { 0x86, 0xd9, 0xdc, 0x3d, 0x71, 0xa9, 0x5f, 0x5a } };
static const GUID kIidControls = { 0x99fa3ff4, 0x1742, 0x42a6, { 0x90, 0x2e, 0x08, 0x7d, 0x41, 0xf9, 0x65, 0xec } };
static const GUID kIidControls2 = { 0xea98d2f6, 0x7f3c, 0x4af2, { 0xa5, 0x86, 0x72, 0x88, 0x98, 0x08, 0xef, 0xb1 } };
static const GUID kIidTimeline = { 0x5125316a, 0xc3a2, 0x475b, { 0x85, 0x07, 0x93, 0x53, 0x4d, 0xc8, 0x8f, 0x15 } };
static const GUID kIidButtonHandler = {
  0x0557e996, 0x7b23, 0x5bae, { 0xaa, 0x81, 0xea, 0x0d, 0x67, 0x11, 0x43, 0xa4 }
};
static const GUID kIidSeekHandler = { 0x44e34f15, 0xbdc0, 0x50a7, { 0xac, 0xe4, 0x39, 0xe9, 0x1f, 0xb7, 0x53, 0xf1 } };
/* (windows.foundation.idl, windows.storage.streams.idl) */
static const GUID kIidUriFactory = { 0x44a9796f, 0x723e, 0x4fdf, { 0xa2, 0x18, 0x03, 0x3e, 0x75, 0xb0, 0xc0, 0x84 } };
static const GUID kIidStreamRefStatics = {
  0x857309dc, 0x3fbf, 0x4e7d, { 0x98, 0x6f, 0xef, 0x3b, 0x1a, 0x07, 0xa9, 0x64 }
};

/* a vtable slot: IUnknown 0-2, IInspectable 3-5, then the interface's own in the IDL's order */
#define SLOT(o, i, T) ((T)((*(void *const *const *)(o))[i]))
typedef HRESULT(STDMETHODCALLTYPE *FnQi)(void *, REFIID, void **);
typedef ULONG(STDMETHODCALLTYPE *FnRelease)(void *);
typedef HRESULT(STDMETHODCALLTYPE *FnU32)(void *, UINT32);
typedef HRESULT(STDMETHODCALLTYPE *FnBool)(void *, unsigned char);
typedef HRESULT(STDMETHODCALLTYPE *FnI64)(void *, INT64);
typedef HRESULT(STDMETHODCALLTYPE *FnHstr)(void *, HStr);
typedef HRESULT(STDMETHODCALLTYPE *FnObj)(void *, void *);
typedef HRESULT(STDMETHODCALLTYPE *FnOut)(void *, void **);
typedef HRESULT(STDMETHODCALLTYPE *FnHstrOut)(void *, HStr, void **);
typedef HRESULT(STDMETHODCALLTYPE *FnObjOut)(void *, void *, void **);
typedef HRESULT(STDMETHODCALLTYPE *FnNone)(void *);
typedef HRESULT(STDMETHODCALLTYPE *FnAdd)(void *, void *, INT64 *);
typedef HRESULT(STDMETHODCALLTYPE *FnWindow)(void *, HWND, REFIID, void **);
typedef HRESULT(STDMETHODCALLTYPE *FnGetU32)(void *, UINT32 *);
typedef HRESULT(STDMETHODCALLTYPE *FnGetI64)(void *, INT64 *);
enum { /* ISystemMediaTransportControls */
       C_PUT_STATUS = 7,
       C_GET_UPDATER = 8,
       C_PUT_ENABLED = 11,
       C_PUT_PLAY = 13,
       C_PUT_PAUSE = 17,
       C_PUT_FF = 21,
       C_PUT_REW = 23,
       C_PUT_PREV = 25,
       C_PUT_NEXT = 27,
       C_ADD_BUTTON = 32,
       /* ISystemMediaTransportControls2 */
       C2_UPDATE_TIMELINE = 12,
       C2_ADD_SEEK = 13,
       /* ISystemMediaTransportControlsDisplayUpdater */
       U_PUT_TYPE = 7,
       U_PUT_THUMBNAIL = 11,
       U_GET_VIDEO = 13,
       U_CLEAR = 16,
       U_UPDATE = 17,
       /* IVideoDisplayProperties */
       V_PUT_TITLE = 7,
       V_PUT_SUBTITLE = 9,
       /* IUriRuntimeClassFactory, IRandomAccessStreamReferenceStatics */
       F_CREATE_URI = 6,
       S_FROM_URI = 7,
       /* ISystemMediaTransportControlsTimelineProperties */
       T_PUT_START = 7,
       T_PUT_END = 9,
       T_PUT_MIN = 11,
       T_PUT_MAX = 13,
       T_PUT_POS = 15,
       /* the event arguments: Button, RequestedPlaybackPosition */
       A_GET = 6,
       /* ISystemMediaTransportControlsInterop */
       I_GET_FOR_WINDOW = 6
};
enum { ST_CLOSED = 0, ST_CHANGING = 1, ST_PLAYING = 3, ST_PAUSED = 4 }; /* MediaPlaybackStatus */
enum { B_PLAY = 0, B_PAUSE = 1, B_FF = 4, B_REW = 5, B_NEXT = 6, B_PREV = 7 }; /* SystemMediaTransportControlsButton */

static void *ctl, *ctl2, *upd, *video, *timeline, *uriFactory, *refStatics;
static int started;

/* ---- a keyboard's media key is seen twice: the window gets it, and so may the controls. Whichever comes first acts,
   the other one within 400 ms of it is dropped (one class per key: play/pause, next, previous, forward, back) ---- */
enum { MK_TOGGLE, MK_NEXT, MK_PREV, MK_FF, MK_REW, MK_N };
static volatile LONG keyAt[MK_N], sysAt[MK_N];
static int keyDropped[MK_N];
#define TWIN_MS 400
static LONG ticks_now(void) {
  return (LONG)(GetTickCount() | 1);
}
static int recent(volatile LONG *at, LONG now) {
  LONG t = InterlockedCompareExchange(at, 0, 0);
  return t && (DWORD)(now - t) < TWIN_MS;
}
int win_media_key_seen(int cls, int down) {
  if (cls < 0 || cls >= MK_N || !started)
    return 0;
  if (!down) { /* (the release of a press that was dropped goes too) */
    int d = keyDropped[cls];
    keyDropped[cls] = 0;
    return d;
  }
  LONG now = ticks_now();
  if (recent(&sysAt[cls], now)) {
    keyDropped[cls] = 1;
    return 1;
  }
  InterlockedExchange(&keyAt[cls], now);
  keyDropped[cls] = 0;
  return 0;
}
static int system_press(int cls) { /* 1: act on it; 0: the window's key did already */
  LONG now = ticks_now();
  if (recent(&keyAt[cls], now))
    return 0;
  InterlockedExchange(&sysAt[cls], now);
  return 1;
}

/* ---- the two event handlers: static objects, never freed (the controls live as long as the app) ---- */
typedef struct Handler Handler;
typedef struct {
  HRESULT(STDMETHODCALLTYPE *QueryInterface)(Handler *, REFIID, void **);
  ULONG(STDMETHODCALLTYPE *AddRef)(Handler *);
  ULONG(STDMETHODCALLTYPE *Release)(Handler *);
  HRESULT(STDMETHODCALLTYPE *Invoke)(Handler *, void *, void *);
} HandlerVtbl;
struct Handler {
  const HandlerVtbl *v;
  const GUID *iid;
};
static HRESULT STDMETHODCALLTYPE h_qi(Handler *h, REFIID r, void **out) {
  if (IsEqualGUID(r, &kIidUnknown) || IsEqualGUID(r, &kIidAgile) || IsEqualGUID(r, h->iid)) {
    *out = h;
    return S_OK;
  }
  *out = NULL;
  return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE h_ref(Handler *h) {
  (void)h;
  return 1;
}
static HRESULT STDMETHODCALLTYPE on_button(Handler *h, void *sender, void *args) {
  (void)h;
  (void)sender;
  UINT32 b = 99;
  if (!args || FAILED(SLOT(args, A_GET, FnGetU32)(args, &b)))
    return S_OK;
  switch (b) {
  case B_PLAY:
  case B_PAUSE:
    if (system_press(MK_TOGGLE))
      npq_note(b == B_PLAY ? NPQ_PLAY : NPQ_PAUSE, 0);
    break;
  case B_FF:
    if (system_press(MK_FF))
      npq_note(NPQ_SKIP_FWD, 0);
    break;
  case B_REW:
    if (system_press(MK_REW))
      npq_note(NPQ_SKIP_BACK, 0);
    break;
  case B_NEXT:
    if (system_press(MK_NEXT))
      npq_note(NPQ_NEXT, 0);
    break;
  case B_PREV:
    if (system_press(MK_PREV))
      npq_note(NPQ_PREV, 0);
    break;
  }
  return S_OK;
}
static HRESULT STDMETHODCALLTYPE on_seek(Handler *h, void *sender, void *args) {
  (void)h;
  (void)sender;
  INT64 t = -1; /* (a TimeSpan: 100 ns units) */
  if (args && SUCCEEDED(SLOT(args, A_GET, FnGetI64)(args, &t)) && t >= 0)
    npq_note(NPQ_SEEK, t / 1e7);
  return S_OK;
}
static const HandlerVtbl buttonVtbl = { h_qi, h_ref, h_ref, on_button }, seekVtbl = { h_qi, h_ref, h_ref, on_seek };
static Handler buttonHandler = { &buttonVtbl, &kIidButtonHandler }, seekHandler = { &seekVtbl, &kIidSeekHandler };

static HStr hs(const char *utf8) { /* NULL on failure; WindowsDeleteString takes NULL */
  wchar_t w[400];
  int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, 400);
  HStr s = NULL;
  if (n <= 0)
    w[0] = 0, n = 1;
  w[399] = 0;
  if (FAILED(R.WindowsCreateString(w, (UINT32)wcslen(w), &s)))
    return NULL;
  return s;
}
static void *activate(const char *cls, const GUID *iid) { /* a runtime class's instance, as iid */
  HStr c = hs(cls);
  void *o = NULL, *out = NULL;
  if (c && SUCCEEDED(R.RoActivateInstance(c, &o)) && o) {
    SLOT(o, 1, FnQi)(o, iid, &out);
    SLOT(o, 2, FnRelease)(o);
  }
  R.WindowsDeleteString(c);
  return out;
}

void nowplaying_init(void) {
  if (started || getenv("SB_NO_SMTC"))
    return;
  HWND w = (HWND)plat_win_hwnd();
  HMODULE m = LoadLibraryExW(L"combase.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!w || !m) {
    fprintf(stderr, "[media] no system media controls (%s)\n", w ? "no combase.dll" : "no window");
    return;
  }
  *(FARPROC *)&R.RoInitialize = GetProcAddress(m, "RoInitialize");
  *(FARPROC *)&R.RoGetActivationFactory = GetProcAddress(m, "RoGetActivationFactory");
  *(FARPROC *)&R.RoActivateInstance = GetProcAddress(m, "RoActivateInstance");
  *(FARPROC *)&R.WindowsCreateString = GetProcAddress(m, "WindowsCreateString");
  *(FARPROC *)&R.WindowsDeleteString = GetProcAddress(m, "WindowsDeleteString");
  if (!R.RoInitialize || !R.RoGetActivationFactory || !R.RoActivateInstance || !R.WindowsCreateString ||
      !R.WindowsDeleteString) {
    fprintf(stderr, "[media] no system media controls (WinRT missing)\n");
    return;
  }
  HRESULT hr =
      R.RoInitialize(0); /* (single-threaded, as SDL's window thread is; RPC_E_CHANGED_MODE: COM is on already) */
  if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) {
    fprintf(stderr, "[media] no system media controls (RoInitialize %08lx)\n", (unsigned long)hr);
    return;
  }
  HStr cls = hs("Windows.Media.SystemMediaTransportControls");
  void *interop = NULL;
  hr = cls ? R.RoGetActivationFactory(cls, &kIidInterop, &interop) : E_OUTOFMEMORY;
  R.WindowsDeleteString(cls);
  if (SUCCEEDED(hr) && interop) {
    hr = SLOT(interop, I_GET_FOR_WINDOW, FnWindow)(interop, w, &kIidControls, &ctl);
    SLOT(interop, 2, FnRelease)(interop);
  }
  if (FAILED(hr) || !ctl) {
    fprintf(stderr, "[media] no system media controls (%08lx)\n", (unsigned long)hr);
    ctl = NULL;
    return;
  }
  INT64 token;
  if (FAILED(SLOT(ctl, C_ADD_BUTTON, FnAdd)(ctl, &buttonHandler, &token))) {
    fprintf(stderr, "[media] the media controls' buttons could not be followed\n");
    SLOT(ctl, 2, FnRelease)(ctl);
    ctl = NULL;
    return;
  }
  SLOT(ctl, C_PUT_PLAY, FnBool)(ctl, 1);
  SLOT(ctl, C_PUT_PAUSE, FnBool)(ctl, 1);
  if (SUCCEEDED(SLOT(ctl, C_GET_UPDATER, FnOut)(ctl, &upd)) && upd) {
    SLOT(upd, U_PUT_TYPE, FnU32)(upd, 2); /* MediaPlaybackType.Video */
    if (FAILED(SLOT(upd, U_GET_VIDEO, FnOut)(upd, &video)))
      video = NULL;
  } else
    upd = NULL;
  /* the timeline and its scrubbing (Windows 10 1607 on): without it, the rest still works */
  if (SUCCEEDED(SLOT(ctl, 1, FnQi)(ctl, &kIidControls2, &ctl2)) && ctl2) {
    timeline = activate("Windows.Media.SystemMediaTransportControlsTimelineProperties", &kIidTimeline);
    if (!timeline || FAILED(SLOT(ctl2, C2_ADD_SEEK, FnAdd)(ctl2, &seekHandler, &token))) {
      SLOT(ctl2, 2, FnRelease)(ctl2);
      ctl2 = NULL;
    }
  } else
    ctl2 = NULL;
  /* the poster beside the title: Windows fetches it from its address itself (without these, no picture) */
  HStr c = hs("Windows.Foundation.Uri");
  if (!c || FAILED(R.RoGetActivationFactory(c, &kIidUriFactory, &uriFactory)))
    uriFactory = NULL;
  R.WindowsDeleteString(c);
  c = hs("Windows.Storage.Streams.RandomAccessStreamReference");
  if (!c || FAILED(R.RoGetActivationFactory(c, &kIidStreamRefStatics, &refStatics)))
    refStatics = NULL;
  R.WindowsDeleteString(c);
  SLOT(ctl, C_PUT_ENABLED, FnBool)(ctl, 0); /* off until a film plays */
  started = 1;
  fprintf(stderr, "[media] system media controls ready%s\n", ctl2 ? ", with the timeline" : "");
}

static void cast_command(int cmd, double pos) {
  player_cast(cmd, pos);
}
static void show_poster(const char *url) { /* an https address, or none */
  void *uri = NULL, *ref = NULL;
  if (!strncmp(url, "https://", 8) && uriFactory && refStatics) {
    HStr u = hs(url);
    if (u && SUCCEEDED(SLOT(uriFactory, F_CREATE_URI, FnHstrOut)(uriFactory, u, &uri)) && uri &&
        FAILED(SLOT(refStatics, S_FROM_URI, FnObjOut)(refStatics, uri, &ref)))
      ref = NULL;
    R.WindowsDeleteString(u);
  }
  SLOT(upd, U_PUT_THUMBNAIL, FnObj)(upd, ref); /* (NULL: the last film's picture goes) */
  if (ref)
    SLOT(ref, 2, FnRelease)(ref);
  if (uri)
    SLOT(uri, 2, FnRelease)(uri);
}
static void show_title(const char *title, const char *sub, const char *poster) {
  if (!upd || !video)
    return;
  HStr t = hs(title[0] ? title : "Origin"), s = hs(sub);
  SLOT(video, V_PUT_TITLE, FnHstr)(video, t);
  SLOT(video, V_PUT_SUBTITLE, FnHstr)(video, s);
  R.WindowsDeleteString(t);
  R.WindowsDeleteString(s);
  show_poster(poster);
  SLOT(upd, U_UPDATE, FnNone)(upd);
}
static void show_timeline(double pos, double dur) {
  if (!ctl2 || !timeline)
    return;
  INT64 end = dur > 0 ? (INT64)(dur * 1e7) : 0, at = (INT64)((pos > 0 ? pos : 0) * 1e7);
  SLOT(timeline, T_PUT_START, FnI64)(timeline, 0);
  SLOT(timeline, T_PUT_END, FnI64)(timeline, end);
  SLOT(timeline, T_PUT_MIN, FnI64)(timeline, 0);
  SLOT(timeline, T_PUT_MAX, FnI64)(timeline, end);
  SLOT(timeline, T_PUT_POS, FnI64)(timeline, at < end || !end ? at : end);
  SLOT(ctl2, C2_UPDATE_TIMELINE, FnObj)(ctl2, timeline);
}

void nowplaying_tick(int away) {
  if (!started)
    return;
  static int lastState = -1, commandsOn, seekOn, stepsOn = -1, active;
  static char lastTitle[160], lastSub[240], lastPoster[512];
  static double shownPos, shownDur;
  static Uint32 shownAt, stepsAt;
  double pos, dur;
  char title[160];
  int state = player_cast_state(&pos, &dur, title, sizeof title);
  int on = state >= 1 && state <= 3; /* loading, playing, paused */
  int allow = on && !away;
  int seekable = allow && state >= 2 && state <= 3 && player_cast_seekable();
  NpqCommand cmds[NPQ_SIZE];
  unsigned count = npq_take(cmds, allow, seekable);
  if (allow != commandsOn) {
    commandsOn = allow;
    SLOT(ctl, C_PUT_ENABLED, FnBool)(ctl, (unsigned char)allow);
  }
  if (seekable != seekOn) {
    seekOn = seekable;
    SLOT(ctl, C_PUT_FF, FnBool)(ctl, (unsigned char)seekable);
    SLOT(ctl, C_PUT_REW, FnBool)(ctl, (unsigned char)seekable);
  }
  Uint32 now = SDL_GetTicks();
  if (!allow)
    stepsOn = -1;
  else if (stepsOn < 0 || now - stepsAt > 1000) { /* (once a second: the episodes may arrive after the film) */
    stepsAt = now;
    int steps = player_episode_steps();
    if (steps != stepsOn) {
      stepsOn = steps;
      SLOT(ctl, C_PUT_NEXT, FnBool)(ctl, (steps & 1) != 0);
      SLOT(ctl, C_PUT_PREV, FnBool)(ctl, (steps & 2) != 0);
    }
  }
  if (count) {
    npq_run(cmds, count, state, pos, dur, cast_command);
    state = player_cast_state(&pos, &dur, title, sizeof title);
    on = state >= 1 && state <= 3;
  }
  if (!on) {
    if (active) {
      active = 0;
      lastTitle[0] = 0;
      SLOT(ctl, C_PUT_STATUS, FnU32)(ctl, ST_CLOSED);
      if (upd)
        SLOT(upd, U_CLEAR, FnNone)(upd);
      if (upd)
        SLOT(upd, U_PUT_TYPE, FnU32)(upd, 2); /* (ClearAll resets it) */
    }
    lastState = state;
    return;
  }
  char sub[240], poster[512];
  player_media_info(sub, sizeof sub, poster, sizeof poster);
  if (!active || strcmp(title, lastTitle) || strcmp(sub, lastSub) || strcmp(poster, lastPoster)) {
    active = 1;
    snprintf(lastTitle, sizeof lastTitle, "%s", title);
    snprintf(lastSub, sizeof lastSub, "%s", sub);
    snprintf(lastPoster, sizeof lastPoster, "%s", poster);
    show_title(title, sub, poster);
  }
  if (state != lastState)
    SLOT(ctl, C_PUT_STATUS, FnU32)(ctl, state == 2 ? ST_PLAYING : state == 3 ? ST_PAUSED : ST_CHANGING);
  /* the timeline: told at a change, when a seek moved the film, and every 5 s while it plays */
  double expected = shownPos + (state == 2 && lastState == 2 ? (now - shownAt) / 1000.0 : 0);
  if (state != lastState || fabs(dur - shownDur) > 1 || fabs(pos - expected) > 1.5 || now - shownAt > 5000) {
    shownPos = pos;
    shownDur = dur;
    shownAt = now;
    show_timeline(pos, dur);
  }
  lastState = state;
}
