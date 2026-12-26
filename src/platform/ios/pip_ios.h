/* Picture in picture: what the player (platform/apple/video_apple.c) and the system's window (pip_ios.m) ask of each
   other. What the rest of the app calls is in core/video.h (SB_PIP). */
#ifndef SB_PIP_IOS_H
#define SB_PIP_IOS_H
#include <CoreVideo/CoreVideo.h>
/* video_apple.c, main thread */
int pip_engine(int on); /* 1: mpv draws with the CPU into the window's pictures, 0: with OpenGL again; 1 when it did */
int pip_still(void); /* the picture on the screen given to the window, before it opens (OpenGL: the app in front) */
void pip_shape(int *w, int *h); /* the size of the window's pictures */
int pip_seekable(void); /* 0: the film's server cannot send it from the middle */
double pip_rate(void); /* the speed the film plays at now, 0 paused or waiting */
/* pip_ios.m, any thread */
CVPixelBufferRef pip_buffer(int w, int h); /* a picture to draw into (BGRA), NULL: none */
void pip_show(CVPixelBufferRef b); /* shown at once, and let go */
#endif
