#ifndef SB_SIMILAR_H
#define SB_SIMILAR_H
#include "core/app.h"
extern Screen simScreen;
void sim_title_hidden(const Item *it); /* put away as "Not interested": its card goes (a person's films keep it) */
/* Phone detail uses the same recommendation loader without opening the TV grid. */
void sim_row_start(const DetailParams *p, const cJSON *meta);
void sim_row_stop(void);
void sim_row_tick(void);
const ItemList *sim_row_items(void);
#endif
