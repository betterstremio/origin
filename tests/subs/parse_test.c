/* The SRT and WebVTT reader (subs_parse_body) with files as people make them. Each cue is written as
   "start-end text" ("^" before the text of one at the top), line breaks as "/", the cues joined by " | ". */
#include "core/subs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failed;
static void check_n(const char *name, const char *file, size_t len, const char *want) {
  Cue *c = NULL;
  int n = subs_parse_body((const unsigned char *)file, len, &c);
  char got[1000] = "";
  size_t o = 0;
  for (int i = 0; i < n && o + 200 < sizeof got; i++) {
    o += (size_t)snprintf(got + o, sizeof got - o, "%s%g-%g %s", i ? " | " : "", c[i].s, c[i].e, c[i].top ? "^" : "");
    for (const char *t = c[i].t; *t && o + 1 < sizeof got; t++)
      got[o++] = *t == '\n' ? '/' : *t;
    got[o] = 0;
  }
  subs_free(c, n);
  int ok = !strcmp(got, want);
  printf("%s %s\n", ok ? "ok  " : "FAIL", name);
  if (!ok)
    printf("     got  %s\n     want %s\n", got, want);
  failed += !ok;
}
static void check(const char *name, const char *file, const char *want) {
  check_n(name, file, strlen(file), want);
}
#define A "00:00:01,000 --> 00:00:02,000\n"
#define B "00:00:03,000 --> 00:00:04,000\n"

