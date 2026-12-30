/* The screen reader on a phone or a tablet (VoiceOver): there is no focus to follow there (core/a11y.h does that on a
   TV and a desktop), the finger goes over the glass and the reader asks what lies under it. While a reader runs, each
   frame notes the words and icons it draws and what a finger can land on (core/hit.h); from these comes the list of
   what is on the screen, in reading order, that the system's reader walks through. Screens need to say nothing for a
   button with its word on it; a poster without words, a control the player draws itself and what is chosen are told
   with the calls below. With no reader running nothing is noted. */
#ifndef SB_READER_H
#define SB_READER_H
#include "core/hit.h"
enum {
  READ_BUTTON = 1, /* a double tap does something */
  READ_ON = 2, /* the chosen one of several, or a switch that is on */
  READ_HOLD = 4, /* a finger held on it does something else */
  READ_ADJUST = 8, /* a value moved up and down (the film's bar) */
  READ_FIELD = 16 /* a text field */
};
typedef struct {
  unsigned id; /* the same thing keeps its number from one frame to the next, moved or not */
  int flags;
  float x, y, w, h; /* layout units, as it is seen */
  float tx, ty; /* where a finger reaches it */
  char label[400];
  HitFn act, focus; /* its target, NULL for words alone and the player's own controls */
  int a, b;
} ReadItem;

int reader_on(void); /* a finger's screen, and a reader runs */
void reader_begin(void); /* around a drawn frame */
void reader_end(void);
void reader_tick(void); /* before a frame: what the person did with the reader is done */
/* the last target registered (core/hit.h): its name, when no words are drawn in it; that it is the chosen one */
void reader_name(const char *name);
void reader_chosen(int on);
/* a sign that stands for words (a switch: On), read as if they were drawn there */
void reader_word(const char *words, float x, float y, float w, float h);
/* a control that is no target of core/hit.h (the player reads the finger itself), in the current transform */
void reader_item(float x, float y, float w, float h, const char *label, int flags);
void reader_adjust(void (*fn)(int dir)); /* what moves the READ_ADJUST item of this frame, 1 up, -1 down */
void reader_say(const char *words); /* a message that comes by itself: read out at once */
void reader_words_tap(void); /* this frame, words alone can be tapped too (a tray whose rows are no targets) */

void reader_alone(void); /* what was noted so far this frame lies under something that takes every tap: not read */
void reader_hush(int on); /* what is drawn now is not noted (a message over the page: reader_say has said it) */

/* ---- for the platform's side (any thread but reader_do: the list is copied under a lock) ---- */
int reader_items(ReadItem *out, int cap);
int reader_film(void); /* a film is open */
enum { READ_DO_TAP, READ_DO_HOLD, READ_DO_UP, READ_DO_DOWN, READ_DO_BACK, READ_DO_PLAY, READ_DO_SEEN, READ_DO_SCROLL };
/* what the person did with the reader, done before the next frame: id is the item's (0 for back, play and scroll);
   READ_DO_SEEN: the reader came to it, and a list brings it in from its edge; READ_DO_SCROLL: a page on, dir 0 down,
   1 up, 2 to the right, 3 to the left */
void reader_do(int what, unsigned id, int dir);
void reader_do_named(int what, const char *label); /* the same by the words' start (scripts on the desktop) */
#endif
