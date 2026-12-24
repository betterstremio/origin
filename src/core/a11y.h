/* The system's screen reader (TalkBack on Android, VoiceOver on Apple's): the words of what has the focus are read out
   when the focus comes to it. Screens name their focused item each frame they draw it; nothing happens while no reader
   runs (the system is asked every few seconds) and on systems without one. */
#ifndef SB_A11Y_H
#define SB_A11Y_H
int a11y_on(void); /* a screen reader is running (cheap: ask before putting words together) */
void a11y_focus(const char *words); /* this frame, the focus is on these words */
void a11y_tick(void); /* once a drawn frame, before it: words that held the focus a moment are read out, once */
#endif
