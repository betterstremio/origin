/* iOS and tvOS take the listening sockets of an app away while it is suspended (Home, the lock, the TV asleep). The
   descriptor stays open, but from then on nobody can connect: the server has to close it and listen again on the same
   port, which the addresses given out before keep naming. */
#ifndef SB_SOCKGONE_H
#define SB_SOCKGONE_H
#include <errno.h>
#include <sys/socket.h>

/* after an accept() on fd that failed with e: 1 when the socket is gone. The first sign may be the only one: the error
   it was closed with is told once, by accept() or by the socket itself, and one that does not wait only says from then
   on that nobody is there; one that waits fails at once every time (three in a row are counted in *bad: a single
   failure may be a caller that hung up) */
static inline int sock_gone(int fd, int e, int *bad) {
#ifdef _WIN32
  (void)fd, (void)e, (void)bad; /* (nothing takes a socket away there, and Winsock leaves errno alone) */
  return 0;
#else
  int err = 0;
  socklen_t l = sizeof err;
  if ((!getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &l) && err) || e == EBADF || e == EINVAL)
    *bad = 3;
  else if (e == EAGAIN || e == EWOULDBLOCK || e == EINTR || e == EMFILE || e == ENFILE || e == ENOBUFS || e == ENOMEM)
    *bad = 0; /* nobody there, or no descriptor or memory for the connection */
  else
    ++*bad;
  if (*bad < 3)
    return 0;
  *bad = 0;
  return 1;
#endif
}
#endif
