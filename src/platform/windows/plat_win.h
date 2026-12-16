/* What the Windows platform files share between themselves (not part of plat.h). */
#ifndef SB_PLAT_WIN_H
#define SB_PLAT_WIN_H
void *plat_win_hwnd(void); /* the app's top-level window (HWND), once SDL has made it */
/* smtc_win.c: a media key the window got (0 play/pause, 1 next, 2 previous, 3 forward, 4 back), pressed or let go;
   1 when the system's media controls brought the same press a moment ago and this one must be dropped */
int win_media_key_seen(int cls, int down);
#endif
