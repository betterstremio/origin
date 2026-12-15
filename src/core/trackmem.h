/* What the viewer last chose by hand in a series, kept for its next episodes: the audio track, and the subtitle
   (Off, a track in the file, or one from an add-on), each on its own. A choice is told by what stays the same from
   one episode to the next (language, label, forced or not, the add-on's name), never by a track's number or a
   subtitle's id, which change. Kept in the store under "trackMem": { "<series id>": { "a": [lang, label],
   "s": [kind, lang, label, addon, forced] } }, at most TM_MAX series, the one not chosen in longest dropped first.
   Pure: the object it works on is passed in (core/subs_lang.c is the only other thing it needs). */
#ifndef SB_TRACKMEM_H
#define SB_TRACKMEM_H
#include <stddef.h>
#include "cJSON.h"

#define TM_MAX 150 /* series kept */
enum { TM_SUB_OFF, TM_SUB_EMBEDDED, TM_SUB_ADDON };
typedef struct {
  int kind; /* TM_SUB_* (audio: unused) */
  char lang[8], label[48], addon[48];
  int forced;
} TmPick;
/* a track of the episode being played, as the player lists it. addon: only for a subtitle from an add-on */
typedef struct {
  const char *lang, *label, *addon;
  int forced;
} TmCand;

/* the key of a series from the title's type and id ("tt0903747" for "tt0903747:1:2" too); 0 for a film, a channel, a
   trailer, or no id */
int tm_key(const char *type, const char *id, char *out, size_t cap);
/* put: the choice is kept (it becomes the newest); an audio language the app cannot match (empty) forgets the old audio
   choice instead. root: the "trackMem" object. get: 1 when there is one */
void tm_put_audio(cJSON *root, const char *key, const char *lang, const char *label);
int tm_get_audio(const cJSON *root, const char *key, TmPick *out);
void tm_put_sub(cJSON *root, const char *key, const TmPick *sub);
int tm_get_sub(const cJSON *root, const char *key, TmPick *out);
/* the candidate that is the same track as the remembered one (language, then forced, add-on and label), or -1: an
   audio track or an embedded subtitle needs the language, an add-on's one the add-on and the language too. A label
   that is the same wins among those that match; with none, the first. A pick without a language (a track the file
   does not name) is matched by its label alone */
int tm_pick(const TmPick *want, const TmCand *c, int n);
/* 1 when two labels are the same up to case, spaces and punctuation, both not empty */
int tm_same_label(const char *a, const char *b);
#endif
