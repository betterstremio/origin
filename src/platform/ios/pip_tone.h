/* An HDR film in the picture in picture window: mpv's CPU drawing keeps the film's own HDR10 or HLG numbers (its OpenGL
   one maps them to the screen), so the window's small pictures are mapped here. No system calls: tests/piptone */
#ifndef SB_PIP_TONE_H
#define SB_PIP_TONE_H
#include <stddef.h>
#include <stdint.h>
enum { PIP_SDR, PIP_PQ, PIP_HLG };
void pip_tone_init(int kind); /* before the pictures; PIP_SDR: pip_tone changes nothing */
void pip_tone(uint8_t *bgra, int w, int h, size_t stride);
#endif
