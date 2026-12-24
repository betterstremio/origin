#ifndef SB_SIMILAR_H
#define SB_SIMILAR_H
#include "core/app.h"
extern Screen simScreen;
/* Phone detail uses the same recommendation loader without opening the TV grid. */
void sim_row_start(const DetailParams *p, const cJSON *meta);
void sim_row_stop(void);
void sim_row_tick(void);
const ItemList *sim_row_items(void);
#endif
