/* Alternate audio on a Samsung TV: a second native player (audio only, no display) opened on another source for the same
   title, kept in step with the picture's player, its sound replacing the original's once it plays in step. Everything
   here runs on the video worker thread, except the entry points of alternate_audio.h and the player callbacks. The TV's
   player and the clock are reached through alternate_audio_worker.h, so tests/tizen-alt runs it against a mock. */
#include "alternate_audio.h"
#include "alternate_audio_worker.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PS_IDLE = 1, PS_READY, PS_PLAYING, PS_PAUSED }; /* (the player's states, as in video_tizen.c) */
enum { ST_AUDIO = 1 };
enum { DRIFT_MS = 800, SYNC_MIN_S = 3, SYNC_MAX_S = 30 };

static AltPlayerOps O;
static AltHost H;
static pthread_mutex_t altMu = PTHREAD_MUTEX_INITIALIZER;
/* Only the worker touches the secondary handle. The app's thread replaces the pending URL under altMu. */
static char altUrl[4096];
static int altRequestedVolume, altResolving;
static atomic_uint altGen, altReady, altFailed, altSeekDone;
static atomic_int altStatus, altDelay, altResync;
static void *altPlayer;
static unsigned altWorkerGen, altPrimaryGen;
static atomic_int altPrimarySeekDone;
static atomic_uint altEnded;
static int altVolume, altMuted, altSeeking;
static double altDeadline, altLastSync, altPrimarySeekUntil;
static int altDriftGap = SYNC_MIN_S; /* seconds the drift check waits after its last resync (grows while it does not help) */

void alt_init(const AltPlayerOps *ops, const AltHost *host) {
  O = *ops;
  H = *host;
}
int tizen_audio_source_available(void) {
  return O.set_audio_only && O.set_volume && O.get_play_position && O.set_play_position && O.get_state && O.pause &&
         O.stop && O.get_track_count && O.create && O.destroy && O.set_uri && O.prepare_async && O.start;
}
int tizen_audio_source_status(void) {
  return atomic_load(&altStatus);
}
int tizen_audio_source_failed(void) {
  int failed = -1;
  return atomic_compare_exchange_strong(&altStatus, &failed, 0);
}
void tizen_audio_source_sync(int delayMs) {
  atomic_store(&altDelay, delayMs);
  atomic_store(&altResync, 1);
}
int alt_request(const char *url, int volume) {
  if (strlen(url) >= sizeof altUrl)
    return 0;
  pthread_mutex_lock(&altMu);
  snprintf(altUrl, sizeof altUrl, "%s", url);
  altRequestedVolume = volume;
  atomic_store(&altStatus, 1);
  unsigned gen = atomic_fetch_add(&altGen, 1) + 1;
  altResolving = H.resolve ? H.resolve(url, (int)gen) : 0;
  pthread_mutex_unlock(&altMu);
  H.wake();
  return 1;
}
void tizen_audio_source_stop(void) {
  pthread_mutex_lock(&altMu);
  altUrl[0] = 0;
  altResolving = 0;
  atomic_store(&altStatus, 0);
  atomic_fetch_add(&altGen, 1);
  pthread_mutex_unlock(&altMu);
  if (H.wake) /* (alt_init runs only once the player library loaded) */
    H.wake();
}
void alt_source_resolved(int gen, const char *url) {
  pthread_mutex_lock(&altMu);
  if (atomic_load(&altGen) == (unsigned)gen) {
    snprintf(altUrl, sizeof altUrl, "%s", url);
    altResolving = 0;
  }
  pthread_mutex_unlock(&altMu);
  H.wake();
}

