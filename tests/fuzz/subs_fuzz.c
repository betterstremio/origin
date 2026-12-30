/* A short mutation fuzz of the subtitle readers (SRT, WebVTT, SubStation, YouTube timed text, any encoding, gzip): seed
   files, with bytes changed, cut and inserted, must read to some cues or to none, never crash (run under
   AddressSanitizer and UBSan by tests/fuzz/run.sh when SB_ASAN is set). Deterministic: the same seed, the same files.
 */
#include "core/subs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *seeds[] = {
  "1\n00:00:01,000 --> 00:00:02,000\nI <3 &#x41;&amp;&nbsp;\xc3\xa9\xe9\n2\n00:00:03,000 --> 00:00:04,000\n\nlate --> &#39;\n \n",
  "1\n00:00:01,000 --> 00:00:02,500\nHello <i>there</i>\n\n2\n00:00:03,000 --> 00:00:04,000\n{\\an8}Top\nline2\n\n",
  "WEBVTT\n\n00:01.000 --> 00:02.000 align:start\nHi\n\n01:00:00.000 --> 01:00:01.000\nx\n",
  "[Script Info]\nTitle: x\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\nDialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,{\\an8\\p1}m 0 0 l 1 1{\\p0}Hi\\NThere\\h\n",
  "<?xml version=\"1.0\"?><timedtext format=\"3\"><body><p t=\"1000\" d=\"2000\">Hi &amp; <s>there</s></p></body></timedtext>",
  "1\n2147483647:99:99,999 --> 2147483647:59:59,999\nHuge hours\n\n",
  "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\nDialogue: "
  "0,99999999:00:00.00,2147483647:00:00.00,Default,,0,0,0,,Huge hours\n",
  "{1}{1}25.000\n{25}{50}{y:i}Hello|there\n{75}{}Bye\n{100}{110}x\n",
  "[10][20]/Hello|there\n[30][]Bye\n[40][50]x\n",
  "00:00:01:Hello|there\n00:00:03:Bye\n00:00:05=x",
  "[SUBTITLE]\n00:00:01.00,00:00:02.00\nHello[br]there\n\n00:00:03.00,00:00:04.00\nBye\n",
  "1.\n00:00:01:500 --> 00:00:02;250 X1:1\n\\h< i >One</ i>\\N&eacute;&hellip;<br>{\\p1}m 0 0{\\p0}\n\n#2\n00:00:03,000 -->\nx\n",
  "<transcript><text start=\"1.5\" dur=\"2\">Hello &#39;x&#39;</text></transcript>",
};
static const char ZIP[] =
    "PK\003\004\024\000\000\000\010\000\214u\235]\231\214\2157\021\000\000\000\017\000\000\000\n\000\000\000readme.nfosO-Q\310,QH,Q\320\325\265S\250\000\000PK\003\004\024\000\000\000\010\000\214u\235]%\230\342X,\000\000\000K\000\000\000\014\000\000\000The Film.srt3\34420\260\002!C\035\003\003\003\005]];\005\250\200\021H\200\313#5''\237\213\313\010\246\314\030]\231\011X\231Se*\027\000PK\001\002\024\003\024\000\000\000\010\000\214u\235]\231\214\2157\021\000\000\000\017\000\000\000\n\000\000\000\000\000\000\000\000\000\000\000\200\001\000\000\000\000readme.nfoPK\001\002\024\003\024\000\000\000\010\000\214u\235]%\230\342X,\000\000\000K\000\000\000\014\000\000\000\000\000\000\000\000\000\000\000\200\0019\000\000\000The Film.srtPK\005\006\000\000\000\000\002\000\002\000r\000\000\000\217\000\000\000\013\000from a site";
