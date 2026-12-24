/* RAR archives stored without compression (the usual way a film is posted to Usenet: "-m0", split in volumes), read
   only as far as where each file's bytes are: RAR 4 and RAR 5 block headers, never the data. A file that is compressed
   or encrypted is reported as such, so the caller can say why it cannot play. Pure code: no I/O, any thread. */
#ifndef SB_RAR_H
#define SB_RAR_H
#include <stddef.h>

typedef struct {
  int version; /* 4 or 5 */
  int volume; /* the archive says it is one of several volumes */
  int first; /* ... and that this one is the first (RAR 4; RAR 5: no volume number) */
  int volNum; /* RAR 5's volume number (0 the first), -1 when not said */
  int encHeaders; /* the headers themselves are encrypted: nothing can be read */
} RarArc;
typedef struct {
  char name[256];
  long long dataAt; /* where the file's bytes start in this volume */
  long long packed; /* how many of them are in this volume */
  long long size; /* the whole file's size, unpacked */
  int splitBefore, splitAfter; /* it began in the volume before / goes on in the next one */
  int stored, encrypted, dir; /* stored: no compression (method 0) */
} RarEntry;
/* the largest size a header may give (a file's, a block's data): far over any real volume, and low enough that adding a
   header's size and an offset in the volume to it cannot overflow. A header over it is RAR_BAD */
#define RAR_SIZE_MAX (1LL << 60)
enum { RAR_FILE = 1, RAR_SKIP = 2, RAR_END = 3, RAR_SHORT = 0, RAR_BAD = -1 };
/* b: a volume's first n bytes. 1 when it is a RAR archive (*next: where the first block after the main header is),
   0 when it is not (or b is too short), and a with what the main header says */
int rar_open(const unsigned char *b, size_t n, RarArc *a, long long *next);
/* the block that starts at volume offset at (b holds n bytes from there): RAR_FILE (e filled), RAR_SKIP (another kind
   of block), RAR_END (the archive's end); *next is where the next block starts. RAR_SHORT: b ends inside the header,
   read more; RAR_BAD: not a block (a broken header, or a check that fails) */
int rar_block(const RarArc *a, const unsigned char *b, size_t n, long long at, RarEntry *e, long long *next);
#endif
