/* The profiles of the account in use, whichever service it is: a Nuvio account's (core/nuvio.c, kept on the account) or
   a Stremio account's (core/stprof.c, kept on this device). The chooser, the profile menu and Settings ask here and do
   not care which. */
#ifndef SB_PROF_H
#define SB_PROF_H
#include <stddef.h>
#include "core/nuvio.h" /* NvProfile, NvDoneCb */

int prof_count(void); /* 0: the account has no profiles (a Stremio account that never made one) */
int prof_get(int i, NvProfile *out);
int prof_current(void); /* the id in use, 0 when none */
const char *prof_name(void);
int prof_kept(int index); /* this device holds that profile's data (always, for a Stremio account's) */
void prof_select(int index); /* swapped in; the lists, recommendations and syncs follow */
int prof_can_add(void);
void prof_add(const char *name, NvDoneCb cb, void *ud); /* cb after it is in the list */
void prof_verify_pin(int index, const char *pin, NvDoneCb cb, void *ud);
int prof_scope(char *out, size_t cap); /* the name of the profile's own data; 0 (and "") when the account has none */

/* Stremio accounts only: the profiles live on this device, so they can be changed here */
int prof_local(void); /* a Stremio account is in use */
int prof_remove(int index); /* 1: gone, with its data */
int prof_pin_set(int index, const char *pin); /* "" or NULL: no PIN. 1: done */
int prof_rename(int index, const char *name); /* 0: empty, or another profile has that name */
int prof_color_set(int index, unsigned rgb);
#endif
