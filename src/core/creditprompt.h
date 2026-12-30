#ifndef SB_CREDITPROMPT_H
#define SB_CREDITPROMPT_H

/* Leave the ten-second autoplay countdown room to finish. A previous
   episode's credits are only an estimate, never a marker for this file. */
static inline double episode_credit_lead(double learned) {
  return learned > 10 && learned < 15 ? learned : 15;
}

static inline int credit_prompt_due(double duration, double position, int next, int marked, double start) {
  if (marked)
    return position >= start;
  double left = duration - position;
  return duration > 600 && left > 2 && left <= (next ? episode_credit_lead(0) : 90);
}
/* An episode is over once its credits have started, where a source says when (credits > 0), or by the part of it that
   is gone (the caller's rule). A film waits for that part: more of them have scenes after the credits. */
static inline int episode_over(int episode, double position, double credits, int atEnd) {
  return atEnd || (episode && credits > 0 && position >= credits);
}
#endif
