#ifndef SB_CONFIRMCARD_H
#define SB_CONFIRMCARD_H
#include "core/app.h"
extern Screen confirmCard;
typedef void (*ConfirmCb)(int yes, void *ud); /* (0: no) */
/* a question before something with a cost: OK says yes, Back says no (a click on either words, or outside the card for
 * no). The strings are copied */
void confirm_show(const char *title, const char *body, const char *yes, const char *no, ConfirmCb cb, void *ud);
/* a phone's question with a second way to say yes: that one answers 2 */
void confirm_choice(const char *title, const char *body, const char *yes, const char *also, const char *no,
                    ConfirmCb cb, void *ud);
/* a text to read, in pages of up to 12 lines (Up/Down or Left/Right turn them; the card is as tall as the first page
 * needs): OK or Back closes it. The strings are copied */
void info_show(const char *title, const char *body, const char *close);
#endif
