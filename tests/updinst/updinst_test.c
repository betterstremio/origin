/* tests/updinst: the update logic the Apple packages share (src/core/updlogic.c), no app */
#include "core/updlogic.h"
#include <stdio.h>
#include <stdlib.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#include <string.h>

static int fails;
static void check(int pass, const char *what) {
  fails += !pass;
  printf("%s %s\n", pass ? "ok  " : "FAIL", what);
}
static void url(const char *scheme, const char *in, const char *want) {
  char o[256];
  int got = upd_sideload_url(scheme, in, o, sizeof o);
  char what[400];
  snprintf(what, sizeof what, "%s link of %s", scheme, in ? in : "(null)");
  check(want ? got && !strcmp(o, want) : !got, what);
  if (want && (!got || strcmp(o, want)))
    printf("     got  %s\n     want %s\n", got ? o : "(none)", want);
}

int main(void) {
  /* versions */
  check(upd_ver_cmp("3.1.0", "3.0.9") > 0, "3.1.0 > 3.0.9");
  check(upd_ver_cmp("3.0.9", "3.1.0") < 0, "3.0.9 < 3.1.0");
  check(upd_ver_cmp("3.1.0", "3.1.0") == 0, "3.1.0 = 3.1.0");
  check(upd_ver_cmp("10.0.0", "9.9.9") > 0, "10.0.0 > 9.9.9 (numbers, not text)");
  check(upd_ver_cmp("3.1", "3.1.0") == 0, "3.1 = 3.1.0");
  check(upd_ver_cmp("0.0.1-test", "0.0.2") < 0, "0.0.1-test < 0.0.2");
  check(upd_ver_cmp("0.0.1-test", "0.0.1") == 0, "a suffix is not part of the order");
  check(upd_ver_cmp(NULL, "0.0.1") < 0 && upd_ver_cmp(NULL, NULL) == 0, "no version is 0");

  /* checksum */
  const char *h = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
  const char *H = "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";
  check(upd_sha_match(h, h), "same checksum");
  check(upd_sha_match(h, H), "same checksum, other case");
  check(!upd_sha_match(h, "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdee"), "last digit differs");
  check(!upd_sha_match(h, "0123456789abcdef"), "short checksum");
  check(!upd_sha_match(h, "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0"), "long checksum");
  check(!upd_sha_match(h, "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdeg"), "not hex");
  check(!upd_sha_match("", ""), "empty checksums never match");
  check(!upd_sha_match(NULL, h) && !upd_sha_match(h, NULL), "no checksum");

  /* the new app in the disk image */
  char o[64];
  const char *one[] = { "Applications", ".background", "Origin.app", ".DS_Store", ".fseventsd" };
  check(upd_pick_app(one, 5, "Origin.app", o, sizeof o) && !strcmp(o, "Origin.app"), "the one app");
  const char *two[] = { "Other.app", "Origin.app", "Applications" };
  check(upd_pick_app(two, 3, "Origin.app", o, sizeof o) && !strcmp(o, "Origin.app"), "two apps: the preferred one");
  const char *two2[] = { "Origin.app", "Other.app" };
  check(upd_pick_app(two2, 2, "Origin.app", o, sizeof o) && !strcmp(o, "Origin.app"), "two apps, preferred first");
  const char *two3[] = { "A.app", "B.app" };
  check(!upd_pick_app(two3, 2, "Origin.app", o, sizeof o), "two apps, none preferred: none");
  const char *hid[] = { ".Origin.app", "Applications", "README.txt", "Origin.app.zip" };
  check(!upd_pick_app(hid, 4, "Origin.app", o, sizeof o), "hidden and non-app names are not apps");
  check(!upd_pick_app(one, 0, "Origin.app", o, sizeof o), "an empty image");
  check(!upd_pick_app(one, 5, "Origin.app", o, 5), "a buffer too small");
  const char *odd[] = { "Origin 3.1.0.app" };
  check(upd_pick_app(odd, 1, "Origin.app", o, sizeof o) && !strcmp(o, "Origin 3.1.0.app"), "one app under another name");

  /* may the running app replace itself where it is */
  check(upd_bundle_blocker("/Applications/Origin.app", 0, 1) == UPD_BLOCK_NONE, "Applications, writable");
  check(upd_bundle_blocker("/Users/me/Applications/Origin.app", 0, 1) == UPD_BLOCK_NONE, "~/Applications, writable");
  check(upd_bundle_blocker("/Applications/Origin.app", 0, 0) == UPD_BLOCK_FOLDER, "a folder it cannot write");
  check(upd_bundle_blocker("/Volumes/Origin 3.1.0/Origin.app", 1, 0) == UPD_BLOCK_READONLY, "from a disk image");
  check(upd_bundle_blocker("/private/var/folders/x/T/AppTranslocation/ABC/d/Origin.app", 1, 0) == UPD_BLOCK_TEMPORARY,
        "App Translocation");
  check(upd_bundle_blocker("/Volumes/Disk/Origin.app", 0, 1) == UPD_BLOCK_NONE, "a writable external disk");
  check(upd_bundle_blocker("/home/me/origin/Origin", 0, 1) == UPD_BLOCK_NOT_APP, "not an app bundle");
  check(upd_bundle_blocker("Origin.app", 0, 1) == UPD_BLOCK_NOT_APP, "not an absolute path");
  check(upd_bundle_blocker(NULL, 0, 1) == UPD_BLOCK_NOT_APP, "no path");

  /* the new bundle against the running one */
  const char *id = "io.github.betterstremio.origin";
  check(upd_bundle_refusal(id, "3.0.0", id, "3.1.0", "3.1.0") == UPD_REFUSE_NONE, "newer, same id, as offered");
  check(upd_bundle_refusal(id, "3.0.0", "com.other.app", "3.1.0", "3.1.0") == UPD_REFUSE_ID, "another bundle id");
  check(upd_bundle_refusal(id, "3.0.0", id, "3.0.0", "3.0.0") == UPD_REFUSE_NOT_NEWER, "the same version");
  check(upd_bundle_refusal(id, "3.1.0", id, "3.0.5", "3.0.5") == UPD_REFUSE_NOT_NEWER, "an older version");
  check(upd_bundle_refusal(id, "3.0.0", id, "3.0.5", "3.1.0") == UPD_REFUSE_OFFERED, "older than the offer");
  check(upd_bundle_refusal(id, "3.0.0", id, "3.2.0", "3.1.0") == UPD_REFUSE_NONE, "newer than the offer");
  check(upd_bundle_refusal(id, "3.0.0", id, NULL, "3.1.0") == UPD_REFUSE_NOT_NEWER, "no version");
  check(upd_bundle_refusal(id, "3.0.0", NULL, "3.1.0", "3.1.0") == UPD_REFUSE_ID, "no bundle id");
  check(upd_bundle_refusal("", "3.0.0", "", "3.1.0", "3.1.0") == UPD_REFUSE_ID, "empty bundle ids");

  /* AltStore and SideStore links */
  const char *ipa = "https://github.com/betterstremio/origin/releases/download/v3.1.0/"
                    "io.github.betterstremio.origin_3.1.0_ios.ipa";
  const char *enc = "https%3A%2F%2Fgithub.com%2Fbetterstremio%2Forigin%2Freleases%2Fdownload%2Fv3.1.0%2F"
                    "io.github.betterstremio.origin_3.1.0_ios.ipa";
  char big[512];
  snprintf(big, sizeof big, "altstore://install?url=%s", enc);
  char ob[512];
  check(upd_sideload_url("altstore", ipa, ob, sizeof ob) && !strcmp(ob, big), "altstore link of a release IPA");
  snprintf(big, sizeof big, "sidestore://install?url=%s", enc);
  check(upd_sideload_url("sidestore", ipa, ob, sizeof ob) && !strcmp(ob, big), "sidestore link of a release IPA");
  url("altstore", "https://example.com/a b&c.ipa", NULL);
  url("altstore", "https://github.com/another/origin/releases/download/v3.1.0/Origin.ipa", NULL);
  url("altstore", "https://github.com/betterstremio/origin/releases/download/../Origin.ipa", NULL);
  url("altstore", "https://github.com/betterstremio/origin/releases/download/%2e%2e/Origin.ipa", NULL);
  url("altstore", "https://github.com/betterstremio/origin/releases/download/v3.1.0/Origin.ipa?x=.ipa", NULL);
  url("altstore", "https://example.com/a.ipa?x=1", NULL); /* (not ending in .ipa) */
  url("altstore", "http://example.com/a.ipa", NULL);
  url("altstore", "https://example.com/a.dmg", NULL);
  url("altstore", "", NULL);
  url("altstore", NULL, NULL);
  url("", ipa, NULL);
  char small[40];
  check(!upd_sideload_url("altstore", ipa, small, sizeof small), "a buffer too small");
  check(!upd_sideload_url("altstore", ipa, small, 0), "no buffer");

  char sn[16];
  upd_safe_name("3.1.0-rc1", sn, sizeof sn);
  check(!strcmp(sn, "3.1.0-rc1"), "a safe name stays");
  upd_safe_name("../../etc;rm", sn, sizeof sn);
  check(!strchr(sn, '/') && !strchr(sn, ';'), "no slash or semicolon in a safe name");
  upd_safe_name("", sn, sizeof sn);
  check(!strcmp(sn, "0"), "an empty version is 0");

  /* what the website's manifest may name */
  check(upd_ver_ok("3.2.1") && upd_ver_ok("10.0.123"), "a version x.y.z");
  check(!upd_ver_ok("") && !upd_ver_ok(NULL) && !upd_ver_ok("3.2") && !upd_ver_ok("3.2.1.4"), "not three numbers");
  check(!upd_ver_ok("3.2.1-rc1") && !upd_ver_ok("3.2.1 ") && !upd_ver_ok("v3.2.1") && !upd_ver_ok("3..1"),
        "no suffix, no gap");
  check(!upd_ver_ok("../../1.2.3") && !upd_ver_ok("1.2.3/../x") && !upd_ver_ok("1234567.0.0"),
        "no path, no huge number");
  const char *gh = "https://github.com/betterstremio/origin/releases/download/v3.2.1/x_3.2.1_windows_setup.exe";
  check(upd_url_ok(gh), "a release file on github.com");
  check(!upd_url_ok("http://github.com/a/b") && !upd_url_ok("ftp://github.com/a") && !upd_url_ok("file:///c:/a.exe"),
        "only https");
  check(!upd_url_ok("https://github.com.evil.example/a") && !upd_url_ok("https://github.com@evil.example/a") &&
            !upd_url_ok("https://evilgithub.com/a") && !upd_url_ok("https://github.com:444/a") &&
            !upd_url_ok("https://github.com"),
        "only the host github.com");
  check(!upd_url_ok("https://github.com/a b") && !upd_url_ok("https://github.com/a\r\nHost: x") &&
            !upd_url_ok("https://github.com/a\\b") && !upd_url_ok("") && !upd_url_ok(NULL),
        "no space, control character or backslash");

  /* only the exact names an update makes are cleaned up */
  check(upd_work_name_ok("origin-update-aB3dE9") && upd_work_name_ok("origin-update-000000"), "a work folder's name");
  check(!upd_work_name_ok("origin-update-") && !upd_work_name_ok("origin-update-abc") &&
            !upd_work_name_ok("origin-update-abcdefg") && !upd_work_name_ok("origin-update-ab.def") &&
            !upd_work_name_ok("origin-update-ab_def") && !upd_work_name_ok("my-origin-update-aB3dE9") &&
            !upd_work_name_ok("origin-update-aB3dE9/x") && !upd_work_name_ok(NULL),
        "not an update's work folder name");
  check(upd_leftover_app_ok(".Origin-new-3.2.1-4242.app") && upd_leftover_app_ok(".Origin-old-0-1.app"),
        "a leftover app's name");
  check(!upd_leftover_app_ok(".Origin-new-.app") && !upd_leftover_app_ok(".Origin-new-3.2-4242.app") &&
            !upd_leftover_app_ok(".Origin-new-3.2.1-42x.app") && !upd_leftover_app_ok(".Origin-new-3.2.1-.app") &&
            !upd_leftover_app_ok(".Origin-keep-3.2.1-42.app") && !upd_leftover_app_ok(".Origin-old-3.2.1-42.app.bak") &&
            !upd_leftover_app_ok(".Origin-old-my notes-42.app") && !upd_leftover_app_ok("Origin.app") &&
            !upd_leftover_app_ok(NULL),
        "not a leftover app's name");
#ifndef _WIN32
  { /* a work folder is busy while its owner holds the lock, free once the owner lets go (or ends) */
    char dir[] = "/tmp/updinst_XXXXXX";
    check(mkdtemp(dir) != NULL, "a work folder");
    check(!upd_dir_busy(dir), "no lock file: not busy (left to its age)");
    check(upd_work_marked(dir), "an empty folder (cut short at the start) counts as an update's");
    char other[400];
    snprintf(other, sizeof other, "%s/notes.txt", dir);
    FILE *nf = fopen(other, "w");
    check(nf != NULL, "a file of someone else's");
    if (nf)
      fclose(nf);
    check(!upd_work_marked(dir), "a folder with other things and none of an update's is not one");
    int fd = upd_dir_claim(dir);
    check(fd >= 0, "the owner takes the lock");
    check(upd_dir_busy(dir), "held: busy, whatever its age");
    check(upd_work_marked(dir), "the lock file marks it as an update's");
    check(upd_dir_claim(dir) < 0, "a second one cannot take it");
    close(fd);
    check(!upd_dir_busy(dir), "let go: free to sweep");
    char cmd[64];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd))
      fails++;
  }
#endif

  { /* a point of the release notes GitHub writes, as Settings > About shows it */
    static const struct {
      const char *in, *out;
    } N[] = {
      { "Home: rows in any order (#369) by @someone in https://github.com/o/r/pull/528",
        "Home: rows in any order (#369)" },
      { "Player: a source picked by hand stays by @a-b1 in https://github.com/o/r/pull/9",
        "Player: a source picked by hand stays" },
      { "Bump x by @dependabot[bot] in https://github.com/o/r/pull/9", "Bump x" },
      { "The whole button takes the click (#34, reported by @someone with the fix).",
        "The whole button takes the click (#34, reported by @someone with the fix)." },
      { "Links by @name in https://example.com open again", "Links by @name in https://example.com open again" },
      { "@someone made their first contribution in https://github.com/o/r/pull/9", NULL },
      { "", "" },
    };
    for (size_t i = 0; i < sizeof N / sizeof N[0]; i++) {
      char b[256];
      snprintf(b, sizeof b, "%s", N[i].in);
      int k = upd_note_clean(b);
      check(N[i].out ? k && !strcmp(b, N[i].out) : !k, N[i].in);
    }
  }

  printf(fails ? "FAILED: %d\n" : "all passed\n", fails);
  return fails != 0;
}
