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
  DL_REMOVING,
  DL_NO_ANSWER /* the addons gave none, several times */
} DownloadState;

typedef struct {
  int key, season, episode;
  char type[16], id[64], vid[80], title[256], label[300];
  DownloadState state;
  long long bytes, total;
  double position;
} Download;

enum { DL_ADD_FAILED = -1, DL_ADD_EXISTS, DL_ADD_OK };
int downloads_enabled(void);
void downloads_pump(void);
void downloads_shutdown(void);
int downloads_eligible(const Stream *s);
/* A NULL source lets the queue choose a compatible stream when the episode starts. */
int downloads_add(const Download *item, const Stream *source, int maxResolution);
int downloads_count(void);
int downloads_of_profile(int index, long long *bytes); /* those that go when it is removed */
const Download *downloads_at(int i);
int downloads_list(const Download **out, int max); /* all of them in one go; valid until the queue changes */
const Download *downloads_get(int key);
int downloads_waiting_wifi(void);
int downloads_busy(void); /* one is being found or transferred */
int downloads_wifi_only(void);
void downloads_set_wifi_only(int on);
int downloads_path(int key, char *out, size_t cap);
void downloads_pause(int key);
void downloads_retry(int key);
void downloads_remove(int key);
void downloads_save_position(int key, double position);
int downloads_leave(
    void); /* the viewer leaves the app: 1 when there is work left, which goes on with the app in the back */
/* what this account has here, all its profiles together: how many (and their size); and at a sign-out, all of them
   deleted, or kept for the next sign-in */
int downloads_of_account(long long *bytes);
void downloads_remove_account(void);
void downloads_keep_account(void);
#endif
