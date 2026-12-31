/* Videos: what the tab and a channel's page show (an addon's catalogues of videos and channels, core/videos.h), and
   how a video opens. One feed for the TV's pages (screens/videos.c) and the phone's (screens/phone_videos.c). */
#ifndef SB_VIDFEED_H
#define SB_VIDFEED_H
#include "core/app.h"
#include "core/hit.h"

/* one list: the tab's catalogue, or a channel's videos. A channel's video is an episode-like item: id and name are the
   channel's, videoId and epName its own (ep 1) */
typedef struct {
  ItemList items;
  unsigned gen; /* moves when the list starts over: the page goes back to its top */
  unsigned rev; /* moves with every change of its entries */
  int loading, failed; /* nothing yet; the addon did not answer */
  int channels; /* every entry is a channel (while the first ones load: they are expected to be) */
  int bare; /* no card has a line under its title: the addon gave neither channel nor date */
  int more; /* the next page is still to come */
  int asking; /* asked again: what is here stays until the answer */
} VidList;

/* ---- the tab ---- (its first list is Continue Watching, while a video is left half way) */
void vf_enter(void); /* the catalogues as the addons are now; the list is asked again when it is older than 20 min */
void vf_tick(int last); /* last: the furthest entry on screen (the next page is asked ahead of it) */
void vf_refresh(void);
const VidList *vf_list(void);
int vf_cats(void);
const char *vf_cat_name(int i);
int vf_own(void); /* 1: the first of them is Continue Watching */
int vf_cat(void);
void vf_set_cat(int i);
int vf_opts(void); /* the catalogue's own choices (its "genre" options); 0: none */
const char *vf_opt_name(int i);
int vf_opt(void);
void vf_set_opt(int i);
void vf_search(void); /* Search, among the videos */
const Item *vf_held(const Item *it); /* what a held card is to its menu: Continue Watching's own entry, else `it` */

/* ---- a channel's page ---- */
void vc_open(const Item *channel); /* params of SCR_CHAN; NULL: back on it */
void vc_tick(void);
void vc_refresh(void);
const VidList *vc_list(void);
const Item *vc_channel(void);
const char *vc_count(void); /* "120 videos"; "" until they are in */

/* ---- a card ---- */
const char *vid_title(const Item *it);
void vid_meta(const Item *it, int withChannel, char *out, size_t cap); /* "Channel · 3 days ago" */
void vid_length(const Item *it, char *out, size_t cap); /* "12min", "4:05"; "" not known */
int vid_channel_of(const Item *it, Item *out); /* the channel a video is from, to open with app_go(SCR_CHAN); 0 none */
/* how far it was watched (0..1), and 1 when watched to its end or marked so */
int vid_state(const VidList *l, int i, float *pct);
/* a card of the list as the TV's pages draw it, its picture there; its words go under it (VID_WORDS high). f: focused
 */
#define VID_WORDS 114.0f
void vid_card(const VidList *l, int i, unsigned long long lift, float x, float y, float w, float h, int f, float hold);
/* the phone's grid of cards for what Search found, from y down, clipped at top; its end. A card's press and hold get
   its place in the list */
float phone_videos_found(const VidList *l, float y, float top, float bottom, HitFn press, HitFn held);
void videos_open(const Item *it); /* a video plays (from where it was left), a channel opens its page */

extern Screen videosScreen, channelScreen; /* the TV's */
extern Screen phoneVideos, phoneChannel;
void videos_from_bar(void); /* Down from the bar: the catalogues' chips */
#endif
