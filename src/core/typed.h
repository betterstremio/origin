#ifndef SB_TYPED_H
#define SB_TYPED_H
#include <stddef.h>
#include <string.h>

/* What a viewer typed or pasted, made ready to be used: an address or an e-mail does not begin or end with a space, a
   line end or one of the marks no one sees (copied along with a text, from right-to-left pages above all) */
static inline size_t typed_mark(const unsigned char *s) { /* the length of such a mark at s, 0 for none */
  if (*s && *s <= ' ')
    return 1;
  if (s[0] == 0xc2 && s[1] == 0xa0)
    return 2; /* U+00A0 */
  if (s[0] == 0xe2 && s[1] == 0x80 && ((s[2] >= 0x8b && s[2] <= 0x8f) || (s[2] >= 0xa8 && s[2] <= 0xaf)))
    return 3; /* U+200B to U+200F, U+2028 to U+202F */
  if (s[0] == 0xe2 && s[1] == 0x81 && s[2] >= 0xa0 && s[2] <= 0xaf)
    return 3; /* U+2060 to U+206F */
  if (s[0] == 0xef && s[1] == 0xbb && s[2] == 0xbf)
    return 3; /* U+FEFF */
  return 0;
}
static inline void typed_tidy(char *s) {
  size_t a = 0, k, end = 0;
  while ((k = typed_mark((unsigned char *)s + a)))
    a += k;
  for (size_t i = a; s[i]; i += k ? k : 1)
    if (!(k = typed_mark((unsigned char *)s + i)))
      end = i + 1;
  if (end < a)
    end = a;
  memmove(s, s + a, end - a);
  s[end - a] = 0;
}
/* the digits of an Arabic, Persian or full-width keyboard as 0 to 9, for a number, a PIN or a server */
static inline void typed_digits(char *s) {
  const unsigned char *p = (const unsigned char *)s;
  char *o = s;
  while (*p) {
    if (p[0] == 0xd9 && p[1] >= 0xa0 && p[1] <= 0xa9) {
      *o++ = (char)('0' + p[1] - 0xa0);
      p += 2;
    } else if (p[0] == 0xdb && p[1] >= 0xb0 && p[1] <= 0xb9) {
      *o++ = (char)('0' + p[1] - 0xb0);
      p += 2;
    } else if (p[0] == 0xef && p[1] == 0xbc && p[2] >= 0x90 && p[2] <= 0x99) {
      *o++ = (char)('0' + p[2] - 0x90);
      p += 3;
    } else
      *o++ = (char)*p++;
  }
  *o = 0;
}
#endif