int main(void) {
  check("SRT", "1\n" A "Hello\nthere\n\n2\n" B "Bye\n", "1-2 Hello/there | 3-4 Bye");
  check("SRT, Windows line ends",
        "1\r\n00:00:01,000 --> 00:00:02,000\r\nHello\r\n\r\n2\r\n00:00:03,000 --> "
        "00:00:04,000\r\nBye\r\n",
        "1-2 Hello | 3-4 Bye");
  check("WebVTT with settings, a name, a note",
        "WEBVTT\n\nNOTE made by hand\n\nintro\n00:01.000 --> 00:02.000 align:start line:0\n<v Bob>Hi</v>\n\n"
        "NOTE 2\n\n01:00:00.000 --> 01:00:01.000\n<00:00:01.500><c.y>x</c>\n",
        "1-2 ^Hi | 3600-3601 x");
  check("tags go, the place stays", "1\n" A "{\\an8}<i>Top</i> <font color=\"#fff\">x</font>\n", "1-2 ^Top x");
  check("other places are the foot", "1\n" A "{\\an2}Foot\n\n2\n" B "{\\fad(1,2)\\an9}Corner\n",
        "1-2 Foot | 3-4 ^Corner");
  check("the old way to say it", "1\n" A "{\\a6}Top\n\n2\n" B "{\\a2}Foot \\an8\n", "1-2 ^Top | 3-4 Foot \\an8");
  check("WebVTT lines",
        "WEBVTT\n\n00:01.000 --> 00:02.000 line:10%\nTop\n\n00:03.000 --> 00:04.000 position:50% line:85%\nFoot\n\n"
        "00:05.000 --> 00:06.000 line:-1\nLast\n",
        "1-2 ^Top | 3-4 Foot | 5-6 Last");
  check("SubStation",
        "[Script Info]\n[Events]\nDialogue: 0,0:00:01.00,0:00:02.00,D,,0,0,0,,{\\an8\\i1}Sign\n"
        "Dialogue: 0,0:00:03.00,0:00:04.00,D,,0,0,0,,Talk\n",
        "1-2 ^Sign | 3-4 Talk");
  check("a SubStation style at the top",
        "[V4+ Styles]\nFormat: Name, Fontname, Alignment, Encoding\nStyle: Default,Arial,2,1\n"
        "Style: Narrator , Arial, 8 ,1\n[Events]\nFormat: Layer, Start, End, Style, Text\n"
        "Dialogue: 0,0:00:01.00,0:00:02.00,Narrator,Long ago, far away\n"
        "Dialogue: 0,0:00:03.00,0:00:04.00,Narrator,{\\an2}Down here\n"
        "Dialogue: 0,0:00:05.00,0:00:06.00,Default,Talk\nDialogue: 0,0:00:07.00,0:00:08.00,Other,More\n",
        "1-2 ^Long ago, far away | 3-4 Down here | 5-6 Talk | 7-8 More");
  check("the same in the older format, with no order of its own",
        "[V4+ Styles]\nStyle: T,Arial,20,&H0,&H0,&H0,&H0,0,0,0,0,100,100,0,0,1,1,0,8,10,10,10,1\r\n"
        "[V4 Styles]\nFormat: Name, Alignment\nStyle: Eight, 8\nStyle: Six, 6\n[Events]\n"
        "Dialogue: 0,0:00:01.00,0:00:02.00,T,,0,0,0,,A\nDialogue: 0,0:00:03.00,0:00:04.00,Six,,0,0,0,,B\n"
        "Dialogue: 0,0:00:05.00,0:00:06.00,Eight,,0,0,0,,C\n",
        "1-2 ^A | 3-4 ^B | 5-6 C");
  /* what authors do */
  check("cues parted by a line of spaces", "1\n" A "Hello\n \n2\n" B "Bye\n\t\n", "1-2 Hello | 3-4 Bye");
  check("cues with nothing between them", "1\n" A "Hello\n2\n" B "Bye\n", "1-2 Hello | 3-4 Bye");
  check("a cue that is a number", "1\n" A "42\n\n2\n" B "Bye\n", "1-2 42 | 3-4 Bye");
  check("a cue with no text", "1\n" A "\n2\n" B "Bye\n", "3-4 Bye");
  check("text after an empty line", "1\n" A "\nHello\n\n2\n" B "Bye\n", "1-2 Hello | 3-4 Bye");
  check("more text after an empty line", "1\n" A "Hello\n\nthere\n\n2\n" B "Bye\n\nwww.site.test\n",
        "1-2 Hello/there | 3-4 Bye");
  check("a cue whose times are broken stays out", "1\n" A "Hello\n\n2\n00:00:03 -> x\nLost\n\n3\n" B "Bye\n",
        "1-2 Hello | 3-4 Bye");
  check("not in WebVTT", "WEBVTT\n\n00:01.000 --> 00:02.000\nHello\n\nintro\n00:03.000 --> 00:04.000\nBye\n",
        "1-2 Hello | 3-4 Bye");
  check("every line end doubled (CR CR LF)",
        "1\r\r\n00:00:01,000 --> 00:00:02,000\r\r\nHello\r\r\nthere\r\r\n\r\r\n2\r\r\n00:00:03,000 --> "
        "00:00:04,000\r\r\nBye\r\r\n",
        "1-2 Hello/there | 3-4 Bye");
  check("a heart is text", "1\n" A "I <3 you\nso much\n", "1-2 I <3 you/so much");
  check("a less-than sign is text", "1\n" A "if a < b, c > d\n", "1-2 if a < b, c > d");
  check("an arrow in the text", "1\n" A "left --> right\n\n2\n" B "Bye\n", "1-2 left --> right | 3-4 Bye");
  check("entities", "WEBVTT\n\n00:01.000 --> 00:02.000\nTom &amp; Jerry &lt;3&nbsp;x&#39;s &#x41;&lrm;\n",
        "1-2 Tom & Jerry <3 x's A\xe2\x80\x8e");
  /* Hebrew typed for players that lay lines out from the left: told by the whole file */
#define C "00:00:05,000 --> 00:00:06,000\n"
  check("Hebrew marks typed first", A "?שלום, מה שלומך\n\n" B ".טוב\nואתה -\n\n" C "...אז\nBob, .\n",
        "1-2 שלום, מה שלומך? | 3-4 טוב./- ואתה | 5-6 אז.../Bob, .");
  check("Hebrew marks typed last", A "שלום, מה שלומך?\n\n" B "...טוב.\n- ואתה?\n\n" C "...אז\n...כן\n",
        "1-2 שלום, מה שלומך? | 3-4 ...טוב./- ואתה? | 5-6 ...אז/...כן");
  /* the number of the next cue, however it is written, is not a line of this one */
  check("numbers with a full stop", "1.\n" A "Hello\n\n2.\n" B "Bye\n", "1-2 Hello | 3-4 Bye");
  check("numbers with a sign", "#1\n" A "Hello\n\n[2] \n" B "Bye\n", "1-2 Hello | 3-4 Bye");
  check("numbers in Arabic digits", "١\n" A "Hello\n\n٢\n" B "Bye\n\n۳\n" C "x\n", "1-2 Hello | 3-4 Bye | 5-6 x");
  check("two files in one",
        "1\n" A "Hello\n\n\xef\xbb\xbf"
        "1\n" B "Bye\n",
        "1-2 Hello | 3-4 Bye");
  check("a number that is said", "1\n" A "How many?\n\n2.\nor 3\n\n2\n" B "Bye\n", "1-2 How many?/2./or 3 | 3-4 Bye");
  check("WebVTT without its first line", "intro\n" A "Hello\n\nNOTE a remark\n\nsecond one\n" B "Bye\n",
        "1-2 Hello | 3-4 Bye");
  check("WebVTT in small letters, late", "\n webvtt\n\nintro\n" A "Hello\n\nsecond one\n" B "Bye\n",
        "1-2 Hello | 3-4 Bye");
  /* ---- files as converters, translators and old sites leave them ---- */
  check(
      "line ends and spaces of SubStation",
      "1\n00:00:01,000 --> 00:00:02,000\n\\h\\hOne\\NTwo<br>three<BR />four\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
      "1-2 One/Two/three/four | 3-4 Bye");
  check(
      "tags with spaces",
      "1\n00:00:01,000 --> 00:00:02,000\n< i >Hello< / i > <font color=\"#fff\" >x</ font>\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
      "1-2 Hello x | 3-4 Bye");
  check("less-than signs stay",
        "1\n00:00:01,000 --> 00:00:02,000\na < b, 1 < 2 and < 3\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
        "1-2 a < b, 1 < 2 and < 3 | 3-4 Bye");
  check(
      "letters by name",
      "1\n00:00:01,000 --> 00:00:02,000\n&iquest;Qu&eacute;? &Eacute;l&hellip; &mdash;s&iacute;&rsquo; &foo; &yuml;\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
      "1-2 ¿Qué? Él… —sí’ &foo; ÿ | 3-4 Bye");
  check(
      "a drawing",
      "1\n00:00:01,000 --> 00:00:02,000\n{\\p1}m 0 0 l 100 0{\\p0}Word {\\pos(1,2)}two\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
      "1-2 Word two | 3-4 Bye");
  check("rows nobody sees",
        "1\n00:00:01,000 --> 00:00:02,000\n\302\240\nHello\n\342\200\213\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
        "1-2 Hello | 3-4 Bye");
  check("any mark before the thousandths",
        "1\n00:00:01:500 --> 00:00:02;250\nHello\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
        "1.5-2.25 Hello | 3-4 Bye");
  check("no end", "1\n00:00:01,000 -->\nHello\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n", "1-3 Hello | 3-4 Bye");
  check("an end before the start", "1\n00:00:02,500 --> 00:00:01,000\nHello\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
        "2.5-3 Hello | 3-4 Bye");
  check("a line that is not to be seen",
        "1\n00:00:00,000 --> 00:00:00,000\nSecret\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n", "3-4 Bye");
  check("words beside the times",
        "1\n00:00:01,000 --> 00:00:02,000 Hello\nthere\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
        "1-2 Hello/there | 3-4 Bye");
  check("places beside the times",
        "1\n00:00:01,000 --> 00:00:02,000  X1:10 X2:20\nHello\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
        "1-2 Hello | 3-4 Bye");
  check("[Events] that is said",
        "1\n00:00:01,000 --> 00:00:02,000\n[Events]\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\n",
        "1-2 [Events] | 3-4 Bye");
  check("MicroDVD", "{1}{1}25.000\n{25}{50}{y:i}Hello|there\n{75}{100}Bye\n", "1-2 Hello/there | 3-4 Bye");
  check("MicroDVD without its speed", "{0}{24}Hello\n{2398}{2410}Bye", "0-1.001 Hello | 100.017-100.517 Bye");
  check("MPL2", "[10][20]/Hello|there\n[30][]Bye\n", "1-2 Hello/there | 3-4.68 Bye");
  check("TMPlayer", "00:00:01:Hello|there\n00:00:03:Bye\n", "1-3 Hello/there | 3-4.68 Bye");
  check(
      "SubViewer",
      "[INFORMATION]\n[TITLE]x\n[END INFORMATION]\n[SUBTITLE]\n00:00:01.00,00:00:02.00\nHello[br]there\n\n00:00:03.00,00:00:04.00\nBye\n",
      "1-2 Hello/there | 3-4 Bye");
  check("sbv", "0:00:01.000,0:00:02.000\nHello\nthere\n\n0:00:03.000,0:00:04.000\nBye\n", "1-2 Hello/there | 3-4 Bye");
  {
    static const char ZIP[] =
        "PK\003\004\024\000\000\000\000\000\000\000!\000\251U\231\216\031\000\000\000\031\000\000\000\012"
        "\000\000\000readme.txtThank you for this file.\012PK\003\004\024\000\000\000\000\000\000\000!\000"
        "0\021\022\311\014\000\000\000\014\000\000\000\007\000\000\000._F.srt\000\005\026\007Mac OS XPK\003"
        "\004\024\000\000\000\000\000\000\000!\000%\230\342XK\000\000\000K\000\000\000\005\000\000\000F.s"
        "rt1\01200:00:01,000 --> 00:00:02,000\012Hello\012\0122\01200:00:03,000 --> 00:00:04,000\012Bye\012"
        "PK\001\002\024\003\024\000\000\000\000\000\000\000!\000\251U\231\216\031\000\000\000\031\000\000"
        "\000\012\000\000\000\000\000\000\000\000\000\000\000\200\001\000\000\000\000readme.txtPK\001\002"
        "\024\003\024\000\000\000\000\000\000\000!\0000\021\022\311\014\000\000\000\014\000\000\000\007\000"
        "\000\000\000\000\000\000\000\000\000\000\200\001A\000\000\000._F.srtPK\001\002\024\003\024\000\000"
        "\000\000\000\000\000!\000%\230\342XK\000\000\000K\000\000\000\005\000\000\000\000\000\000\000\000"
        "\000\000\000\200\001r\000\000\000F.srtPK\005\006\000\000\000\000\003\000\003\000\240\000\000\000"
        "\340\000\000\000\000\000";
    check_n("a zip with a note and a Mac's side file first", ZIP, sizeof ZIP - 1, "1-2 Hello | 3-4 Bye");
  }
  check("a player's settings beside the times are no words",
        "1\n00:00:01,000 --> 00:00:02,000 A:middle L:90%\nHello\n\n2\n" B "Bye\n", "1-2 Hello | 3-4 Bye");
  check("words beside the times, no blank line after",
        "1\n00:00:01,000 --> 00:00:02,000 Hello\n2\n00:00:03,000 --> 00:00:04,000 Bye\n", "1-2 Hello | 3-4 Bye");
  check("a comma in the pictures a second", "{1}{1}25,000\n{25}{50}Hello\n{75}{100}Bye\n", "1-2 Hello | 3-4 Bye");
  check("less and more are no tags", "1\n" A "< I think so > a < b and c > d\n", "1-2 < I think so > a < b and c > d");
  check("a tag with blanks", "1\n" A "< i >Hello< / i >\n", "1-2 Hello");
  check("SubStation with a blank before its first part",
        " [Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,Hello\n",
        "1-2 Hello");
  { /* signs that open nothing, many of them: read in one go */
    static const char *const T[] = { "[events]", "<a", "< a", "{x" };
    for (size_t k = 0; k < sizeof T / sizeof *T; k++) {
      size_t n = 1 << 20, l = strlen(T[k]), o = 0;
      char *big = malloc(n + 64);
      Cue *c;
      if (!big)
        return 1;
      o = (size_t)sprintf(big, "1\n" A "%s", k ? "{\\p1}" : "");
      while (o + l < n) {
        memcpy(big + o, T[k], l);
        o += l;
      }
      big[o] = 0;
      clock_t t0 = clock();
      int cues = subs_parse(big, &c);
      subs_free(c, cues);
      if (clock() - t0 > 3 * CLOCKS_PER_SEC) {
        printf("FAIL slow: %s\n", T[k]);
        failed++;
      }
      free(big);
    }
  }
  check("SubViewer cut after the times", "00:00:01.00,00:00:02.00\nHello\n\n00:00:03.00,00:00:04.00", "1-2 Hello");
  check("no subtitle", "12:30:45 a log\n[1] a note\n{x}\n", "");
  {
    static const char ZIP[] =
        "PK\003\004\024\000\000\000\010\000\214u\235]\231\214\2157\021\000\000\000\017\000\000\000\n\000\000\000readme.nfosO-Q\310,QH,Q\320\325\265S\250\000\000PK\003\004\024\000\000\000\010\000\214u\235]%\230\342X,\000\000\000K\000\000\000\014\000\000\000The Film.srt3\34420\260\002!C\035\003\003\003\005]];\005\250\200\021H\200\313#5''\237\213\313\010\246\314\030]\231\011X\231Se*\027\000PK\001\002\024\003\024\000\000\000\010\000\214u\235]\231\214\2157\021\000\000\000\017\000\000\000\n\000\000\000\000\000\000\000\000\000\000\000\200\001\000\000\000\000readme.nfoPK\001\002\024\003\024\000\000\000\010\000\214u\235]%\230\342X,\000\000\000K\000\000\000\014\000\000\000\000\000\000\000\000\000\000\000\200\0019\000\000\000The Film.srtPK\005\006\000\000\000\000\002\000\002\000r\000\000\000\217\000\000\000\013\000from a site";
    check_n("a zip, packed", ZIP, sizeof ZIP - 1, "1-2 Hello | 3-4 Bye");
    for (size_t cut = 0; cut < sizeof ZIP - 1; cut += 7) { /* (cut short: nothing bad happens) */
      Cue *c = NULL;
      int k = subs_parse_body((const unsigned char *)ZIP, cut, &c);
      subs_free(c, k);
    }
  }
  {
    static const char ZIP[] =
        "PK\003\004\024\000\000\000\000\000\214u\235]\231\214\2157\017\000\000\000\017\000\000\000\n\000\000\000readme.nfoGet it at --> xPK\003\004\024\000\000\000\000\000\214u\235]%\230\342XK\000\000\000K\000\000\000\014\000\000\000The Film.srt1\n00:00:01,000 --> 00:00:02,000\nHello\n\n2\n00:00:03,000 --> 00:00:04,000\nBye\nPK\001\002\024\003\024\000\000\000\000\000\214u\235]\231\214\2157\017\000\000\000\017\000\000\000\n\000\000\000\000\000\000\000\000\000\000\000\200\001\000\000\000\000readme.nfoPK\001\002\024\003\024\000\000\000\000\000\214u\235]%\230\342XK\000\000\000K\000\000\000\014\000\000\000\000\000\000\000\000\000\000\000\200\0017\000\000\000The Film.srtPK\005\006\000\000\000\000\002\000\002\000r\000\000\000\254\000\000\000\013\000from a site";
    check_n("a zip, as it is", ZIP, sizeof ZIP - 1, "1-2 Hello | 3-4 Bye");
    for (size_t cut = 0; cut < sizeof ZIP - 1; cut += 7) { /* (cut short: nothing bad happens) */
      Cue *c = NULL;
      int k = subs_parse_body((const unsigned char *)ZIP, cut, &c);
      subs_free(c, k);
    }
  }
  check("an entity is read once", "1\n" A "&amp;lt; AT&T; R&D &#; &#xZ; &#0;\n", "1-2 &lt; AT&T; R&D &#; &#xZ; &#0;");
  /* UTF-8 with a broken byte: a Spanish and a Russian line stay what they are */
  check("one broken byte in a UTF-8 file", "1\n" A "¿Qué estás haciendo, niño? \xe9 ¡Mañana!\n",
        "1-2 ¿Qué estás haciendo, niño? é ¡Mañana!");
  check("a UTF-8 file cut in the middle of a letter", "1\n" A "Привет, как дела\xd0", "1-2 Привет, как делаÐ");
  check("Windows-1252 with a pair that could be UTF-8", "1\n" A "\xc9t\xe9 \xc2\xab \xe0 l'\xe9t\xe9\n",
        "1-2 Été Â« à l'été");
  /* two people speaking at once stay in the file's order, in a file that is in no order too */
  check("two cues of one start", "1\n" B "Third\n\n2\n" A "First\n\n3\n" A "Second\n\n4\n" B "Fourth\n",
        "1-2 First | 1-2 Second | 3-4 Third | 3-4 Fourth");
  static char mixed[200000];
  size_t m = 0;
  enum { CUES = 1001 };
  for (int i = 0; i < CUES; i++) { /* starts of 0 to 49 s, each many times */
    int at = i * 37 % 50;
    m += (size_t)sprintf(mixed + m, "%d\n00:00:%02d,000 --> 00:01:00,000\n%d\n\n", i + 1, at, i);
  }
  Cue *q = NULL;
  int nq = subs_parse_body((const unsigned char *)mixed, m, &q), inOrder = nq == CUES;
  for (int i = 1; i < nq; i++)
    inOrder = inOrder && (q[i - 1].s < q[i].s || (q[i - 1].s == q[i].s && atoi(q[i - 1].t) < atoi(q[i].t)));
  printf("%s a thousand cues in no order\n", inOrder ? "ok  " : "FAIL");
  failed += !inOrder;
  subs_free(q, nq);
  static char big[5000] = "1\n" A;
  while (strlen(big) < 4000)
    strcat(big, "é");
  Cue *c = NULL;
  int n = subs_parse_body((const unsigned char *)big, strlen(big), &c);
  size_t l = n ? strlen(c[0].t) : 1;
  int ok = n == 1 && l > 2000 && l % 2 == 0;
  printf("%s a very long cue is cut between two letters\n", ok ? "ok  " : "FAIL");
  failed += !ok;
  subs_free(c, n);
  /* a megabyte of arrows on one line: read once, not walked back to its start for each of them (minutes) */
  enum { MANY = 350000 };
  static char arrows[3 * MANY + 200];
  size_t o = (size_t)sprintf(arrows, "1\n" A);
  for (int i = 0; i < MANY; i++, o += 3)
    memcpy(arrows + o, "-->", 3);
  sprintf(arrows + o, "\n\n2\n" B "Bye\n");
  clock_t t0 = clock();
  n = subs_parse_body((const unsigned char *)arrows, strlen(arrows), &c);
  ok = n == 2 && !strcmp(c[1].t, "Bye") && clock() - t0 < 10 * CLOCKS_PER_SEC;
  printf("%s a long line of arrows\n", ok ? "ok  " : "FAIL");
  failed += !ok;
  subs_free(c, n);
  puts(failed ? "parse: FAILED" : "parse: all passed");
  return failed != 0;
}
