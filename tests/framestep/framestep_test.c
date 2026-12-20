/* The time a frame moves motion by (core/framestep.c): on time at 60 Hz it is exactly the period, whatever the timer's
   jitter; on a 90, 120 or 144 Hz screen that the driver waits for, motion keeps to the clock instead of running up to
   twice too fast; a slow frame moves three periods at most; a TV's idle frames every 33 ms and a phone's rests do not
   change the period. */
#include "core/framestep.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...)                     \
  do {                                    \
    if (!(c)) {                           \
      printf("FAIL line %d: ", __LINE__); \
      printf(__VA_ARGS__);                \
      printf("\n");                       \
      fails++;                            \
    }                                     \
  } while (0)

#define P60 (1000.0f / 60)

/* a repeatable jitter in -1..1 */
static float jit(int i) {
  return (float)((i * 7919) % 201 - 100) / 100.0f;
}

/* n frames of `ms` each (plus up to +-j of jitter; every `missEvery`th frame waits one refresh more), shown with the
   driver waiting for the screen when vsync: the time on the clock and the time motion moved, counted after the first
   FS_N frames (the screen's rate is being read then) */
static void run(FrameStep *f, int n, float ms, float j, int missEvery, float period, int vsync, double *clock,
                double *moved) {
  *clock = *moved = 0;
  for (int i = 0; i < n; i++) {
    float dt = ms + j * jit(i);
    if (missEvery && i % missEvery == missEvery - 1)
      dt += ms;
    float m = frame_step(f, dt, period);
    if (vsync)
      frame_step_note(f, dt, period);
    if (i >= FS_N) {
      *clock += dt;
      *moved += m;
    }
  }
}

