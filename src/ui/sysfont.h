/* sysfont.h : the fonts a device has installed, for Settings > Subtitles > Subtitle font. Pure C (no FreeType, no
   HarfBuzz): a font file's table directory and name table are read with stdio, so tests/sysfont can run it alone.
   Nothing is bundled and nothing is opened beyond those few tables until a font is chosen (ui/text.c maps that one). */
#ifndef SB_SYSFONT_H
#define SB_SYSFONT_H
#include <stddef.h>

#define SYSFONT_MAX 400 /* families listed: more than any desktop's Latin families, and a TV's list is a tenth of it */
#define SYSFONT_FILE_MAX (64u << 20) /* a larger file (a CJK collection) is left out: a TV has little to spare for it */
#define SYSFONT_FACES 64 /* faces read from one collection */

/* one face of a file: its family (the typographic one, else the legacy one), weight class, style and whether it has
   outlines (glyf or CFF: a colour-bitmap-only font cannot be drawn by the subtitle renderer) */
typedef struct {
  char family[72];
  int weight, italic, outline, index;
} SysFace;
/* one family as the picker lists it: the file that holds its regular face, and which face of a collection that is */
typedef struct {
  char family[72];
  char path[400];
  int index;
} SysFont;

/* 1 where the platform lets an app read the system's font files (macOS, Windows, Linux, webOS, Tizen, Android), 0 on
   iOS and tvOS (their fonts are not for apps to read) */
int sysfont_supported(void);
/* the faces of a TTF, OTF or TTC at path (at most max); 0 for a file that is not one, is truncated or too large */
int sysfont_faces(const char *path, SysFace *out, int max);
/* 1 for a family the picker never offers: symbols, emoji, icons and the system's hidden fonts */
int sysfont_skip_family(const char *family);
/* which of faces[0..n) is the upright regular one (closest to weight 400, with outlines); -1 when none can be drawn */
int sysfont_regular_face(const SysFace *faces, int n);
/* the families in dirs (searched down to three levels), one per family name, sorted by name, at most max; returns how
   many. A bold or italic file adds nothing when the family has a regular one */
int sysfont_scan(const char *const *dirs, int ndirs, SysFont *out, int max);
/* the device's list: scanned on the first call (never at start), then kept. *n: how many (0 where unsupported) */
const SysFont *sysfont_list(int *n);
void sysfont_reset(void); /* forget the list: the next sysfont_list scans again */
/* the choice kept as family + file, found again: the file when it still holds the family, else the same family
   wherever the device has it now. 0 when the device no longer has it (the caller uses Onest) */
int sysfont_resolve(const char *family, const char *path, SysFont *out);
#endif
