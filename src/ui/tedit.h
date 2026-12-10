/* Editing a typed line of text with a caret and a selection: the commands a keyboard has (the arrows, Option and
   Command with them, Home and End, Delete, Select All, Cut, Copy, Paste), on a UTF-8 buffer the screen owns. The
   screen keeps a TEdit beside the buffer, draws the caret and the selection from tedit_span(), and hands the platform's
   edit commands (app_edit, core/app.h) to tedit_cmd(). */
#ifndef SB_TEDIT_H
#define SB_TEDIT_H
typedef struct {
  int caret, anchor; /* byte offsets; a selection lies between them when they differ */
  int len; /* the buffer's length when this last looked (a change from outside puts the caret at the end) */
} TEdit;
enum { /* a command; add TE_SEL to move the caret and extend the selection (Shift) */
       TE_PROBE = 1, /* no change: is there a line being edited here? (the screen answers 1) */
       TE_LEFT,
       TE_RIGHT,
       TE_WORD_L,
       TE_WORD_R,
       TE_HOME,
       TE_END,
       TE_BACKSPACE,
       TE_DELETE,
       TE_DEL_WORD, /* Option+Backspace */
       TE_DEL_LINE, /* Command+Backspace: from the caret to the start */
       TE_SELALL,
       TE_COPY,
       TE_CUT,
       TE_PASTE,
       TE_SEL = 0x100
};
/* the caret at the end, nothing selected; call it when the line starts to be edited. Also keeps the caret valid when
   the screen changed the text itself (a longer or shorter buffer than last time puts it at the end) */
void tedit_sync(TEdit *t, const char *buf);
/* what to do for cmd on buf (at most max bytes of text). 1 = done. secret: Copy and Cut put nothing on the clipboard
   (a password) */
int tedit_cmd(TEdit *t, char *buf, int max, int cmd, int secret);
/* typed text replaces the selection, else goes in at the caret; control characters are dropped; what does not fit is
   left out. Returns 1 when something went in */
int tedit_insert(TEdit *t, char *buf, int max, const char *s);
/* the selected bytes [a, b) of buf, a == b when there is no selection */
void tedit_span(const TEdit *t, int *a, int *b);
/* the clipboard's first line, without control characters, into out; 1 when there is some. SB_CLIPBOARD stands in for
   the clipboard in tests */
int tedit_clipboard(char *out, int cap);
#endif
