#include "core/subs_charset.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static size_t put_utf8(char *o, unsigned c) {
  if (c < 0x80) {
    o[0] = (char)c;
    return 1;
  }
  if (c < 0x800) {
    o[0] = (char)(0xc0 | c >> 6);
    o[1] = (char)(0x80 | (c & 63));
    return 2;
  }
  o[0] = (char)(0xe0 | c >> 12);
  o[1] = (char)(0x80 | ((c >> 6) & 63));
  o[2] = (char)(0x80 | (c & 63));
  return 3;
}
/* the n bytes at b read the way subs_charset says, as UTF-8, must be the text want (a UTF-8 literal); a file that is
   already UTF-8 is just left as it is, so for it only the verdict counts */
static int check(const char *name, const unsigned char *b, size_t n, int cs, const char *want) {
  int got = subs_charset(b, n);
  char out[1024];
  size_t o = 0;
  for (size_t i = 0; got != SUBS_CS_UTF8 && i < n; i++)
    o += put_utf8(out + o, subs_charset_cp(got, b[i]));
  out[o] = 0;
  int ok = got == cs && (cs == SUBS_CS_UTF8 || !strcmp(out, want));
  printf("%s %s (charset %d, wanted %d)\n", ok ? "ok  " : "FAIL", name, got, cs);
  if (!ok && got != SUBS_CS_UTF8)
    printf("     got  %s\n     want %s\n", out, want);
  return ok;
}
#define CASE(name, bytes, cs, text) check(name, (const unsigned char *)bytes, sizeof bytes - 1, cs, text)

int main(void) {
  int ok = 1;
  /* Russian, Windows-1251: "Привет, как дела? Я ещё не знаю, что сказать." */
  ok &= CASE(
      "cp1251 Russian",
      "\xcf\xf0\xe8\xe2\xe5\xf2, \xea\xe0\xea \xe4\xe5\xeb\xe0? \xdf \xe5\xf9\xb8 \xed\xe5 \xe7\xed\xe0\xfe, \xf7\xf2\xee "
      "\xf1\xea\xe0\xe7\xe0\xf2\xfc.",
      SUBS_CS_1251, "Привет, как дела? Я ещё не знаю, что сказать.");
  /* the same inside an SRT block, time code and all */
  ok &= CASE(
      "cp1251 in an SRT block",
      "1\r\n00:00:01,000 --> 00:00:03,500\r\n\xc4\xe0, \xff \xe3\xee\xf2\xee\xe2. \x97 \xcd\xf3 \xed\xe0\xea\xee\xed\xe5\xf6.\r\n",
      SUBS_CS_1251, "1\r\n00:00:01,000 --> 00:00:03,500\r\nДа, я готов. — Ну наконец.\r\n");
  /* Polish, Windows-1250: "Zażółć gęślą jaźń, dzień dobry." (ż ó ć ę ś ą ź ń) */
  ok &= CASE("cp1250 Polish",
             "Za\xbf\xf3\xb3\xe6 g\xea\x9cl\xb9 ja\x9f\xf1, dzie\xf1 dobry. S\xb3ysza\xb3"
             "e\x9c?",
             SUBS_CS_1250, "Zażółć gęślą jaźń, dzień dobry. Słyszałeś?");
  /* Czech, Windows-1250: "Příliš žluťoučký kůň úpěl ďábelské ódy." */
  ok &= CASE("cp1250 Czech",
             "P\xf8\xedli\x9a \x9e"
             "lu\x9d"
             "ou\xe8k\xfd k\xf9\xf2 \xfap\xecl \xef\xe1"
             "belsk\xe9 \xf3"
             "dy.",
             SUBS_CS_1250, "Příliš žluťoučký kůň úpěl ďábelské ódy.");
  /* Slovak/Czech prose, Windows-1250: "Nechci to ještě jednou slyšet. Řekl jsem, že přijdu zítra, a také přijdu." */
  ok &= CASE("cp1250 Czech prose",
             "Nechci to je\x9a"
             "t\xec jednou sly\x9a"
             "et. \xd8"
             "ekl jsem, \x9e"
             "e p\xf8ijdu z\xedtra, a tak\xe9 p\xf8ijdu.",
             SUBS_CS_1250, "Nechci to ještě jednou slyšet. Řekl jsem, že přijdu zítra, a také přijdu.");
  /* French, Windows-1252: "Où est-ce que ça s'est passé, à la fin ? Très bien, j’ai eu de la chance, « merci » !" */
  ok &= CASE("cp1252 French",
             "O\xf9 est-ce que \xe7"
             "a s'est pass\xe9, \xe0 la fin ? Tr\xe8s bien, j\x92"
             "ai eu de la chance, \xab merci \xbb !",
             SUBS_CS_1252, "Où est-ce que ça s'est passé, à la fin ? Très bien, j’ai eu de la chance, « merci » !");
  /* French with a single Š in a name, and lots of è: still 1252 */
  ok &= CASE("cp1252 French with one S-caron",
             "M\xe8re et p\xe8re, \x8aimek est l\xe0. Tr\xe8s \xe9"
             "l\xe8ve.",
             SUBS_CS_1252, "Mère et père, Šimek est là. Très élève.");
  /* Spanish, Windows-1252: ¿ and ñ are bytes 1250 reads as ż and ń */
  ok &= CASE("cp1252 Spanish",
             "\xbf"
             "Qu\xe9 est\xe1s haciendo, ni\xf1o? \xa1"
             "Ma\xf1"
             "ana lo sabr\xe1s!",
             SUBS_CS_1252, "¿Qué estás haciendo, niño? ¡Mañana lo sabrás!");
  /* English with a pound and curly quotes */
  ok &= CASE("cp1252 English",
             "It cost \xa3"
             "5, he said. \x93Well\x94 \x97 he left.",
             SUBS_CS_1252, "It cost £5, he said. “Well” — he left.");
  /* UTF-8 (Russian, Polish, French) and plain ASCII stay as they are */
  ok &= CASE("utf8 Russian", "\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82", SUBS_CS_UTF8, "");
  ok &= CASE("utf8 Polish", "Za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87 g\xc4\x99\xc5\x9bl\xc4\x85", SUBS_CS_UTF8, "");
  ok &= CASE("utf8 French",
             "O\xc3\xb9 est-ce que \xc3\xa7"
             "a s'est pass\xc3\xa9 ?",
             SUBS_CS_UTF8, "");
  ok &= CASE("ascii", "Hello, how are you?\r\n", SUBS_CS_UTF8, "");
  /* the known corners of the tables */
  assert(subs_charset_cp(SUBS_CS_1251, 0xa8) == 0x0401 && subs_charset_cp(SUBS_CS_1251, 0xb8) == 0x0451);
  assert(subs_charset_cp(SUBS_CS_1251, 0xc0) == 0x0410 && subs_charset_cp(SUBS_CS_1251, 0xff) == 0x044f);
  assert(subs_charset_cp(SUBS_CS_1250, 0x8a) == 0x0160 && subs_charset_cp(SUBS_CS_1250, 0xff) == 0x02d9);
  assert(subs_charset_cp(SUBS_CS_1252, 0x80) == 0x20ac && subs_charset_cp(SUBS_CS_1252, 0xe9) == 0xe9);
  assert(subs_charset_cp(SUBS_CS_1252, 'A') == 'A');
  puts(ok ? "charset: all passed" : "charset: FAILED");
  return ok ? 0 : 1;
}
