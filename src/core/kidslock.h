/* Kids profiles: the profiles a parent marked for a child, kept on this device for a Stremio account's profiles and a
   Nuvio account's ("kidsProfiles": per account and profile, the age ceiling, whether Live TV is allowed and a hash of
   the parent's PIN). While a marked profile is in use the app is restricted: only what the ceiling lets through, and no
   way to another profile without the PIN. The profile in use is held by name ("on"), so a list that a refresh or a sync
   replaces cannot end it. Every change is written to disk before it returns.
   The single lock of 3.3.15 ("deviceKidsLock") keeps holding, and becomes the mark of the profile it was set for. */
#ifndef SB_KIDSLOCK_H
#define SB_KIDSLOCK_H

int device_kids_active(void); /* a Kids profile is in use */
int device_kids_limit(void); /* its age ceiling, -1 when none is in use */
int device_kids_live(void); /* the parent allowed Live TV channels */
int device_kids_pin_ok(const char *pin); /* its parent's PIN (false when none is in use) */
int device_kids_marked(int index); /* that profile of the account in use is a Kids profile */
/* The profile in use (index) becomes a Kids profile; pin: the parent's, new, 4 to 8 digits. 1: saved, and restricted
   from now on. 0: refused (not the profile in use, a PIN that is not one, already a Kids profile). -1: not saved, and
   nothing changed */
int device_kids_start(int index, int age, int live, const char *pin);
/* The profile in use is held when it is a marked one, and an old lock turned into a mark; after a start, a sign-in and
   a switch, and now and then (nothing is written when there is nothing to change) */
void device_kids_sync(void);

/* The parent is here: the right PIN was typed. 1: yes, until device_kids_parent_end. 0: wrong PIN, or no Kids profile
   in use. -2: too many wrong PINs, the PIN was not tried (device_kids_exit_wait: seconds left). After 5 wrong PINs in a
   row each one adds a wait, 30 s doubling up to 32 min, which a restart does not reset. The app stays restricted
   meanwhile: only the calls below work, and choosing another profile */
int device_kids_open(const char *pin);
int device_kids_exit_wait(void);
int device_kids_parent(void);
void device_kids_parent_end(void);
/* 1: saved. 0: no parent here. -1: not saved, and nothing changed */
int device_kids_set(int age, int live);
int device_kids_new_pin(const char *pin);
int device_kids_stop(void); /* the profile in use is no longer a Kids profile */
int device_kids_let_go(void); /* before another profile is chosen: this one is no longer held (it stays marked) */

void device_kids_forget(const char *scopePrefix); /* profiles that were removed: their marks too */
#endif
