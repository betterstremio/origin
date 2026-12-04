/* GL headers per platform: GLES2 on the TVs (Apple's own headers on iOS and tvOS), the legacy OpenGL 2.1 profile on the
   Mac preview (it still takes GLSL 1.20 with the GLES2 subset the shaders use). */
#ifndef SB_GL_H
#define SB_GL_H
#if !SB_GL_ES
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/gl.h>
#define SB_GLSL_PRECISION ""
#elif defined(__APPLE__) /* iOS and tvOS: Apple's own GL ES headers */
#include <OpenGLES/ES2/gl.h>
#include <OpenGLES/ES2/glext.h>
#define SB_GLSL_PRECISION "precision mediump float;\n"
#else
#include <GLES2/gl2.h>
#define SB_GLSL_PRECISION "precision mediump float;\n"
#endif
#endif
