/* The time a frame moves motion by. Pure logic (no SDL), times in milliseconds. The loop's clock is snapped to the
   frame period, so an on-time frame moves exactly one period (no timer jitter) and a slow one at most three periods (no
   jump). The period is the pacer's (60 a second), except where the driver waits for a screen that refreshes faster (90,
   120 or 144 Hz, most phones): there each frame took its own short time and was snapped to 16.7 ms, so motion ran up to
   twice too fast and unevenly. That refresh is read from the quicker quarter of the last frames shown (a frame that
   waits on the app is not the screen), only taken when it is one of those rates, and kept through a phone's rest (its
   frames come seldom then) until the frames say 60 Hz again. */
#ifndef SB_FRAMESTEP_H
#define SB_FRAMESTEP_H

#define FS_N 32 /* the frames the screen's refresh is read from */

typedef struct {
  float iv[FS_N];
  int n, i;
  float screen; /* a faster screen's refresh, ms (0: none seen) */
} FrameStep;

/* a frame shown, ms after the one before, with the driver waiting for the screen; period: the pacer's. 1 when the
   screen's refresh read from them changed */
int frame_step_note(FrameStep *f, float ms, float period);
/* dt: this frame's time on the clock. The time to move motion by */
float frame_step(const FrameStep *f, float dt, float period);
/* the period frames are snapped to now (the pacer's, or the faster screen's) */
float frame_step_period(const FrameStep *f, float period);

#endif
