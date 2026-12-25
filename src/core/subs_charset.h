#pragma once
#include <stddef.h>

/* What a subtitle file's bytes are, when they are not UTF-16: UTF-8 (ASCII included), or one of the Windows code pages
   old SRT files are saved in. Pure functions: no state, no I/O */
enum { SUBS_CS_UTF8, SUBS_CS_1252, SUBS_CS_1250, SUBS_CS_1251 };

/* the code page of the n bytes at b: the one the viewer chose for the track (legacy: SUBS_CS_1250 or SUBS_CS_1251),
   else SUBS_CS_UTF8 when they are UTF-8 (a few broken bytes among many good characters still are), else SUBS_CS_1252 */
int subs_charset(const unsigned char *b, size_t n, int legacy);
/* the Unicode code point of byte c read as code page cs (a SUBS_CS_ value other than UTF8); U+FFFD where undefined */
unsigned subs_charset_cp(int cs, unsigned char c);
/* the bytes of the UTF-8 character at b (n left), 0 when there is no valid one */
size_t subs_utf8_len(const unsigned char *b, size_t n);
