/* One addon's streams as the streams lists keep and show them (the sheet of a TV or computer, and the phone's): in the
   user's audio language first, each kind of fit in the addon's own order. */
#ifndef SB_SRCLIST_H
#define SB_SRCLIST_H
#include "core/best.h"
#include "core/stremio.h"

#define SRCLIST_MAX 150 /* streams kept of one addon: a TV's list has no more rows (a Stream is 7 KB) */
typedef struct {
  Stream *src; /* the ones kept, in the order the addon sent them. They stay where they are until srclist_free */
  int nsrc, n; /* n: how many are listed */
  int cut, cutHidden; /* left out for want of room: streams that would be listed, and ones the language setting hides */
  unsigned char row[SRCLIST_MAX]; /* each listed one's place in src */
  signed char tier[SRCLIST_MAX], res[SRCLIST_MAX];
} SrcList;

/* Which `room` of n streams to keep: the better language tiers first and, in the tier that does not fit whole, an even
   share of each resolution, from the top of each. An addon that lists its 4K files first would otherwise leave no 1080p
   one to choose. must: one kept in any case (-1 none) */
void srclist_keep(const signed char *tier, const signed char *res, int n, int room, int must, unsigned char *keep);
/* an addon's answer cut in place to `room` streams, still in the addon's order: how many are left. The best stream for
   this device is always among them, as the automatic pick reads all. hidden (may be NULL): how many of those left out
   the language setting hides */
int srclist_cut(Stream **items, int n, int room, int dur, const BestLangs *langs, int showAll, int asSent, int *hidden);
/* takes over an addon's answer (items is the list's from here on), cut to its room */
void srclist_take(SrcList *l, Stream *items, int n, int room, int dur, const BestLangs *langs, int showAll, int asSent);
/* the rows again, when the languages or showAll change. asSent: Preserve addon order, no language goes first */
void srclist_rows(SrcList *l, const BestLangs *langs, int showAll, int asSent);
/* which of the listed rows to show where there is room for fewer (keep has l->n places) */
void srclist_share(const SrcList *l, int room, int must, unsigned char *keep);
void srclist_free(SrcList *l);
static inline const Stream *srclist_at(const SrcList *l, int i) {
  return &l->src[l->row[i]];
}
/* how many it would list with room for all, and how many the language setting hides */
static inline int srclist_total(const SrcList *l, int showAll) {
  return l->n + l->cut + (showAll ? l->cutHidden : 0);
}
static inline int srclist_hidden(const SrcList *l) {
  int h = best_tiers_hidden(l->tier, l->nsrc);
  return h ? h + l->cutHidden : 0;
}
#endif
