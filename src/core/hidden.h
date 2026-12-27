/* "Not interested": the titles this viewer put away. They are left out of what is offered (the addons' rows, the
   Catalogue, For You, similar titles), never of what is looked for by name or chosen (Search, collections, My List,
   Continue Watching, a person's films, a link). Kept in the store for each profile, under "recsDismissedTT": the title
   as {"id", "type", "name"}, or a bare IMDb id, as builds before this one wrote it. "recsDismissed" holds those builds'
   TMDB keys: counted here, and cleared with the rest. An IMDb id is a title by itself; any other id ("tmdb:550") goes
   with its type, since a film and a series can share the number. Main thread only. */
#ifndef SB_HIDDEN_H
#define SB_HIDDEN_H
#include "core/stremio.h"

int hidden_has(const char *type, const char *id); /* a search in a sorted table: cheap enough for every card */
int hidden_filter(ItemList *l); /* takes them out of a list; how many went (total stays what the addon sent) */
int hidden_drop(ItemList *l, const Item *it); /* one title out of a list already on screen: its place, or -1 */
void hidden_add(const Item *it);
int hidden_remove(const char *type, const char *id); /* 1: it was there */
void hidden_clear(void);
int hidden_count(void);
unsigned hidden_version(void); /* moves when they do, a change of profile included: rows are made again */
const cJSON *hidden_list(void); /* oldest first; each read with hidden_entry */
int hidden_entry(const cJSON *e, const char **type, const char **id, const char **name); /* name "": not known */
#endif
