#ifndef SB_DOWNLOADS_H
#define SB_DOWNLOADS_H
#include "core/stremio.h"
#include <stddef.h>

typedef enum {
  DL_QUEUED,
  DL_FINDING,
  DL_RUNNING,
  DL_PAUSED,
  DL_READY,
  DL_FAILED,
  DL_UNAVAILABLE,
  DL_NO_SPACE,
  DL_REMOVING
} DownloadState;

typedef struct {
  int key, season, episode;
  char type[16], id[64], vid[80], title[256], label[300];
  DownloadState state;
  long long bytes, total;
  double position, positionAt; /* the place reached (s), and when that was (ms since 1970; 0: not known) */
} Download;

/* A show whose next episodes are kept downloaded (core/keepnext.h has the rule): off until the viewer asks for it */
typedef struct {
  char type[16], id[64], title[256];
  int keep, deleteWatched;
  long long spare; /* waiting for space: this much stays free on the device (0: not waiting) */
} DownloadKeep;

enum { DL_ADD_FAILED = -1, DL_ADD_EXISTS, DL_ADD_OK };
int downloads_enabled(void);
void downloads_pump(void);
void downloads_shutdown(void);
int downloads_eligible(const Stream *s);
/* A NULL source lets the queue choose a compatible stream when the episode starts. */
int downloads_add(const Download *item, const Stream *source, int maxResolution);
int downloads_count(void);
const Download *downloads_at(int i);
int downloads_list(const Download **out, int max); /* all of them in one go; valid until the queue changes */
const Download *downloads_get(int key);
/* the file of this film or episode, whole: this profile's, NULL when it has none */
const Download *downloads_ready(const char *id, const char *vid);
int downloads_ready_season(const char *id, int season); /* how many of its episodes are */
/* the downloaded episode that comes after this one: vid when the show's list of episodes says which that is ("": none),
   NULL when there is no list (the next number of the same season) */
const Download *downloads_next(int key, const char *vid);
/* where it begins: the newer of its own place and the library's (libAt 0: the library has none of this video) */
double downloads_start(const Download *d, double libSec, double libAt);
int downloads_waiting_wifi(void);
int downloads_busy(void); /* one is being found or transferred */
int downloads_wifi_only(void);
void downloads_set_wifi_only(int on);
int downloads_path(int key, char *out, size_t cap);
void downloads_pause(int key);
void downloads_retry(int key);
void downloads_remove(int key);
const Download *downloads_show(const char *id); /* the first of a show's episodes here; NULL: none */
const DownloadKeep *downloads_keep(const char *id); /* NULL: off */
const DownloadKeep *downloads_keep_at(int i); /* this profile's shows with it on */
void downloads_keep_set(const char *id, int keep, int deleteWatched); /* keep 0: off */
void downloads_save_position(int key, double position);
#endif
