#pragma once
/* the little of SDL that video_webos.c uses, with a clock the test moves */
#include <stdint.h>
typedef uint32_t Uint32;
typedef struct {
  int x, y, w, h;
} SDL_Rect;
typedef int SDL_bool;
typedef struct SDL_Window SDL_Window;
typedef struct SDL_KeyboardEvent SDL_KeyboardEvent;
typedef union SDL_Event SDL_Event;
#define SDL_TICKS_PASSED(a, b) ((int32_t)((b) - (a)) <= 0)
Uint32 SDL_GetTicks(void);
