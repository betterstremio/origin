/* The app's long-lived threads (network, pictures, text, recommendations, the log) with a set stack. glibc (webOS,
   Tizen) gives each one RLIMIT_STACK, 8 MB of address space: about 30 of them held some 240 MB of a 32-bit TV's 3 GB,
   which the heap, mapped textures and the player share. 512 KB is what macOS and iOS give every thread they start, and
   these threads run there with it; none keeps a large array on its stack. Elsewhere the system's default stays. */
#ifndef SB_SBTHREAD_H
#define SB_SBTHREAD_H
#include <pthread.h>

#define SB_THREAD_STACK (512 * 1024)

static inline int sb_thread_start(pthread_t *t, void *(*fn)(void *), void *arg) {
#ifdef __GLIBC__
  pthread_attr_t at;
  if (!pthread_attr_init(&at)) {
    int r = pthread_attr_setstacksize(&at, SB_THREAD_STACK) ? pthread_create(t, NULL, fn, arg)
                                                            : pthread_create(t, &at, fn, arg);
    pthread_attr_destroy(&at);
    return r;
  }
#endif
  return pthread_create(t, NULL, fn, arg);
}
#endif
