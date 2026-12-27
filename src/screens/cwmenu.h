#ifndef SB_CWMENU_H
#define SB_CWMENU_H
#include "core/stremio.h"
void cwmenu_show(const Item *it); /* hold OK on any card: its menu */
void cwmenu_fx_lib(int added,
                   const Item *it); /* the Library chip for an action taken elsewhere (the title page's button) */
int cwmenu_can_hide(const Item *it); /* a film or series offered, not one of the viewer's own */
void cwmenu_hide(const Item *it); /* "Not interested": it leaves the pages, and a notice says where to undo it */
#endif