static int timestamp_ranges(void) {
  static const char *bad[] = {
    "1\n99999999999:00:00,000 --> 99999999999:00:01,000\nOut of range\n",
    "WEBVTT\n\n00:99999999999.000 --> 00:99999999999.500\nOut of range\n",
    "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
    "Dialogue: 0,00:99999999999:00.00,00:99999999999:01.00,Default,,0,0,0,,Out of range\n",
    /* one past INT_MAX in each field, and a field far longer than any int */
    "1\n2147483648:00:00,000 --> 2147483648:00:01,000\nOut of range\n",
    "1\n00:2147483648:00,000 --> 00:2147483648:01,000\nOut of range\n",
    "1\n00:00:2147483648,000 --> 00:00:2147483649,000\nOut of range\n",
    "1\n00:00:00,000 --> 00:00:99999999999999999999999999999999,000\nOut of range\n",
    "WEBVTT\n\n2147483648:00:00.000 --> 2147483648:00:01.000\nOut of range\n",
    "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
    "Dialogue: 0,2147483648:00:00.00,2147483648:00:01.00,Default,,0,0,0,,Out of range\n",
    "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
    "Dialogue: 0,0:2147483648:00.00,0:2147483648:01.00,Default,,0,0,0,,Out of range\n",
  };
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    Cue *cues = NULL;
    int n = subs_parse(bad[i], &cues);
    subs_free(cues, n);
    if (n != 0) {
      fprintf(stderr, "out-of-range timestamp accepted for format %zu\n", i);
      return 0;
    }
  }
  return 1;
}
int main(int argc, char **argv) {
  if (!timestamp_ranges())
    return 1;
  unsigned long long it = argc > 1 ? strtoull(argv[1], 0, 10) : 30000;
  srand(argc > 2 ? atoi(argv[2]) : 1);
  for (unsigned long long k = 0; k < it; k++) {
    size_t pick = (size_t)rand() % (sizeof seeds / sizeof seeds[0] + 2);
    const char *s = pick < sizeof seeds / sizeof seeds[0] ? seeds[pick] : ZIP;
    size_t n = s == ZIP ? sizeof ZIP - 1 : strlen(s);
    unsigned char *b = malloc(n + 6 * 4100 + 16);
    memcpy(b, s, n);
    size_t len = n;
    int muts = 1 + rand() % 6;
    while (muts--) {
      switch (rand() % 7) {
      case 0:
        if (len)
          b[rand() % len] = rand();
        break;
      case 1:
        if (len)
          len = rand() % len;
        break;
      case 2: {
        size_t p = len ? rand() % len : 0;
        memmove(b + p + 1, b + p, len - p);
        b[p] = rand();
        len++;
      } break;
      case 3:
        if (len)
          b[rand() % len] ^= 1 << (rand() % 8);
        break;
      case 4:
        if (len > 4) {
          size_t p = rand() % (len - 2);
          b[p] = "<>{}\\,:\n\r- "[rand() % 11];
        }
        break;
      case 6: { /* a long run (a line, a tag, a number longer than any buffer the reader keeps) */
        size_t p = len ? rand() % len : 0, l = 100 + rand() % 4000;
        memmove(b + p + l, b + p, len - p);
        memset(b + p, "x<{0 \n,:-"[rand() % 10], l);
        len += l;
      } break;
      case 5:
        if (len > 2) {
          size_t p = rand() % len;
          size_t l = rand() % (len - p);
          memmove(b + p, b + p + l, len - p - l);
          len -= l;
        }
        break;
      }
    }
    b[len] = 0;
    Cue *c;
    int m;
    m = subs_parse_body_as(b, len, rand() % 3 ? 0 : 1250, &c);
    subs_free(c, m);
    unsigned char *z = malloc(len + 1);
    memcpy(z, b, len);
    z[len] = 0;
    m = subs_parse((char *)z, &c);
    subs_free(c, m);
    m = subs_parse_timedtext((char *)z, &c);
    subs_free(c, m);
    free(z);
    free(b);
  }
  puts("done");
  return 0;
}
