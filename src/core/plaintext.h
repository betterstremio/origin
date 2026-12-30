/* A name or a description as an addon passes it on from a web page: its markup out, its entities read. Only what is
   surely markup goes: "I <3 you", "a < b" and "<Unknown>" stay as they are. */
#ifndef SB_PLAINTEXT_H
#define SB_PLAINTEXT_H
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* the tag at s ("<br/>", "</p>", "<a href=\"…\">"): its length, 0 when it is none. gap: it parts words */
static inline size_t plain_tag(const char *s, int *gap) {
  static const char *const GAP[] = { "br", "p",  "div", "li", "ul",         "ol", "h1", "h2", "h3",
                                     "h4", "h5", "h6",  "hr", "blockquote", "tr", "td", "th", "table" };
  static const char *const IN[] = { "b",    "i",     "u",    "s",      "a",     "em",     "strong", "span",
                                    "font", "small", "code", "sub",    "sup",   "strike", "del",    "q",
                                    "cite", "img",   "ins",  "center", "tbody", "thead" };
  const char *p = s + 1;
  int shut = *p == '/', known = 0;
  p += shut;
  size_t l = 0;
  while (isalnum((unsigned char)p[l]))
    l++;
  *gap = 0;
  for (size_t i = 0; i < sizeof GAP / sizeof *GAP && !known; i++)
    known = *gap = strlen(GAP[i]) == l && !strncasecmp(p, GAP[i], l);
  for (size_t i = 0; i < sizeof IN / sizeof *IN && !known; i++)
    known = strlen(IN[i]) == l && !strncasecmp(p, IN[i], l);
  if (!l || !known)
    return 0;
  p += l;
  size_t in = strcspn(p, "<>");
  if (p[in] != '>')
    return 0;
  size_t sp = strspn(p, " \t\r\n/"); /* after its name nothing, or what it is told: name=value */
  if (sp < in && (!sp || shut || !memchr(p, '=', in)))
    return 0;
  return (size_t)(p + in + 1 - s);
}
/* the entity at s: its length, 0 when it is none; what it stands for into out, as UTF-8 (never longer than it) */
static inline size_t plain_entity(const char *s, char out[4], size_t *n) {
  static const struct {
    const char *name;
    unsigned c;
  } E[] = { { "amp", '&' },      { "lt", '<' },        { "gt", '>' },       { "quot", '"' },     { "apos", '\'' },
            { "nbsp", ' ' },     { "hellip", 0x2026 }, { "ndash", 0x2013 }, { "mdash", 0x2014 }, { "lsquo", 0x2018 },
            { "rsquo", 0x2019 }, { "ldquo", 0x201c },  { "rdquo", 0x201d }, { "laquo", 0xab },   { "raquo", 0xbb },
            { "iexcl", 0xa1 },   { "iquest", 0xbf },   { "middot", 0xb7 },  { "bull", 0x2022 },  { "deg", 0xb0 },
            { "copy", 0xa9 },    { "reg", 0xae },      { "trade", 0x2122 }, { "times", 0xd7 },   { "euro", 0x20ac },
            { "aacute", 0xe1 },  { "eacute", 0xe9 },   { "iacute", 0xed },  { "oacute", 0xf3 },  { "uacute", 0xfa },
            { "agrave", 0xe0 },  { "egrave", 0xe8 },   { "igrave", 0xec },  { "ograve", 0xf2 },  { "ugrave", 0xf9 },
            { "acirc", 0xe2 },   { "ecirc", 0xea },    { "icirc", 0xee },   { "ocirc", 0xf4 },   { "ucirc", 0xfb },
            { "auml", 0xe4 },    { "euml", 0xeb },     { "iuml", 0xef },    { "ouml", 0xf6 },    { "uuml", 0xfc },
            { "atilde", 0xe3 },  { "otilde", 0xf5 },   { "ntilde", 0xf1 },  { "ccedil", 0xe7 },  { "aring", 0xe5 },
            { "oslash", 0xf8 },  { "aelig", 0xe6 },    { "szlig", 0xdf },   { "Aacute", 0xc1 },  { "Eacute", 0xc9 },
            { "Iacute", 0xcd },  { "Oacute", 0xd3 },   { "Uacute", 0xda },  { "Agrave", 0xc0 },  { "Egrave", 0xc8 },
            { "Acirc", 0xc2 },   { "Ecirc", 0xca },    { "Auml", 0xc4 },    { "Ouml", 0xd6 },    { "Uuml", 0xdc },
            { "Ntilde", 0xd1 },  { "Ccedil", 0xc7 } };
  const char *p = s + 1;
  unsigned long c = 0;
  size_t l = 0;
  if (*p == '#') {
    int hex = p[1] == 'x' || p[1] == 'X';
    const char *d = p + 1 + hex;
    char *e;
    if (!(hex ? isxdigit((unsigned char)*d) : isdigit((unsigned char)*d)))
      return 0;
    c = strtoul(d, &e, hex ? 16 : 10);
    if (*e != ';' || c < 32 || (c > 126 && c < 160) || c > 0x10ffff || (c >= 0xd800 && c < 0xe000))
      return 0;
    l = (size_t)(e - p);
  } else {
    while (isalpha((unsigned char)p[l]) && l < 8)
      l++;
    for (size_t i = 0; i < sizeof E / sizeof *E && !c && p[l] == ';'; i++)
      if (strlen(E[i].name) == l && !strncmp(p, E[i].name, l))
        c = E[i].c;
    if (!c)
      return 0;
  }
  if (c == 0xa0)
    c = ' ';
  size_t k = 0;
  if (c < 0x80)
    out[k++] = (char)c;
  else {
    int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    out[k++] = (char)((more == 1 ? 0xc0 : more == 2 ? 0xe0 : 0xf0) | (c >> (6 * more)));
    while (more--)
      out[k++] = (char)(0x80 | ((c >> (6 * more)) & 0x3f));
  }
  *n = k;
  return l + 2;
}
/* in place: it never grows. Once for each text, as it comes in: "&amp;lt;" stands for "&lt;", not for "<" */
static inline void plain_text(char *s) {
  char *in = s + strcspn(s, "<&"), *o = in;
  if (!*in)
    return;
  while (*in) {
    size_t l = 0, n = 0;
    int gap = 0;
    char u[4];
    if (*in == '<')
      l = plain_tag(in, &gap);
    else if (*in == '&')
      l = plain_entity(in, u, &n);
    if (!l) {
      *o++ = *in++;
      continue;
    }
    in += l;
    if (gap && o > s && !isspace((unsigned char)o[-1]) && !isspace((unsigned char)*in))
      *o++ = ' ';
    memcpy(o, u, n);
    o += n;
  }
  while (o > s && isspace((unsigned char)o[-1])) /* (the last </p>) */
    o--;
  *o = 0;
}
#endif
