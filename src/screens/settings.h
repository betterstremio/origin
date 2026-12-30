#ifndef SB_SETTINGS_H
#define SB_SETTINGS_H
#include "core/app.h"
extern Screen setScreen;
#if SB_PRECISE_POINTER_NAV
void settings_pointer_wheel(float x, float y, float dy);
#endif
void settings_open_about(void);
void settings_addons_changed(void); /* an open Settings page shows the addons as they are now */
void settings_open_keys(void); /* Settings > Keys (the TMDB key, the Trakt id) */
void settings_reload_language(const char *lang);
int settings_apply_pref(
    const char *key,
    const char *value); /* a setting from outside (a phone): kept and applied as a change here is; 1 = it changed */
void settings_open_usb(void);
void settings_ui_size_apply(int pct); /* Interface size / Text size, in percent (100: as designed) */
#if SB_WINDOWED
void settings_ui_size_step(int dir); /* Command or Control with + (1), - (-1) or 0 (0) */
#endif
#if SB_WINDOWED
int settings_playlist_file(const char *path); /* a file dropped on the window: 1 when it is a playlist's by its name,
                                                 which is then read and added for Live TV */
void settings_playlist_file_tick(void); /* every frame: says how that went */
#endif
/* the USB notices: Playback, the USB drive's row */ /* the update notice: About, its first row */
#endif
