/* spoiler.h : Hide episode spoilers: the picture and the story of an episode not watched yet stay out of sight, in the
   title's page, its reviews and the player. A video site's videos are no story: never hidden */
#ifndef SB_SPOILER_H
#define SB_SPOILER_H
#include <string.h>
#include "core/store.h"
#include "core/videos.h"
#define SPOILER_WORDS "Story hidden until you watch it"
static inline int spoilers_off(const char *type, const char *id) {
  return !strcmp(store_get("hideSpoilers", "false"), "true") && strcmp(type, "channel") && !vid_type(type) &&
         !vid_id(id);
}
#endif
