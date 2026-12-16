#include "platform/apple/nowplaying_queue.h"
#include <pthread.h>

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static NpqCommand queued[NPQ_SIZE];
static unsigned queueCount;
static int accepting, seeking;

static int needs_timeline(NpqKind kind) {
  return kind == NPQ_SKIP_BACK || kind == NPQ_SKIP_FWD || kind == NPQ_SEEK;
}

int npq_note(NpqKind kind, double position) {
  pthread_mutex_lock(&mu);
  int ok = accepting && (seeking || !needs_timeline(kind)) && queueCount < NPQ_SIZE;
  if (ok)
    queued[queueCount++] = (NpqCommand){ kind, position };
  pthread_mutex_unlock(&mu);
  return ok;
}

unsigned npq_take(NpqCommand out[NPQ_SIZE], int allow, int seekable) {
  pthread_mutex_lock(&mu);
  unsigned count = 0;
  if (allow)
    for (unsigned i = 0; i < queueCount; i++)
      if (seekable || !needs_timeline(queued[i].kind))
        out[count++] = queued[i];
  seeking = seekable;
  queueCount = 0;
  accepting = allow;
  pthread_mutex_unlock(&mu);
  return count;
}

void npq_run(const NpqCommand *cmds, unsigned count, int state, double pos, double dur,
             void (*cast)(int cmd, double pos)) {
  int paused = state == 3;
  for (unsigned i = 0; i < count; i++) {
    NpqCommand c = cmds[i];
    switch (c.kind) {
    case NPQ_PLAY:
    case NPQ_PAUSE:
    case NPQ_TOGGLE:
      paused = c.kind == NPQ_TOGGLE ? !paused : c.kind == NPQ_PAUSE;
      cast(paused ? 1 : 2, 0);
      continue;
    case NPQ_SKIP_BACK:
      pos -= NPQ_SKIP_S;
      break;
    case NPQ_SKIP_FWD:
      pos += NPQ_SKIP_S;
      break;
    case NPQ_SEEK:
      pos = c.position;
      break;
    case NPQ_NEXT:
    case NPQ_PREV:
      cast(c.kind == NPQ_NEXT ? 5 : 6, 0);
      return;
    }
    if (pos < 0)
      pos = 0;
    if (dur > 1 && pos > dur - 1)
      pos = dur - 1;
    cast(3, pos);
  }
}
