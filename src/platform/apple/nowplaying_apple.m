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
#include <pthread.h>
#include <string.h>

typedef enum { CMD_PLAY, CMD_PAUSE, CMD_TOGGLE, CMD_SKIP_BACK, CMD_SKIP_FWD, CMD_SEEK } CommandKind;
typedef struct { CommandKind kind; double position; } Command;
#define SKIP_S 10.0
#define QUEUE_SIZE 32

static pthread_mutex_t commandMu = PTHREAD_MUTEX_INITIALIZER;
static Command queued[QUEUE_SIZE];
static unsigned queueCount;
static int accepting;
static int started;

static MPRemoteCommandHandlerStatus note(CommandKind kind, double position) {
  pthread_mutex_lock(&commandMu);
  int ok = accepting && queueCount < QUEUE_SIZE;
  if (ok)
    queued[queueCount++] = (Command){ kind, position };
  pthread_mutex_unlock(&commandMu);
  return ok ? MPRemoteCommandHandlerStatusSuccess : MPRemoteCommandHandlerStatusCommandFailed;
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
    return note(CMD_PLAY, 0);
  }];
  [c.pauseCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    return note(CMD_PAUSE, 0);
  }];
  [c.togglePlayPauseCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    return note(CMD_TOGGLE, 0);
  }];
  c.skipBackwardCommand.preferredIntervals = @[ @(SKIP_S) ];
  c.skipForwardCommand.preferredIntervals = @[ @(SKIP_S) ];
  [c.skipBackwardCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    return note(CMD_SKIP_BACK, 0);
  }];
  [c.skipForwardCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    return note(CMD_SKIP_FWD, 0);
  }];
  [c.changePlaybackPositionCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
    if (![e isKindOfClass:[MPChangePlaybackPositionCommandEvent class]])
      return MPRemoteCommandHandlerStatusCommandFailed;
    double position = ((MPChangePlaybackPositionCommandEvent *)e).positionTime;
    return isfinite(position) && position >= 0 ? note(CMD_SEEK, position) : MPRemoteCommandHandlerStatusCommandFailed;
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

static unsigned take_commands(Command out[QUEUE_SIZE], int allow) {
  pthread_mutex_lock(&commandMu);
  /* Drop commands from the previous foreground session before enabling the resumed player. */
  unsigned count = allow && accepting ? queueCount : 0;
  memcpy(out, queued, count * sizeof *out);
  queueCount = 0;
  accepting = allow;
  pthread_mutex_unlock(&commandMu);
  return count;
}

static void run_queued(const Command *cmds, unsigned count, int state, double pos, double dur) {
  int paused = state == 3;
  for (unsigned i = 0; i < count; i++) {
    Command c = cmds[i];
    switch (c.kind) {
    case CMD_PLAY:
    case CMD_PAUSE:
    case CMD_TOGGLE:
      paused = c.kind == CMD_TOGGLE ? !paused : c.kind == CMD_PAUSE;
      player_cast(paused ? 1 : 2, 0);
      continue;
    case CMD_SKIP_BACK:
      pos -= SKIP_S;
      break;
    case CMD_SKIP_FWD:
      pos += SKIP_S;
      break;
    case CMD_SEEK:
      pos = c.position;
      break;
    }
    if (pos < 0)
      pos = 0;
    if (dur > 1 && pos > dur - 1)
      pos = dur - 1;
    player_cast(3, pos);
  }
}

void nowplaying_tick(int away) {
  if (!started)
    return;
  static int lastState = -1, active, commandsOn;
  static char lastTitle[160];
  static double shownPos, shownDur;
  static Uint32 shownAt;
  double pos, dur;
  char title[160];
  int state = player_cast_state(&pos, &dur, title, sizeof title);
  int on = state >= 1 && state <= 3; /* loading, playing, paused */
  int allow = on && !away;
  Command cmds[QUEUE_SIZE];
  unsigned count = take_commands(cmds, allow);
  if (allow != commandsOn) {
    commandsOn = allow;
    commands_enable(allow);
  }
  if (count) {
    run_queued(cmds, count, state, pos, dur);
    state = player_cast_state(&pos, &dur, title, sizeof title);
    on = state >= 1 && state <= 3;
  }
  Uint32 now = SDL_GetTicks();
  if (!on) {
    if (active) {
      active = 0;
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
