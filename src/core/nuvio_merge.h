/* The Nuvio merge: what came down for a profile (library, watch progress, watched) against this device's copy of its
   library. Pure work on trees it is given: no store, no network, no drawing, so it runs on a thread of its own and is
   tested alone (tests/nuvio). Nuvio replaces a profile's whole list on each push, so what goes back is always the
   whole merged list, and never one built from a partial answer. */
#ifndef SB_NUVIO_MERGE_H
#define SB_NUVIO_MERGE_H
#include "cJSON.h"

typedef struct {
  cJSON *lib; /* this device's library, a copy: object keyed by id, changed in place */
  const cJSON *rLib, *rProg, *rWat; /* the rows that came down (arrays) */
  const cJSON *prevIds, *prevW; /* what came down last time (arrays of strings, or NULL) */
  const cJSON *prevLocalIds; /* titles saved here after the previous merge */
  const cJSON *prevSent; /* marks of prevW that were sent up, with no word yet that the account took them */
  int oldKeys; /* the kept lists are an older version's: they do not say what was only sent */
  double last, now; /* ms: the last finished sync as lib_change_ms counts (0 when never); the date of this one */
  int profile; /* p_profile_id */
  const char *client; /* p_origin_client_id */
  int libCapped, watCapped; /* the list was longer than we fetch: nothing is pushed or inferred from it */
} NmIn;

typedef struct {
  cJSON **changed;
  int nChanged; /* items of in->lib that differ from what the device had */
  char *pushLib, *pushProg, *delProg, *pushW, *delW; /* JSON bodies ready to send, NULL when nothing to do */
  int nLib, nProg, nW; /* the rows in those pushes (the log) */
  cJSON *libIds, *wKeys; /* to keep for next time (prevIds, prevW); owned here */
  cJSON *libLocalIds; /* titles saved here after this merge; owned here */
  cJSON *wOn, *wOff; /* the marks pushW adds (in wKeys too) and those delW takes off; owned here */
  int refusedShrink; /* a library push that would have emptied most of the list: not sent */
} NmOut;

void nm_merge(const NmIn *in, NmOut *out);
/* a title changed here after the snapshot (since, as lib_change_ms counts), so the merged copy cannot take its place:
   the marks and the place in the Library that came down go into live, but for those the viewer has set since. The lists
   kept for next time say this device has them: left out, a mark or a title taken off elsewhere would go up again */
void nm_into_live(cJSON *live, const cJSON *merged, double since);
/* the pulled pages (JSON arrays) into rows[kind] as one array each, made here; each body is freed and set to NULL as
   it is read. 0 when a page is not an array (no memory to parse it, a body cut short): such a pull is not to be
   merged, as the titles of the missing page would read as removed elsewhere and be removed, here and on the push */
int nm_rows_from_pages(char **bodies, const int *kind, int nb, cJSON *rows[3]);
void nm_out_free(NmOut *out);

/* times as Nuvio's rows carry them: epoch ms, epoch seconds or ISO text */
double nm_row_ms(const cJSON *v);
void nm_ms_iso(double ms, char *out, size_t cap);
#endif
