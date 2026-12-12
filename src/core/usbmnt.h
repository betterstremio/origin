/* One line of /proc/mounts, judged as a USB drive or not (pure: no files, so tests/usbmnt can feed it lines). */
#ifndef SB_USBMNT_H
#define SB_USBMNT_H
#include <stddef.h>
typedef enum {
  UM_BAD = 0, /* not a mount line */
  UM_OK, /* a writable USB drive's mount: mnt and fs are filled in */
  UM_NOT_USB, /* some other mount (the TV's own flash, tmpfs, proc…): nothing to say about it */
  UM_READONLY, /* a drive, mounted read-only: mnt and fs are filled in */
  UM_FS /* a drive, in a filesystem this app does not know: mnt and fs are filled in */
} UsbMountVerdict;
UsbMountVerdict usb_mount_line(const char *line, char *mnt, size_t mnn, char *fs, size_t fsn);
#endif
