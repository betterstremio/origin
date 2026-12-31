#ifndef SB_DETAIL_H
#define SB_DETAIL_H
#include "core/app.h"
extern Screen detailScreen;
void detail_open_streams(const char *vid);
void detail_refresh_watched(void); /* after a watched change elsewhere */
void detail_paint_lib(void);
const char *detail_id(void);
int detail_is_channel(void); /* the page is a Live TV channel's (screens/livepage.c) */
/* a title's trailer in the player (the title page's button, the card menu) */
void detail_trailer(const char *type, const char *id, const char *name);
/* why a title's details did not come (asked inside sb_meta's callback, never 0), and the words for it */
int detail_miss_why(void);
const char *detail_miss_text(int why);
/* the link was gone when a title's details were asked for: they are asked for again by themselves, after 5 s, 10, 20
   and then every 30. 1: now (busy until the answer, which clears it) */
typedef struct {
  double at;
  int tries, busy;
} MissAgain;
int detail_miss_again(MissAgain *m, int why);
int detail_page_btn_key(int k); /* the reviews risen into the page: Left / Right / OK on the buttons held at the top */
struct cJSON;
/* "On now: ..." / "Up next: ..." into out[0] / out[1] (empty when unknown); 1 when either is known */
int detail_programme_facts(const struct cJSON *videos, char out[2][160]);
#endif
