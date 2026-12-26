/* subfont.h : the subtitle font the viewer chose (Settings > Subtitles > Subtitle font), as the weight code the text
   functions take. Stored: "subsFont" = onest (the default), another id of core/subfonts.h, or system; for system
   also "subsFontName" (the family) and "subsFontPath" (its file; a collection's face is found again from them). */
#ifndef SB_SUBFONT_H
#define SB_SUBFONT_H
/* the weight to draw subtitle text with: 600 (Onest), TEXT_ATKINSON_SEMIBOLD, or the code of the system font chosen. A
   system font whose file is gone, or cannot be mapped, draws in Onest. Cheap: read again when a setting changes. */
int subfont_weight(void);
/* the system font as the settings hold it: 1 and its family when it can still be used, 0 when it cannot (gone) */
int subfont_system_ok(char *family, int cap);
float subfont_leading(void); /* from one line to the next, times the size (core/subfonts.h) */
/* the file of the Arabic font chosen among the app's own (Cairo, Amiri), for styled subtitles (ui/asssubs.c); "" when
   the choice is another one. Main thread */
const char *subfont_arabic_file(void);
#endif
