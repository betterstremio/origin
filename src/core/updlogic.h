/* The parts of the Apple updates that need no system call, so that a test can run them (tests/updinst): the version
   order, the checksum compare, which .app of a mounted disk image is the new one, whether the running app may replace
   itself where it is, and the AltStore / SideStore install links. */
#ifndef SB_UPDLOGIC_H
#define SB_UPDLOGIC_H
#include <stddef.h>

/* x.y.z compared number by number (a missing or non-numeric part is 0, so "3.1.0-test" is 3.1.0): -1, 0 or 1 */
int upd_ver_cmp(const char *a, const char *b);

/* 1 when got and want are the same SHA-256 as 64 hex digits (either case) */
int upd_sha_match(const char *got, const char *want);

/* the new app in a disk image's top folder, from its entry names: the only "*.app" that is not hidden; with several, the
   one named prefer ("Origin.app"); with none, or several and no match, none. 1 and the name in out, or 0 */
int upd_pick_app(const char *const *names, int n, const char *prefer, char *out, size_t cap);

/* why a running app cannot replace itself where it is (UPD_BLOCK_*), 0 when it can. path: its bundle's real path;
   readOnly: its volume is mounted read-only; writable: the folder that holds it is writable by the user */
enum { UPD_BLOCK_NONE = 0, UPD_BLOCK_NOT_APP, UPD_BLOCK_TEMPORARY, UPD_BLOCK_READONLY, UPD_BLOCK_FOLDER };
int upd_bundle_blocker(const char *path, int readOnly, int writable);

/* what the new bundle's Info.plist must say for the swap to go on (UPD_REFUSE_*), 0 when it may: the same bundle id as the
   running app and a version above the running one, and above all the version the release offered */
enum { UPD_REFUSE_NONE = 0, UPD_REFUSE_ID, UPD_REFUSE_NOT_NEWER, UPD_REFUSE_OFFERED };
int upd_bundle_refusal(const char *runId, const char *runVer, const char *newId, const char *newVer,
                       const char *offeredVer);

/* "<scheme>://install?url=<the IPA's address, percent-encoded>": the link that has AltStore (scheme "altstore") or
   SideStore ("sidestore") fetch and install the IPA. 1 when written, 0 for an address that is not an https .ipa (the
   hand-off is only tried with the IPA's own address) or a buffer too small */
int upd_sideload_url(const char *scheme, const char *ipaUrl, char *out, size_t cap);

/* a version a name can hold ("3.1.0"): the characters that are safe in a path, else "0" */
void upd_safe_name(const char *ver, char *out, size_t cap);

/* 1 when ver is exactly "x.y.z": three numbers of 1 to 6 digits, nothing else (what a release's file name carries) */
int upd_ver_ok(const char *ver);

/* 1 when url is an https address on the host where the releases' files live (github.com), with no user name, no space and
   no control character in it; otherwise 0 */
int upd_url_ok(const char *url);

/* An update's work folder is owned by the process that made it, for as long as that process holds a lock on the ".lock"
   file in it (the system drops the lock when the process ends, however it ends). upd_dir_claim makes the file and locks it:
   it returns the descriptor, to keep open until the folder is removed, or -1. upd_dir_busy: 1 when a lock on that folder's
   file is held by someone else; 0 when there is no such file or no one holds it (a folder with no ".lock" is left to its
   age alone) */
int upd_dir_claim(const char *dir);
int upd_dir_busy(const char *dir);

/* The names an update makes, and only those are cleaned up after it was cut short: "origin-update-" and the six letters or
   digits mkdtemp adds (the work folder), and ".Origin-new-<version>-<pid>.app" / ".Origin-old-<version>-<pid>.app" with a
   version "x.y.z" (or "0") and a number. upd_work_marked: the folder holds what an update puts there (".lock",
   "Origin.dmg" or "mnt"), or nothing at all (cut short between making it and the first file) */
int upd_work_name_ok(const char *name);
int upd_leftover_app_ok(const char *name);
int upd_work_marked(const char *dir);

/* one point of a release's notes, as plain text: what GitHub's generated notes put after a pull request's title goes
   (" by @someone in https://..."). 0 when the point is no change ("@someone made their first contribution in ...") */
int upd_note_clean(char *s);
#endif
