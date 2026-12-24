/* yEnc, the encoding of binary posts on Usenet: one article's body (dot-unstuffed, lines ending in CRLF or LF) decoded
   into bytes, its header lines read and its CRC32 checked. Pure code: no I/O, any thread. */
#ifndef SB_YENC_H
#define SB_YENC_H
#include <stddef.h>

typedef struct {
  long long size; /* =ybegin size: the whole file's */
  long long begin, end; /* =ypart begin and end, 1-based and inclusive; 0 when the post is in one part */
  int part, total;
  char name[256]; /* =ybegin name: the file's name as posted (often obfuscated) */
  unsigned crc;
  int hasCrc; /* the part's pcrc32 (or crc32 for a single part), checked when there */
} YencInfo;
enum { YENC_OK = 0, YENC_NOHEAD = -1, YENC_NOEND = -2, YENC_CRC = -3, YENC_SIZE = -4, YENC_ROOM = -5 };
/* decodes in[0..n) into out (cap bytes; a part is never larger than its encoded text); *outLen: the bytes written.
   YENC_OK, or why it failed: no =ybegin line, no =yend, a CRC that does not match, a size that does not match the
   header's, or out too small */
int yenc_decode(const char *in, size_t n, unsigned char *out, size_t cap, size_t *outLen, YencInfo *info);
/* reads the =ybegin and =ypart lines alone (no body needed): 1 when there is a =ybegin line */
int yenc_head(const char *in, size_t n, YencInfo *info);
const char *yenc_why(int err); /* the error for the log */
#endif