static void alt_prepared(void *ud) {
  unsigned gen = (unsigned)(uintptr_t)ud;
  if (gen == atomic_load(&altGen))
    atomic_store(&altReady, gen);
}
static void alt_error(int code, void *ud) {
  unsigned gen = (unsigned)(uintptr_t)ud;
  if (gen == atomic_load(&altGen)) {
    fprintf(stderr, "[video-tizen] alternate audio error %d\n", code);
    atomic_store(&altFailed, gen);
  }
}
static void alt_ended(void *ud) { /* a shorter alternate stream that played to its end: back to the original, no failure */
  unsigned gen = (unsigned)(uintptr_t)ud;
  if (gen == atomic_load(&altGen))
    atomic_store(&altEnded, gen);
}
static void alt_seek_done(void *ud) {
  unsigned gen = (unsigned)(uintptr_t)ud;
  if (gen == atomic_load(&altGen))
    atomic_store(&altSeekDone, gen);
}
static void alt_set_volume(void *handle, int value) {
  if (handle)
    O.set_volume(handle, value / 100.0f, value / 100.0f);
}
static void alt_close(void *primary) {
  if (altMuted) {
    alt_set_volume(altPlayer, 0);
    alt_set_volume(primary, altVolume);
  }
  if (altPlayer) {
    int state = 0;
    O.get_state(altPlayer, &state);
    if (state == PS_PLAYING || state == PS_PAUSED)
      O.stop(altPlayer);
    if (state >= PS_READY && O.unprepare)
      O.unprepare(altPlayer);
    O.destroy(altPlayer);
    altPlayer = NULL;
  }
  altMuted = altSeeking = 0;
}
static void alt_abort(void *primary) {
  alt_close(primary);
  pthread_mutex_lock(&altMu);
  if (atomic_load(&altGen) == altWorkerGen)
    atomic_store(&altStatus, -1);
  pthread_mutex_unlock(&altMu);
}