int main(void) {
  FrameStep f;
  double clock, moved;

  /* the pacer's own 60 a second: every on-time frame is exactly one period, a long one its own time, a stall three
     periods */
  memset(&f, 0, sizeof f);
  float a = frame_step(&f, 16.0f, P60), b = frame_step(&f, 17.4f, P60), c = frame_step(&f, 40.0f, P60),
        d = frame_step(&f, 300.0f, P60);
  CHECK(a == P60 && b == P60, "60 Hz paced: %.3f %.3f, not %.3f", a, b, P60);
  CHECK(c == 40.0f, "a frame two and a half periods long: %.3f", c);
  CHECK(fabsf(d - 3 * P60) < 1e-3f, "a stall: %.3f, not three periods", d);

  /* 60 Hz with vsync and a millisecond of jitter: the same exact period every frame (motion as smooth as before) */
  memset(&f, 0, sizeof f);
  int exact = 1, changed = 0;
  for (int i = 0; i < 300; i++) {
    float dt = P60 + 1.2f * jit(i);
    if (frame_step(&f, dt, P60) != P60)
      exact = 0;
    changed += frame_step_note(&f, dt, P60);
  }
  CHECK(exact, "60 Hz with vsync: a frame was not exactly one period");
  CHECK(!changed && frame_step_period(&f, P60) == P60, "60 Hz with vsync: period %.3f", frame_step_period(&f, P60));

  /* 90, 120 and 144 Hz with vsync: motion keeps to the clock (it ran 1.3 to 1.5 times too fast) */
  static const float HZ[] = { 90, 120, 144 };
  for (int k = 0; k < 3; k++) {
    float ms = 1000.0f / HZ[k];
    memset(&f, 0, sizeof f);
    run(&f, 600, ms, 0.35f, 0, P60, 1, &clock, &moved);
    CHECK(fabs(moved / clock - 1) < 0.01, "%.0f Hz: motion moved %.3f of the clock", HZ[k], moved / clock);
    CHECK(fabsf(frame_step_period(&f, P60) - ms) < 1e-3f, "%.0f Hz: period %.3f, not %.3f", HZ[k],
          frame_step_period(&f, P60), ms);
    /* every on-time frame the same step: even motion */
    float s1 = frame_step(&f, ms + 0.3f, P60), s2 = frame_step(&f, ms - 0.3f, P60);
    CHECK(s1 == s2 && fabsf(s1 - ms) < 1e-3f, "%.0f Hz: on-time frames moved %.3f and %.3f", HZ[k], s1, s2);
  }

  /* 120 Hz where one frame in four misses a refresh (a busy page): still the clock's time */
  memset(&f, 0, sizeof f);
  run(&f, 600, 1000.0f / 120, 0.3f, 4, P60, 1, &clock, &moved);
  CHECK(fabs(moved / clock - 1) < 0.01, "120 Hz, a frame in four late: motion moved %.3f of the clock", moved / clock);

  /* the old snapping, for the record (no vsync, so nothing read from the screen): at 90 Hz every frame was 16.7 ms */
  memset(&f, 0, sizeof f);
  run(&f, 600, 1000.0f / 90, 0.35f, 0, P60, 0, &clock, &moved);
  CHECK(moved / clock > 1.4, "90 Hz frames on the pacer's 60: %.3f", moved / clock);

  /* a desktop whose pacer already has the monitor's rate (120 Hz): that period, unchanged */
  memset(&f, 0, sizeof f);
  run(&f, 200, 1000.0f / 120, 0.3f, 0, 1000.0f / 120, 1, &clock, &moved);
  CHECK(fabs(moved / clock - 1) < 0.01, "desktop at 120 Hz: motion moved %.3f of the clock", moved / clock);
  CHECK(frame_step_period(&f, 1000.0f / 120) == 1000.0f / 120, "desktop at 120 Hz: period %.3f",
        frame_step_period(&f, 1000.0f / 120));
  /* ... and when it goes idle at half that rate, the pacer's period again */
  run(&f, 200, P60, 0.3f, 0, P60, 1, &clock, &moved);
  CHECK(fabs(moved / clock - 1) < 0.01, "desktop idle at 60: motion moved %.3f of the clock", moved / clock);

  /* a TV left alone shows a frame every 33 ms: the period stays 60 Hz's, and the first frames after a key move one
     60 Hz period each, not two */
  memset(&f, 0, sizeof f);
  run(&f, 200, 33.3f, 0.5f, 0, P60, 1, &clock, &moved);
  CHECK(frame_step_period(&f, P60) == P60, "33 ms idle frames: period %.3f", frame_step_period(&f, P60));
  float w = frame_step(&f, P60 + 0.2f, P60);
  CHECK(w == P60, "the first frame after the idle: %.3f", w);

  /* a 120 Hz phone at rest (a frame every 500 ms, a minute of it): the screen's rate is kept, so the first flick after
     it moves by the clock at once */
  memset(&f, 0, sizeof f);
  run(&f, 100, 1000.0f / 120, 0.3f, 0, P60, 1, &clock, &moved);
  for (int i = 0; i < 120; i++)
    frame_step_note(&f, 500.0f, P60);
  CHECK(fabsf(frame_step_period(&f, P60) - 1000.0f / 120) < 1e-3f, "120 Hz after a rest: period %.3f",
        frame_step_period(&f, P60));
  float r = frame_step(&f, 500.0f, P60);
  CHECK(fabsf(r - 3 * P60) < 1e-3f, "the frame that ends a rest: %.3f, not three periods", r);

  /* a screen that drops from 120 to 60 Hz (a phone saving power): its frames snap to 60 Hz's period again */
  memset(&f, 0, sizeof f);
  run(&f, 100, 1000.0f / 120, 0.3f, 0, P60, 1, &clock, &moved);
  run(&f, 200, P60, 0.8f, 0, P60, 1, &clock, &moved);
  CHECK(frame_step_period(&f, P60) == P60, "120 then 60 Hz: period %.3f", frame_step_period(&f, P60));
  CHECK(fabs(moved / clock - 1) < 0.01, "120 then 60 Hz: motion moved %.3f of the clock", moved / clock);

  if (fails) {
    printf("%d failed\n", fails);
    return 1;
  }
  printf("framestep: all passed\n");
  return 0;
}
