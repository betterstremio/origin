/* NZB files (the XML index of a Usenet post): its files, each one's articles in order, and the password a release may
   name. Pure code: no I/O, any thread. */
#ifndef SB_NZB_H
#define SB_NZB_H
#include <stddef.h>

typedef struct {
  int number; /* the part's number (1..) */
  long bytes; /* its size as posted (encoded) */
  char *msgid; /* the Message-ID, without its angle brackets */
} NzbSeg;
enum { NZB_OTHER = 0, NZB_MEDIA, NZB_RAR, NZB_PAR2 };
typedef struct {
  char subject[512];
  char name[256]; /* the file's name from the subject (the quoted part, else a word with a known extension); "" */
  long long bytes; /* the parts' posted sizes added up (a little over the file's own: yEnc adds about 2%) */
  NzbSeg *segs; /* by number, no number twice */
  int nsegs;
  int kind; /* NZB_* from the name */
  int vol; /* a RAR volume's place from its name (name.rar or .part01.rar 0, .r00 1...), -1 when it does not say */
} NzbFile;
typedef struct {
  NzbFile *files;
  int n;
  char password[128]; /* <meta type="password">: the release's archives are encrypted (not playable here) */
} Nzb;
/* 1 when xml holds at least one file with parts; out is then nzb_free'd by the caller (on 0 nothing is left to free) */
int nzb_parse(const char *xml, size_t n, Nzb *out);
void nzb_free(Nzb *z);
int nzb_kind(const char *name); /* NZB_* by the name's extension */
int nzb_rar_vol(const char *name); /* see NzbFile.vol */
size_t nzb_rar_set(const char *name); /* how much of a volume's name is its archive's ("a.part01.rar", "a.r00": "a") */
/* a name's extension is a video container a player opens (mkv, mp4, avi, m4v, mov, ts, m2ts, webm, wmv, mpg) */
int nzb_is_media_name(const char *name);
#endif
