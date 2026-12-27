/* tests/imgpolicy/imgpolicy_test.c : img_pixels_ok and img_file_allowed (src/ui/img_policy.c): the size a decoded
 * picture may have, and the local files a file:// address may name */
#include <stdio.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "ui/img_policy.h"

static int fails;
#define CHECK(c)                                  \
  do {                                            \
    if (!(c)) {                                   \
      printf("FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                    \
    }                                             \
  } while (0)

#ifndef _WIN32
static void check_opened_files(const char *base) {
  char root[1024], inside[1200], outside[1024], link[1200];
  snprintf(root, sizeof root, "%s/assets", base);
  snprintf(inside, sizeof inside, "%s/local.png", root);
  snprintf(outside, sizeof outside, "%s/outside.png", base);
  snprintf(link, sizeof link, "%s/link.png", root);
  CHECK(mkdir(root, 0700) == 0);
  FILE *f = fopen(inside, "wb");
  CHECK(f != NULL);
  if (f) {
    fputs("inside", f);
    fclose(f);
  }
  f = fopen(outside, "wb");
  CHECK(f != NULL);
  if (f) {
    fputs("outside", f);
    fclose(f);
  }
  const char *roots[] = { root };
  CHECK(symlink(inside, link) == 0);
  f = img_open_local(link, roots, 1);
  CHECK(f != NULL);
  if (f) {
    CHECK(fgetc(f) == 'i');
    fclose(f);
  }
  CHECK(unlink(link) == 0);
  CHECK(symlink(outside, link) == 0);
  f = img_open_local(link, roots, 1);
  CHECK(f == NULL);
  if (f)
    fclose(f);
  f = img_open_local(root, roots, 1);
  CHECK(f == NULL);
  if (f)
    fclose(f);
}
#endif

int main(int argc, char **argv) {
  /* pixel cap */
  CHECK(img_pixels_ok(1, 1));
  CHECK(img_pixels_ok(500, 750));
  CHECK(img_pixels_ok(3840, 2160));
  CHECK(img_pixels_ok(4000, 4000)); /* exactly 16 megapixels */
  CHECK(!img_pixels_ok(4001, 4000)); /* one column over */
  CHECK(!img_pixels_ok(0, 100));
  CHECK(!img_pixels_ok(100, 0));
  CHECK(!img_pixels_ok(-1, -1)); /* two negatives do not make a positive */
  CHECK(!img_pixels_ok(60000, 60000));
  CHECK(!img_pixels_ok(2147483647LL, 2147483647LL)); /* the product does not wrap */
  CHECK(!img_pixels_ok(1LL << 62, 4));
  CHECK(img_pixels_ok(IMG_MAX_PIXELS, 1));
  CHECK(!img_pixels_ok(IMG_MAX_PIXELS + 1, 1));

  /* URL kind */
  CHECK(img_url_is_file("file:///a/b.webp"));
  CHECK(!img_url_is_file("https://example.com/a.jpg"));
  CHECK(!img_url_is_file("FILE:///a"));
  CHECK(!img_url_is_file("file:/a"));
  CHECK(!img_url_is_file(NULL));

  /* file policy */
  const char *roots[] = { "/opt/origin/assets", "/var/cache/origin/" };
  CHECK(img_file_allowed("/opt/origin/assets/guide/a.webp", roots, 2));
  CHECK(img_file_allowed("/opt/origin/assets/icon.png", roots, 2));
  CHECK(img_file_allowed("/var/cache/origin/xx/yy", roots, 2)); /* a root's trailing slash does not matter */
  CHECK(!img_file_allowed("/opt/origin/assets", roots, 2)); /* the folder itself is no file */
  CHECK(!img_file_allowed("/opt/origin/assets/", roots, 2));
  CHECK(!img_file_allowed("/opt/origin/assets-evil/a.png", roots, 2)); /* a longer name with the same start */
  CHECK(!img_file_allowed("/opt/origin/assetsX", roots, 2));
  CHECK(!img_file_allowed("/etc/passwd", roots, 2));
  CHECK(!img_file_allowed("/opt/origin/assets/../../../etc/passwd", roots, 2));
  CHECK(!img_file_allowed("/opt/origin/assets/guide/..", roots, 2));
  CHECK(img_file_allowed("/opt/origin/assets/guide/a..b.png", roots, 2)); /* ".." inside a name is only a name */
  CHECK(img_file_allowed("/opt/origin/assets/.hidden/x.png", roots, 2));
#ifdef _WIN32
  CHECK(!img_file_allowed("/opt/origin/assets/..\\..\\x", roots, 2)); /* a backslash separates too */
#else
  CHECK(!img_file_allowed("/opt/origin/assets\\outside.png", roots, 2)); /* backslash belongs to a POSIX basename */
#endif
  CHECK(!img_file_allowed("assets/guide/a.webp", roots, 2)); /* a relative path */
  CHECK(!img_file_allowed("", roots, 2));
  CHECK(!img_file_allowed(NULL, roots, 2));
  CHECK(!img_file_allowed("/opt/origin/assets/a.png", roots, 0)); /* no root: nothing */
  const char *bad[] = { NULL, "", "/", "relative/dir" };
  CHECK(!img_file_allowed("/etc/passwd", bad, 4)); /* a root that is empty, "/" or relative lets nothing in */
  CHECK(!img_file_allowed("/opt/origin/assets/a.png", bad, 4));
#ifdef _WIN32
  const char *win[] = { "C:\\Program Files\\Origin\\assets" };
  CHECK(img_file_allowed("C:/Program Files/Origin/assets/icon.png", win, 1));
  CHECK(img_file_allowed("C:\\Program Files\\Origin\\assets\\icon.png", win, 1));
  CHECK(!img_file_allowed("C:/Windows/win.ini", win, 1));
#else
  CHECK(argc == 2);
  if (argc == 2)
    check_opened_files(argv[1]);
#endif

  /* one server's part of the picture workers */
  CHECK(img_url_host("http://a.b/x.jpg") == img_url_host("http://a.b/y/z?q") && img_url_host("http://a.b") != 0);
  CHECK(img_url_host("http://a.b/x") != img_url_host("http://a.c/x"));
  CHECK(img_url_host("http://a.b:80/x") != img_url_host("http://a.b:81/x"));
  ImgHost h = { .host = 1 };
  CHECK(img_host_room(&h, 5, 0, 8, 100) && !img_host_room(&h, 6, 0, 8, 100)); /* not heard from: two are left */
  CHECK(img_host_room(&h, 3, 0, 6, 100) && !img_host_room(&h, 4, 0, 6, 100));
  CHECK(img_host_room(&h, 6, 6, 8, 104) && img_host_room(&h, 7, 6, 8, 104)); /* it keeps us waiting: two others tried */
  CHECK(!img_host_room(&h, 8, 6, 8, 104) && !img_host_room(&h, 8, 8, 8, 108));
  CHECK(!img_host_ended(&h, 1, 100, 100.2, 0));
  CHECK(img_host_room(&h, 7, 0, 8, 101)); /* it answers: every worker */
  CHECK(img_host_room(&h, 8, 7, 8, 103) &&
        !img_host_room(&h, 9, 7, 8, 103)); /* late, but its answers come: a slow network */
  CHECK(img_host_room(&h, 8, 8, 8, 110) &&
        !img_host_room(&h, 9, 8, 8, 110)); /* late, and nothing comes: one is tried */
  CHECK(img_host_room(&h, 2, 1, 8, 110) && !img_host_room(&h, 3, 1, 8, 110));
  CHECK(!img_host_ended(&h, 0, 110, 110.5, 0) && !h.missed); /* refused at once: nobody waited */
  CHECK(!img_host_ended(&h, 0, 100.1, 120.1, 0) && !h.missed); /* it gave another meanwhile: that picture's own fault */
  CHECK(!img_host_ended(&h, 0, 110, 130, 120));
  CHECK(img_host_room(&h, 1, 0, 8, 130) && !img_host_room(&h, 2, 0, 8, 130));
  CHECK(img_host_ended(&h, 0, 110, 130, 120)); /* the second time-out: left alone, not for long (it has answered) */
  CHECK(!img_host_room(&h, 0, 0, 8, 139) && img_host_room(&h, 0, 0, 8, 140.1) && !img_host_room(&h, 2, 0, 8, 141));
  ImgHost never = { .host = 2 };
  CHECK(!img_host_ended(&never, 0, 110, 130, 120) && img_host_ended(&never, 0, 110, 130, 120));
  CHECK(never.restUntil == 130 + IMG_REST_S); /* one that never did: a minute */
  CHECK(img_host_ended(&never, 0, 191, 211, 150) &&
        never.restUntil == 211 + IMG_REST_SHORT_S); /* nobody else answered */
  CHECK(!img_host_ended(&h, 1, 222, 223, 150));
  CHECK(img_host_room(&h, 7, 0, 8, 223)); /* back, and all is as it was */

  if (fails)
    return 1;
  printf("imgpolicy: all checks passed\n");
  return 0;
}
