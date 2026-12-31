/* The converted stream's rules (src/core/dvstream.h): DTS and TrueHD never copied into it, and what a failed Dolby
   Vision 7 picture says about the TV. */
#include "core/dvstream.h"
#include <stdio.h>
static int bad;
#define T(name, got, want)                                \
  do {                                                    \
    int g_ = (got), w_ = (want);                          \
    if (g_ != w_) {                                       \
      printf("FAIL %s: got %d, want %d\n", name, g_, w_); \
      bad++;                                              \
    }                                                     \
  } while (0)
int main(void) {
  T("AC3 goes in as it is", dvs_sound(0, 1, 0), DVS_COPY);
  T("a format the stream can't carry", dvs_sound(0, 0, 0), DVS_NO);
  T("DTS is converted", dvs_sound(1, 1, 1), DVS_CONVERT);
  T("DTS set to Off: the file as it is", dvs_sound(1, 1, 0), DVS_NO);
  T("TrueHD is converted", dvs_sound(2, 1, 1), DVS_CONVERT);
  T("TrueHD set to Off: the file as it is", dvs_sound(2, 1, 0), DVS_NO);

  DvsFails f = { "" };
  T("refused before any picture", dvs_refused(&f, "tt1", 0, 1, 0), 1);
  T("refused, but the TV has shown one", dvs_refused(&f, "tt1", 0, 1, 1), 0);
  T("broke off after the picture ran", dvs_refused(&f, "tt1", 1, 1, 0), 0);
  T("one film with no picture", dvs_refused(&f, "tt1", 0, 0, 0), 0);
  T("the same film again", dvs_refused(&f, "tt1", 0, 0, 0), 0);
  T("a second film with no picture", dvs_refused(&f, "tt2", 0, 0, 0), 1);
  dvs_played(&f);
  T("one that played in between", dvs_refused(&f, "tt3", 0, 0, 0), 0);
  T("a picture that ran clears it too", dvs_refused(&f, "tt4", 1, 0, 0), 0);
  T("so the next one counts as the first", dvs_refused(&f, "tt5", 0, 0, 0), 0);
  char lng[300];
  memset(lng, 'a', sizeof lng - 1);
  lng[sizeof lng - 1] = 0;
  dvs_played(&f);
  T("a long id", dvs_refused(&f, lng, 0, 0, 0), 0);
  T("the same long id", dvs_refused(&f, lng, 0, 0, 0), 0);
  printf(bad ? "dvstream: %d FAILED\n" : "dvstream: ok\n", bad);
  return bad != 0;
}
