#include "core/usbmnt.h"
#include <stdio.h>
#include <string.h>

static void unescape(char *s) { /* /proc/mounts writes a space as \040 */
  char *o = s;
  while (*s) {
    if (s[0] == '\\' && s[1] >= '0' && s[1] <= '7' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
      *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0'));
      s += 4;
    } else
      *o++ = *s++;
  }
  *o = 0;
}
static int has_opt(const char *opt, const char *w) { /* a whole item of "rw,relatime,…" */
  size_t n = strlen(w);
  for (const char *p = opt; *p;) {
    const char *e = strchr(p, ',');
    size_t l = e ? (size_t)(e - p) : strlen(p);
    if (l == n && !strncmp(p, w, n))
      return 1;
    if (!e)
      break;
    p = e + 1;
  }
  return 0;
}
static int pre(const char *s, const char *p) {
  return !strncmp(s, p, strlen(p));
}
UsbMountVerdict usb_mount_line(const char *line, char *mnt, size_t mnn, char *fs, size_t fsn) {
  char dev[256], m[512], ty[32], opt[256];
  if (!line || sscanf(line, "%255s %511s %31s %255s", dev, m, ty, opt) != 4)
    return UM_BAD;
  unescape(m);
  /* a USB stick is a SCSI disk (sdX, sdXN, whatever the number or letters: sdb1, sdaa1) on a TV, whose own flash is
     mmcblk; the mount point says it too on webOS (/tmp/usb/sda/sda1) and on other Linux (/media/…, /run/media/…) */
  int usbPath = pre(m, "/tmp/usb/") || pre(m, "/mnt/usb") || pre(m, "/media/") || pre(m, "/run/media/");
  int usbDev = pre(dev, "/dev/sd") || pre(dev, "/dev/usb") || pre(dev, "/dev/block/sd") || pre(dev, "/dev/disk/by-");
  if ((!usbPath && !usbDev) || !strcmp(m, "/") || !strcmp(m, "/tmp/usb") || !strcmp(m, "/tmp/usb/blockinfo"))
    return UM_NOT_USB;
  if (pre(dev, "/dev/mmcblk") || pre(dev, "/dev/loop") || pre(dev, "/dev/ram") || pre(dev, "/dev/zram"))
    return UM_NOT_USB;
  static const char *const ok[] = { "vfat", "msdos", "exfat", "texfat",  "ntfs", "ntfs3", "tntfs", "fuseblk", "ufsd",
                                    "ext2", "ext3",  "ext4",  "hfsplus", "hfs",  "f2fs",  "btrfs", "xfs" };
  int good = pre(ty, "fuse."); /* fuse.ntfs-3g, fuse.exfat… */
  for (unsigned i = 0; i < sizeof ok / sizeof *ok; i++)
    if (!strcmp(ty, ok[i]))
      good = 1;
  snprintf(mnt, mnn, "%s", m);
  snprintf(fs, fsn, "%s", ty);
  if (!good)
    return UM_FS;
  if (has_opt(opt, "ro"))
    return UM_READONLY;
  return UM_OK;
}
