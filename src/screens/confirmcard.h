#ifndef SB_CONFIRMCARD_H
#define SB_CONFIRMCARD_H
#include "core/app.h"
extern Screen confirmCard;
typedef void (*ConfirmCb)(int yes, void *ud);
/* a question before something with a cost: OK says yes, Back says no (a click on either words, or outside the card for
 * no). The strings are copied */
void confirm_show(const char *title, const char *body, const char *yes, const char *no, ConfirmCb cb, void *ud);
/* right after confirm_show, for a card that comes up by itself after a wait (an answer from the network): its yes is
 * dim and not taken for the first seconds, as an OK pressed again meanwhile was not meant for it */
void confirm_yes_after(double seconds);
/* a text to read, in pages of up to 12 lines (Up/Down or Left/Right turn them; the card is as tall as the first page
 * needs): OK or Back closes it. The strings are copied */
void info_show(const char *title, const char *body, const char *close);
#endif
