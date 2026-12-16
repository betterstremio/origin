/* The system's media commands (nowplaying_apple.m), kept in the order they arrive. The system calls its handlers on a
   thread of its own: they only note a command here, and the app thread takes and runs them with nowplaying_tick. */
#ifndef SB_NOWPLAYING_QUEUE_H
#define SB_NOWPLAYING_QUEUE_H
typedef enum { NPQ_PLAY, NPQ_PAUSE, NPQ_TOGGLE, NPQ_SKIP_BACK, NPQ_SKIP_FWD, NPQ_SEEK, NPQ_NEXT, NPQ_PREV } NpqKind;
typedef struct {
  NpqKind kind;
  double position; /* NPQ_SEEK: where to, in seconds */
} NpqCommand;
#define NPQ_SIZE 32
#define NPQ_SKIP_S 10.0
/* any thread: 1 when the command is kept, 0 when it is refused (not accepting, or the queue is full) */
int npq_note(NpqKind kind, double position);
/* app thread: the commands noted so far, oldest first (up to NPQ_SIZE), when `allow`; with `allow` off every command is
   dropped and no more are kept until it is on again, so none noted before is ever run for the player that comes back.
   Without a seekable timeline, discard queued skips and seeks and refuse new ones. */
unsigned npq_take(NpqCommand out[NPQ_SIZE], int allow, int seekable);
/* app thread: runs `count` commands in order as the player's own commands (player_cast: 1 pause, 2 play, 3 seek to
   pos, 5 the next episode, 6 the one before), from the film's `state` (3: paused), position and length; `cast` is
   called once per command, and the commands after an episode change are dropped (they were meant for the one before) */
void npq_run(const NpqCommand *cmds, unsigned count, int state, double pos, double dur,
             void (*cast)(int cmd, double pos));
#endif
