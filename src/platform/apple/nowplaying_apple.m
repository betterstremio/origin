/* Now Playing and the system's media commands (nowplaying.h). The player is only read and driven through the calls a
   phone's remote uses (player_cast_state, player_cast): this file holds no state of the film. The system calls the
   command handlers on a thread of its own: they only note the command, and nowplaying_tick runs it on the app thread. */
#import <MediaPlayer/MediaPlayer.h>
#import <TargetConditionals.h>
#if TARGET_OS_IPHONE
#import <AVFoundation/AVFoundation.h>
#endif
#include "platform/apple/nowplaying.h"
#include "screens/player.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <stdatomic.h>
#include <string.h>

enum { CMD_PLAY = 1, CMD_PAUSE = 2, CMD_TOGGLE = 4, CMD_SKIP_BACK = 8, CMD_SKIP_FWD = 16, CMD_SEEK = 32 };
#define SKIP_S 10.0

static _Atomic unsigned queued;
static _Atomic long seekMs;
static int started;

static MPRemoteCommandHandlerStatus note(unsigned bit) {
  atomic_fetch_or(&queued, bit);
  return MPRemoteCommandHandlerStatusSuccess;
}

static void audio_session(int on) {
#if TARGET_OS_IPHONE
  /* the film's sound is not silenced by a phone's ring switch, and it is the session Now Playing follows */
  AVAudioSession *s = [AVAudioSession sharedInstance];
  NSError *err = nil;
  if (on) {
    [s setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeMoviePlayback options:0 error:&err];
    [s setActive:YES error:&err];
  } else
    [s setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:&err]; /* (busy: kept) */
#else
  (void)on;
#endif
}

void nowplaying_init(void) {
  if (started)
    return;
  started = 1;
  SDL_SetHint(SDL_HINT_AUDIO_CATEGORY, "playback"); /* (SDL's own sounds, when its audio device opens again) */
#if TARGET_OS_IPHONE
  AVAudioSession *s = [AVAudioSession sharedInstance];
  /* (not active yet: music goes on until a film plays) */
  [s setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeMoviePlayback options:0 error:nil];
#endif
  MPRemoteCommandCenter *c = [MPRemoteCommandCenter sharedCommandCenter];
  [c.playCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    return note(CMD_PLAY);
  }];
  [c.pauseCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    return note(CMD_PAUSE);
  }];
  [c.togglePlayPauseCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    return note(CMD_TOGGLE);
  }];
  c.skipBackwardCommand.preferredIntervals = @[ @(SKIP_S) ];
  c.skipForwardCommand.preferredIntervals = @[ @(SKIP_S) ];
  [c.skipBackwardCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    return note(CMD_SKIP_BACK);
  }];
  [c.skipForwardCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    return note(CMD_SKIP_FWD);
  }];
  [c.changePlaybackPositionCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    if (![e isKindOfClass:[MPChangePlaybackPositionCommandEvent class]])
      return MPRemoteCommandHandlerStatusCommandFailed;
    atomic_store(&seekMs, (long)(((MPChangePlaybackPositionCommandEvent *)e).positionTime * 1000.0));
    return note(CMD_SEEK);
  }];
  /* off until a film plays; the ones this app has no use for are never on */
  c.nextTrackCommand.enabled = c.previousTrackCommand.enabled = c.stopCommand.enabled = NO;
  c.seekForwardCommand.enabled = c.seekBackwardCommand.enabled = c.changePlaybackRateCommand.enabled = NO;
  c.playCommand.enabled = c.pauseCommand.enabled = c.togglePlayPauseCommand.enabled = NO;
  c.skipBackwardCommand.enabled = c.skipForwardCommand.enabled = c.changePlaybackPositionCommand.enabled = NO;
}

static void commands_enable(int on) {
  MPRemoteCommandCenter *c = [MPRemoteCommandCenter sharedCommandCenter];
  c.playCommand.enabled = c.pauseCommand.enabled = c.togglePlayPauseCommand.enabled = on;
  c.skipBackwardCommand.enabled = c.skipForwardCommand.enabled = c.changePlaybackPositionCommand.enabled = on;
}

static void run_queued(int state, double pos, double dur) {
  unsigned q = atomic_exchange(&queued, 0);
  if (!q || state < 1)
    return; /* no film: nothing to do (the system had it switched off, a command in flight is dropped) */
  if (q & CMD_TOGGLE)
    player_cast(state == 3 ? 2 : 1, 0);
  else if (q & CMD_PLAY)
    player_cast(2, 0);
  else if (q & CMD_PAUSE)
    player_cast(1, 0);
  double to = -1;
  if (q & CMD_SEEK)
    to = atomic_load(&seekMs) / 1000.0;
  else if (q & CMD_SKIP_BACK)
    to = pos - SKIP_S;
  else if (q & CMD_SKIP_FWD)
    to = pos + SKIP_S;
  if (to >= 0 || (q & CMD_SKIP_BACK)) {
    if (to < 0)
      to = 0;
    if (dur > 1 && to > dur - 1)
      to = dur - 1;
    player_cast(3, to);
  }
}

void nowplaying_tick(void) {
  if (!started)
    return;
  static int lastState = -1, active;
  static char lastTitle[160];
  static double shownPos, shownDur;
  static Uint32 shownAt;
  double pos, dur;
  char title[160];
  int state = player_cast_state(&pos, &dur, title, sizeof title);
  if (atomic_load(&queued)) {
    run_queued(state, pos, dur);
    state = player_cast_state(&pos, &dur, title, sizeof title); /* (a command changes what is told) */
  }
  int on = state >= 1 && state <= 3; /* loading, playing, paused: the others (ended, failed, none) tell nothing */
  Uint32 now = SDL_GetTicks();
  if (!on) {
    if (active) {
      active = 0;
      commands_enable(0);
      [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo = nil;
      [MPNowPlayingInfoCenter defaultCenter].playbackState = MPNowPlayingPlaybackStateStopped;
      audio_session(0);
    }
    lastState = state;
    return;
  }
  /* a change is told at once; a film that plays only drifts from what the system extrapolates, so it is told again when
     a seek moved it, or now and then */
  double expected = shownPos + (state == 2 && lastState == 2 ? (now - shownAt) / 1000.0 : 0);
  int changed = !active || state != lastState || strcmp(title, lastTitle) || fabs(dur - shownDur) > 1 ||
                fabs(pos - expected) > 1.5 || now - shownAt > 30000;
  lastState = state;
  if (!changed)
    return;
  if (!active) {
    active = 1;
    commands_enable(1);
    audio_session(1);
  }
  snprintf(lastTitle, sizeof lastTitle, "%s", title);
  shownPos = pos;
  shownDur = dur;
  shownAt = now;
  NSMutableDictionary *d = [NSMutableDictionary dictionary];
  d[MPMediaItemPropertyTitle] = [NSString stringWithUTF8String:title[0] ? title : "Origin"] ?: @"Origin";
  d[MPNowPlayingInfoPropertyMediaType] = @(MPNowPlayingInfoMediaTypeVideo);
  d[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(pos);
  d[MPNowPlayingInfoPropertyPlaybackRate] = @(state == 2 ? 1.0 : 0.0);
  d[MPNowPlayingInfoPropertyDefaultPlaybackRate] = @(1.0);
  if (dur > 0)
    d[MPMediaItemPropertyPlaybackDuration] = @(dur);
  [MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo = d;
  [MPNowPlayingInfoCenter defaultCenter].playbackState =
      state == 2 ? MPNowPlayingPlaybackStatePlaying : MPNowPlayingPlaybackStatePaused;
}
