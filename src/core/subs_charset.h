#pragma once
#include <stddef.h>

/* What a subtitle file's bytes are, when they are not UTF-16: UTF-8 (ASCII included), or one of the Windows code pages
   old SRT files are saved in. Pure functions: no state, no I/O */
enum {
  SUBS_CS_UTF8,
  SUBS_CS_1252,
  SUBS_CS_1250,
  SUBS_CS_1251,
  SUBS_CS_1253,
  SUBS_CS_1254,
  SUBS_CS_1255,
  SUBS_CS_1256,
  SUBS_CS_1257,
  SUBS_CS_874,
  SUBS_CS_ISO2, /* ISO-8859-2, only found by itself where 1250 was guessed */
  SUBS_CS_GUESS = 0x100 /* with one of them: it only goes by the track's language, UTF-8 goes before it */
};

/* the code page of the n bytes at b: the one the viewer chose for the track (legacy: SUBS_CS_1250 on), else
   SUBS_CS_UTF8 when they are UTF-8 (a few broken bytes among many good characters still are), else the one guessed from
   the language (legacy with SUBS_CS_GUESS) when the bytes look like it, else SUBS_CS_1252 */
int subs_charset(const unsigned char *b, size_t n, int legacy);
/* what to read a track of this language as before the viewer says: SUBS_CS_1252, or a page with SUBS_CS_GUESS */
int subs_charset_lang(const char *lang);
int subs_charset_page(int cs); /* its number: 1252, 1250... */
/* the Unicode code point of byte c read as code page cs (a SUBS_CS_ value other than UTF8); U+FFFD where undefined */
unsigned subs_charset_cp(int cs, unsigned char c);
/* UTF-8 text (n bytes at b) that some program made by reading a file in the wrong page ("QuÃ©", "Ïðèâåò"), turned back
   into the bytes it was made from: written to out (n bytes of room), their number returned. 0: b is what it seems.
   legacy: as for subs_charset */
size_t subs_charset_undo(const unsigned char *b, size_t n, int legacy, unsigned char *out);
/* the bytes of the UTF-8 character at b (n left), 0 when there is no valid one */
size_t subs_utf8_len(const unsigned char *b, size_t n);
