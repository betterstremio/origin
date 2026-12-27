/* The system's screen reader (TalkBack on Android, VoiceOver on Apple's): the words of what has the focus are read out
   when the focus comes to it. Screens name their focused item each frame they draw it; nothing happens while no reader
   runs (the system is asked every few seconds) and on systems without one. A page is drawn from the bottom up, so the
   last name of a frame is the one on top: a page's own card first, then the menu's row over it. To hear it without a
   device: SB_READER=1 in the desktop build writes the words to the log. */
#ifndef SB_A11Y_H
#define SB_A11Y_H
int a11y_on(void); /* a screen reader is running (cheap: ask before putting words together) */
void a11y_focus(const char *words); /* this frame, the focus is on these words */
void a11y_item(const char *first, ...); /* the same from several parts, NULL after the last; empty ones are left out */
/* this frame, the focus is inside this (a row, a list, a card's question): read before the item when it changes */
void a11y_in(const char *name);
void a11y_say(const char *words); /* a message, not the focus: read once, before the focus if that changes too */
/* a line of the page that is not the focus (an error, "Searching…", "Nothing found"), named each frame it is drawn:
   read when it comes and when it changes */
void a11y_note(const char *words);
void a11y_cover(void); /* something is drawn over all that was named so far this frame: those names do not count */
void a11y_hush(int on); /* 1 ... 0 around a page drawn for its picture only (a sheet's glass, a page leaving) */
void a11y_spell(const char *code, char *out, int cap); /* "ATGP" as "A T G P", so that it is read letter by letter */
void a11y_tick(void); /* once a drawn frame, before it: words that held the focus a moment are read out, once */
#endif
