/* The code card: a card over the page with a QR to open on the phone (the TMDB key page, the Trakt id page, an
   addon's outside link). Any key or click closes it. When the phone did what the card was for (the code was
   opened, a key arrived) it shows a tick and goes away by itself. It is an overlay (app_overlay): keys go
   to it first. */
#ifndef SB_QRCARD_H
#define SB_QRCARD_H

typedef struct {
  const char *title, *sub; /* already translated */
  const char *url; /* what the code opens; NULL or "" = no network address (the card says so) */
  int (*check)(void *ud); /* asked every 1.5 s: 1 = done (the tick); NULL = never */
  const char *doneTitle, *doneSub; /* the tick's words (doneSub may be NULL) */
  float doneHold; /* seconds the tick stays before the card goes */
  void (*onClose)(void *ud); /* once it is closed, however that happened */
  void (*onClosing)(void *ud); /* when closing begins */
  int (*paste)(void *ud); /* desktop (SB_WINDOWED): the card takes the key from the clipboard instead of showing a code
                             (Enter, Ctrl+V or its button); 1 = being checked (check() is asked more often) */
  const char *link; /* desktop: where to get a key, opened in the browser from the card */
  void *ud;
} QrCardOpts;

void qrcard_show(const QrCardOpts *o);
void qrcard_close(void);
void qrcard_note(const char *msg); /* desktop: a line under the paste button, how the paste went */

void qrcard_done_says(const char *title, const char *sub); /* (from check) other words for the tick */
int qrcard_iptv_up(void); /* the playlist card is open: it says that a playlist came in */

/* the ready-made cards */
/* Settings > Language > Titles and descriptions: the TMDB key page; onClose(hasKey, ud) once it is closed */
void qrcard_show_tmdb(void (*onClose)(int hasKey, void *ud), void *ud);
/* Settings > Keys > Ratings and reviews: the Trakt client id page */
void qrcard_show_trakt(void (*onClose)(int hasKey, void *ud), void *ud);
/* Settings > Keys > Live TV playlists: the page for an M3U link or an Xtream login; onClose(added, ud) once it is
 * closed */
void qrcard_show_iptv(void (*onClose)(int added, void *ud), void *ud);
#endif
