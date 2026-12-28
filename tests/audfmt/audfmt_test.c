/* the words for the sound that plays, in the player's info row (core/audfmt.h) */
#include "core/audfmt.h"

static int bad;
#define N(a) (int)(sizeof(a) / sizeof *(a))
static void check(const char *what, const AudSound *t, int n, int cur, const char *rel, const char *want) {
  char f[64], c[8], got[80];
  audfmt_row(t, n, cur, rel, f, sizeof f, c, sizeof c);
  snprintf(got, sizeof got, "%s|%s", f, c);
  int ok = !strcmp(got, want);
  printf("  %-62s %s\n", what, ok ? "ok" : "WRONG");
  if (!ok) {
    printf("    got %s, expected %s\n", got, want);
    bad++;
  }
}
int main(void) {
  static const AudSound film[] = { { "A_TRUEHD", 8, "", 0 }, { "A_EAC3", 6, "", 0 }, { "A_AC3", 6, "", 0 } };
  printf("a remux named TrueHD Atmos 7.1 with other tracks (#864)\n");
  check("the track the name tells of", film, N(film), 0, "TrueHD Atmos 7.1", "TrueHD Atmos|7.1");
  check("another one: its own format and channels", film, N(film), 1, "TrueHD Atmos 7.1", "EAC3|5.1");
  check("AC3 is not E-AC3", film, N(film), 2, "EAC3 Atmos 5.1", "AC3|5.1");
  check("E-AC3 is not AC3", film, N(film), 1, "AC3 5.1", "EAC3|5.1");
  check("no track known yet: the name", film, 0, -1, "TrueHD Atmos 7.1", "TrueHD Atmos|7.1");
  check("none known to play: the name", film, N(film), -1, "TrueHD Atmos 7.1", "TrueHD Atmos|7.1");
  check("a name without the sound", film, N(film), 1, "", "EAC3|5.1");

  printf("what a track cannot say\n");
  static const AudSound dts[] = {
    { "A_DTS", 8, "", 0 }, { "A_DTS", 8, "", 0 }, { "A_DTS", 6, "", 0 }, { "A_DTS", 8, "DTS:X 7.1", 0 }
  };
  check("DTS-HD MA from the name", dts, N(dts), 0, "DTS-HD MA 7.1", "DTS-HD MA|7.1");
  check("not for the second that fits", dts, N(dts), 1, "DTS-HD MA 7.1", "DTS|7.1");
  check("not with other channels", dts, N(dts), 2, "DTS-HD MA 7.1", "DTS|5.1");
  check("its own title before the name", dts, N(dts), 3, "DTS-HD MA 7.1", "DTS:X|7.1");
  static const AudSound dd[] = {
    { "eac3", 6, "Atmos", 0 }, { "eac3", 6, "", 1 }, { "ac3", 6, "Atmos", 0 }, { "eac3", 0, "AC3 2.0", 0 }
  };
  check("Atmos from the title alone", dd, N(dd), 0, "", "EAC3 Atmos|5.1");
  check("Atmos from the TV", dd, N(dd), 1, "", "EAC3 Atmos|5.1");
  check("AC3 has no Atmos", dd, N(dd), 2, "", "AC3|5.1");
  check("a title of another format is not believed", dd, N(dd), 3, "", "EAC3|");
  static const AudSound one[] = { { "truehd", 0, "TrueHD 7.1", 0 } };
  check("channels not known: the name's; Atmos with a plain title", one, 1, 0, "TrueHD Atmos 7.1", "TrueHD Atmos|7.1");

  printf("a name with Atmos alone\n");
  check("the first that can hold it", film, N(film), 0, "Atmos", "TrueHD Atmos|7.1");
  check("not the second", film, N(film), 1, "Atmos", "EAC3|5.1");
  check("the one with its channels", film, N(film), 1, "Atmos 5.1", "EAC3 Atmos|5.1");
  check("never AC3", film, N(film), 2, "Atmos 5.1", "AC3|5.1");
  check("no track known: as the name has it", film, 0, -1, "Atmos 5.1", "Atmos|5.1");

  printf("codecs\n");
  static const AudSound c[] = { { "A_AAC/MPEG4/LC", 2, "", 0 }, { "A_MPEG/L3", 2, "", 0 }, { "A_AC3/BSID9", 1, "", 0 },
                                { "true-hd", 8, "", 0 },        { "A_MS/ACM", 2, "", 0 },  { "", 6, "", 0 } };
  static const char *want[] = { "AAC|2.0", "MP3|2.0", "AC3|1.0", "TrueHD|7.1", "FLAC|", "FLAC|" };
  for (int i = 0; i < N(c); i++)
    check(c[i].codec[0] ? c[i].codec : "no codec: the name", c, N(c), i, "FLAC", want[i]);
  if (bad)
    printf("%d WRONG\n", bad);
  else
    printf("all passed\n");
  return bad ? 1 : 0;
}
