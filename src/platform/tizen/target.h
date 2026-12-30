/* Samsung TV capabilities and the host's SDL bridge. */
#ifndef SB_TARGET_H
#define SB_TARGET_H
#define SB_TPK 1
#define SB_TV_IDLE 1 /* a Home left alone draws every 33 ms (main.c) */
#define SB_PKG_KIND "_tizen-beta.tpk"
#define SB_DL_SUFFIX ".so"
#define SB_MANUAL_UPDATE 1
#define SB_GL_ES 1
#define SB_HAS_USB 0
#define SB_HAS_CAST 0
#define SB_HAS_DTS 0
#define SB_CACHE_MB 80
#define SB_IMG_BUDGET_MB 40 /* unused: main.c sizes it by the RAM, which reads 1024 MB (40) when unknown */
#define SB_SCREEN_FIT 1 /* Settings > Appearance > Screen fit: the TV may cut the edges off (overscan) */
#define SB_TEX_COMPRESS 1
#define SB_VTX_CLIENT_ARRAYS 1
#define SB_YT_IN_HOST 1 /* YouTube's own player in the host's web view (Tizen 7 and later) */
#include "host_bridge.h"
#endif
