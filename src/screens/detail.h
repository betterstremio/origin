#ifndef SB_DETAIL_H
#define SB_DETAIL_H
#include "core/app.h"
extern Screen detailScreen;
#if SB_PRECISE_POINTER_NAV
/* a mouse's sideways wheel: the row under a point (seasons, episodes; -1: neither), and a step along it */
int detail_wheel_row(float x, float y);
void detail_wheel_step(int row, int dir);
#endif
void detail_open_streams(const char *vid);
void detail_refresh_watched(void); /* after a watched change elsewhere */
void detail_paint_lib(void);
const char *detail_id(void);
int detail_is_channel(void); /* the page is a Live TV channel's (screens/livepage.c) */
/* a title's trailer in the player (the title page's button, the card menu) */
void detail_trailer(const char *type, const char *id, const char *name);
int detail_page_btn_key(int k); /* the reviews risen into the page: Left / Right / OK on the buttons held at the top */
struct cJSON;
/* "On now: ..." / "Up next: ..." into out[0] / out[1] (empty when unknown); 1 when either is known */
int detail_programme_facts(const struct cJSON *videos, char out[2][160]);
#endif