void alt_update(void *primary, unsigned primaryGen, int state, int position, int playing) {
  unsigned gen = atomic_load(&altGen);
  if (gen != altWorkerGen) {
    alt_close(primary);
    char url[sizeof altUrl];
    pthread_mutex_lock(&altMu);
    gen = atomic_load(&altGen);
    if (altResolving) {
      pthread_mutex_unlock(&altMu);
      return;
    }
    snprintf(url, sizeof url, "%s", altUrl);
    altVolume = altRequestedVolume;
    pthread_mutex_unlock(&altMu);
    altWorkerGen = gen;
    altPrimaryGen = primaryGen;
    if (!primary || !*url)
      return;
    /* Without a display the native player processes only audio. Audio-only mode is valid once READY. */
    void *token = (void *)(uintptr_t)gen;
    if (O.create(&altPlayer) || !altPlayer || O.set_uri(altPlayer, url) ||
        (O.set_error_cb && O.set_error_cb(altPlayer, alt_error, token)) ||
        (O.set_completed_cb && O.set_completed_cb(altPlayer, alt_ended, token)) ||
        O.prepare_async(altPlayer, alt_prepared, token)) {
      alt_abort(primary);
      return;
    }
    altDeadline = H.now() + 15;
    altLastSync = 0;
    altDriftGap = SYNC_MIN_S;
    return;
  }
  if (!altPlayer || altPrimaryGen != primaryGen)
    return;
  double now = H.now();
  int running = state == PS_PLAYING && playing && position >= 0;
  int waitingForPrimary = altPrimarySeekUntil > now && !atomic_load(&altPrimarySeekDone);
  if (altSeeking && (!running || waitingForPrimary))
    altDeadline = now + 8;
  if (atomic_load(&altEnded) == gen) {
    alt_close(primary);
    pthread_mutex_lock(&altMu);
    if (atomic_load(&altGen) == gen)
      atomic_store(&altStatus, 0);
    pthread_mutex_unlock(&altMu);
    return;
  }
  if (atomic_load(&altFailed) == gen || (altDeadline > 0 && now > altDeadline)) {
    alt_abort(primary);
    return;
  }
  if (atomic_exchange(&altReady, 0) == gen) {
    int tracks = 0;
    if (O.set_audio_only(altPlayer, true) || O.get_track_count(altPlayer, ST_AUDIO, &tracks) || tracks < 1 ||
        O.set_volume(altPlayer, 0, 0)) {
      alt_abort(primary);
      return;
    }
    altDeadline = 0;
    atomic_store(&altResync, 1);
  }
  if (altDeadline > 0 && !altSeeking)
    return;
  int altState = 0;
  if (O.get_state(altPlayer, &altState)) {
    alt_abort(primary);
    return;
  }
  if (!running && altState == PS_PLAYING) {
    O.pause(altPlayer);
    atomic_store(&altResync, 1);
  }
  if (!running)
    return;
  if (altPrimarySeekUntil > 0) {
    if (waitingForPrimary)
      return; /* the asynchronous primary seek is still reporting its old position */
    altPrimarySeekUntil = 0;
    atomic_store(&altResync, 1);
  }

  int target = position - atomic_load(&altDelay), actual = 0;
  if (target < 0)
    target = 0;
  int read = O.get_play_position(altPlayer, &actual) == 0;
  if (altSeeking && (atomic_exchange(&altSeekDone, 0) == gen || (read && abs(target - actual) < 500))) {
    altSeeking = 0;
    altDeadline = 0;
    if (altMuted && !atomic_load(&altResync))
      alt_set_volume(altPlayer, altVolume);
  }
  if (altSeeking)
    return;
  int sync = atomic_exchange(&altResync, 0);
  int drifted = read && abs(target - actual) > DRIFT_MS;
  if (!drifted)
    altDriftGap = SYNC_MIN_S; /* in step: the next drift is a new one */
  if (sync || (drifted && now - altLastSync > altDriftGap)) {
    /* The seek is not accurate (the player may land on the keyframe before the target), so a source whose landing spot
       stays further than DRIFT_MS from the picture would be sought again every few seconds, the sound muted each time.
       Each drift resync that does not bring it into step doubles the wait before the next, up to SYNC_MAX_S. A resync
       the user or a seek asked for always goes at once. */
    if (!sync) {
      altDriftGap *= 2;
      if (altDriftGap > SYNC_MAX_S)
        altDriftGap = SYNC_MAX_S;
    } else
      altDriftGap = SYNC_MIN_S;
    altLastSync = now;
    atomic_store(&altSeekDone, 0); /* (exact seek only when asked for; drift correction stays on keyframes) */
    if (altMuted)
      alt_set_volume(altPlayer, 0);
    if (O.set_play_position(altPlayer, target, sync != 0, alt_seek_done, (void *)(uintptr_t)gen)) {
      alt_abort(primary);
      return;
    }
    altSeeking = 1;
    altDeadline = now + 8;
    return;
  }
  if (altState != PS_PLAYING && O.start(altPlayer)) {
    alt_abort(primary);
    return;
  }
  if (!altMuted) {
    if (O.set_volume(primary, 0, 0) || O.set_volume(altPlayer, altVolume / 100.0f, altVolume / 100.0f)) {
      alt_set_volume(primary, altVolume);
      alt_abort(primary);
      return;
    }
    altMuted = 1;
    pthread_mutex_lock(&altMu);
    if (atomic_load(&altGen) == gen)
      atomic_store(&altStatus, 2);
    pthread_mutex_unlock(&altMu);
  }
}
void alt_primary_dropped(void *primary) {
  alt_close(primary);
  altPrimarySeekUntil = 0;
}
void alt_primary_paused(void) {
  if (altPlayer && altMuted) {
    O.pause(altPlayer);
    atomic_store(&altResync, 1);
  }
}
void alt_primary_seek_begin(void) {
  atomic_store(&altPrimarySeekDone, 0);
}
void alt_primary_seek_issued(void) {
  if (atomic_load(&altStatus) > 0) {
    altPrimarySeekUntil = H.now() + 10;
    if (altMuted)
      alt_set_volume(altPlayer, 0);
  }
}
void alt_primary_seek_done(void) {
  atomic_store(&altPrimarySeekDone, 1);
}
void alt_volume(void *primary, int value) {
  altVolume = value;
  alt_set_volume(altMuted ? altPlayer : primary, altMuted && (altSeeking || altPrimarySeekUntil > 0) ? 0 : value);
}
