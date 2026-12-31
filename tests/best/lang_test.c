/* The audio-language order of streams (Settings > Audio): how each stream's text fits the wanted languages, and that
   the pick prefers the wanted one. tests/best/lang.sh builds and runs it. */
#include "core/best.h"
#include <stdio.h>
#include <string.h>

const char *T(const char *en) {
  return en;
}
const char *Tn(const char *en, long n) {
  (void)n;
  return en;
}
const char *T1(const char *en, const char *k, const char *v) {
  (void)k;
  (void)v;
  return en;
}
const TvCaps *best_caps(void) {
  return NULL;
}
double best_net_mbps(void) {
  return 0;
}

static int fails;
static Stream mk(const char *name, const char *title) {
  Stream s;
  memset(&s, 0, sizeof s);
  snprintf(s.name, sizeof s.name, "%s", name);
  snprintf(s.title, sizeof s.title, "%s", title);
  snprintf(s.url, sizeof s.url, "https://x/%s", title);
  return s;
}
static void tier(const char *title, const BestLangs *L, int want) {
  Stream s = mk("Addon", title);
  int got = best_lang_tier(&s, L);
  if (got != want) {
    printf("FAIL tier(\"%s\", %s/%s) = %d, want %d\n", title, L->pri, L->fb, got, want);
    fails++;
  }
}
/* "Sources in these languages only": 1 when the stream is hidden for the chosen codes */
static void hidden(const char *title, const char *const *codes, int n, int want) {
  Stream s = mk("Addon", title);
  int got = best_audio_hidden(&s, codes, n);
  if (got != want) {
    printf("FAIL hidden(\"%s\", %s...) = %d, want %d\n", title, codes[0], got, want);
    fails++;
  }
}
static void only_tests(void) {
  const char *es[] = { "spa" }, *esen[] = { "spa", "eng" }, *none[] = { "xyz" }, *br[] = { "pob" };
  hidden("Movie 2024 1080p BluRay ENG DTS", es, 1, 1);
  hidden("Movie 2024 1080p BluRay English", es, 1, 1);
  hidden("Movie 2024 1080p BluRay Castellano", es, 1, 0);
  hidden("Movie 2024 1080p WEB-DL Latino DD5.1", es, 1, 0);
  hidden("Movie 2024 1080p WEB-DL Spanish", es, 1, 0);
  hidden("Movie 2024 1080p \xf0\x9f\x87\xaa\xf0\x9f\x87\xb8", es, 1, 0); /* the flag */
  hidden("Movie 2024 1080p \xf0\x9f\x87\xac\xf0\x9f\x87\xa7", es, 1, 1);
  hidden("Movie 2024 1080p \xe2\x9c\x93 ES \xc2\xb7 SUB (EN)", es, 1, 0);
  hidden("Movie 2024 1080p \xe2\x9c\x93 EN \xc2\xb7 SUB (ES)", es, 1, 1); /* Spanish only as subtitles */
  hidden("Movie 2024 1080p English Spanish subs", es, 1, 1); /* "Spanish subs" are subtitles */
  hidden("Movie 2024 1080p ENG SUB ESP", es, 1, 0); /* "ENG SUB" reads as subtitles too: no audio named, kept */
  hidden("Movie 2024 1080p Spanish English", es, 1, 0); /* names a chosen one beside another */
  hidden("Movie 2024 1080p BluRay x264", es, 1, 0); /* names no language: kept */
  hidden("Movie 2024 1080p MULTI", es, 1, 0);
  hidden("Movie 2024 1080p MULTI FRENCH ENGLISH", es, 1, 0); /* multi audio: tracks rarely listed, kept */
  hidden("Movie 2024 1080p Dual Audio", es, 1, 0);
  hidden("Movie 2024 1080p Russian Dub", es, 1, 1);
  hidden("Movie 2024 1080p ENG", esen, 2, 0); /* English chosen too */
  hidden("Movie 2024 1080p French", esen, 2, 1);
  hidden("Movie 2024 1080p ENG", none, 1, 0); /* only unknown codes: no filter */
  hidden("Movie 2024 1080p Portuguese", br, 1, 0); /* Brazilian counts as Portuguese */
  hidden("Movie 2024 1080p ENG", br, 1, 1);
  hidden("Movie 2024 1080p ENG", es, 0, 0); /* nothing chosen: no filter */
}
int main(void) {
  only_tests();
  BestLangs kor = { "kor", "eng", "" }, hin = { "hin", "", "" }, tel = { "tel", "hin", "" }, off = { "", "", "" };
  /* Force original language on a Korean film, English the default */
  tier("Parasite 2019 1080p KOR WEB-DL", &kor, 0);
  tier("Parasite 2019 1080p Korean DDP5.1", &kor, 0);
  tier("Parasite 2019 1080p ENG Dub", &kor, 1);
  tier("Parasite 2019 1080p BluRay x264", &kor, 2); /* none named: the original */
  tier("Parasite 2019 1080p MULTI", &kor, 2);
  tier("Parasite 2019 1080p Russian Dub", &kor, 3);
  tier("Parasite 2019 1080p \xf0\x9f\x87\xb0\xf0\x9f\x87\xb7", &kor, 0); /* the flag */
  /* Hindi the default */
  tier("Movie 2024 1080p Hindi DD5.1", &hin, 0);
  tier("Movie 2024 1080p [Hindi + English]", &hin, 0);
  tier("Movie 2024 1080p English", &hin, 2);
  tier("Movie 2024 1080p Tamil", &hin, 3);
  /* subtitles are not the sound */
  tier("Movie 2024 1080p English Hindi Subs", &hin, 2);
  tier("Movie 2024 1080p English ESub Hindi", &hin, 2);
  tier("Movie 2024 1080p Tamil Subtitles", &tel, 2);
  /* Indian languages by name; the India flag is Hindi only when no other is named */
  tier("RRR 2022 1080p Telugu", &tel, 0);
  tier("RRR 2022 1080p Hindi", &tel, 1);
  tier("RRR 2022 1080p Telugu \xf0\x9f\x87\xae\xf0\x9f\x87\xb3", &tel, 0);
  tier("RRR 2022 1080p Malayalam \xf0\x9f\x87\xae\xf0\x9f\x87\xb3", &tel, 3);
  tier("RRR 2022 1080p \xf0\x9f\x87\xae\xf0\x9f\x87\xb3", &tel, 1);
  tier("Hotel Mumbai 2018 1080p", &tel, 2); /* "tel" in a word is no Telugu */
  /* two-letter codes, as addons list them */
  tier("Parasite 1080P Remux \xe2\x9c\x93 KO \xc2\xb7 SUB (EN)", &kor, 0); /* SELection's own words */
  tier("Parasite 1080P \xe2\x9c\x93 EN \xc2\xb7 SUB (KO)", &kor, 1);
  tier("Movie 1080p \xf0\x9f\x97\xa3 HI | TA | TE", &tel, 0);
  tier("Movie 1080p EN / HI", &hin, 0); /* beside another code */
  tier("Movie 1080p SUB EN \xc2\xb7 HI", &hin, 2); /* subtitles */
  tier("Movie 1080p \xe2\x9c\x93 RU \xc2\xb7 SUB (KO)", &kor, 3);
  tier("IT 2017 1080p BluRay", &kor, 2); /* a name, not Italian */
  tier("Say HI to the Movie 1080p", &hin, 2);
  tier("IT \xc2\xb7 2017 1080p", &kor, 2); /* a separator alone isn't a list */
  /* lines an addon labels (AIOStreams in Nuvio): the audio line says the sound, the subtitle line only the subtitles */
  BestLangs br = { "pob", "", "" }, brEs = { "pob", "spa", "" };
#define BR "\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7"
#define GB "\xf0\x9f\x87\xac\xf0\x9f\x87\xa7"
#define DOT " \xc2\xb7 "
  tier("Filme 2024\n4K" DOT "DUBLADO\n\xc3\x81udio" DOT BR " " GB, &br, 0);
  tier("Filme 2024\n4K" DOT "LEGENDADO\n\xc3\x81udio" DOT GB
       " \xf0\x9f\x87\xaa\xf0\x9f\x87\xb8 \xf0\x9f\x87\xab\xf0\x9f\x87\xb7 "
       "\xf0\x9f\x87\xa9\xf0\x9f\x87\xaa \xf0\x9f\x87\xae\xf0\x9f\x87\xb9\nLegendas" DOT "pt-BR" DOT "en" DOT "es",
       &br, 2); /* English audio, Portuguese subtitles */
  tier("Filme 2024\n4K" DOT "LEGENDADO\n\xc3\x81udio" DOT GB " \xf0\x9f\x87\xaa\xf0\x9f\x87\xb8\nLegendas" DOT "pt-BR",
       &brEs, 1);
  tier("Filme 2024 4K\nAudio: " GB "\nSubtitles: " BR " " GB, &br, 2); /* the flag only among the subtitles */
  tier("Filme 2024 4K Russian\n\xf0\x9f\x92\xac " BR, &br, 3);
  tier("Filme 2024 4K\nLegendas" DOT BR, &br, 2); /* subtitles only: none named */
  tier("Filme 2024\n\xc3\x81udio" DOT "pt-BR" DOT "en", &br, 0); /* codes in either case on a labelled line */
  tier("Filme 2024\nAudio: DDP 5.1 Atmos\n" BR " " GB, &br, 0); /* an audio line naming no language: the rest counts */
  tier("Filme 2024 4K" DOT "DUBLADO", &br, 0); /* no audio line: the release word */
  tier("Filme 2024 4K" DOT "LEGENDADO " BR, &br, 2); /* subtitled: its flag is the subtitles' */
  tier("Filme 2024 1080p " BR " " GB, &br, 0); /* no labels: flags as before */
  tier("Sub Zero 2024 1080p " BR, &br, 0); /* a title, not a label */
  {
    BestLangs es = { "spa", "", "" }, pt = { "por", "", "" }, de = { "ger", "", "" }, no = { "nor", "", "" };
    /* subtitles on the audio line are subtitles: English audio, not Spanish */
    tier("Movie 2024\n\xf0\x9f\x94\x8a EN" DOT "SUB (ES)", &es, 2);
    tier("Movie 2024\n\xf0\x9f\x97\xa3 EN | \xf0\x9f\x92\xac ES", &es, 2);
    tier("Movie 2024\nAudio: EN | Subs: ES", &es, 2);
    /* a two-letter word of a sentence is no code */
    tier("Filme 2024\n\xc3\x81udio: Portugu\xc3\xaas de Portugal", &pt, 2); /* no German */
    tier("Filme 2024\n\xc3\x81udio: Portugu\xc3\xaas de Portugal", &de, 2);
    tier("Movie 2024\nAudio: Latino, pista de 5.1", &es, 0);
    tier("Movie 2024\nAudio: Latino, pista de 5.1", &de, 3);
    tier("Movie 2024\nAudio: no info", &no, 2);
    tier("Movie 2024\nAudio: es-AR", &es, 0);
  }
  {
    const char *pob[] = { "pob" };
    hidden("Filme 2024\n4K" DOT "LEGENDADO\n\xc3\x81udio" DOT GB "\nLegendas" DOT "pt-BR" DOT BR, pob, 1, 1);
    hidden("Filme 2024\n4K" DOT "DUBLADO\n\xc3\x81udio" DOT BR " " GB, pob, 1, 0);
  }
  /* Auto audio track off: no order */
  tier("Parasite KOR", &off, 2);
  tier("Parasite Russian", &off, 2);
  if (!best_lang_known("tam") || !best_lang_known("pob") || best_lang_known("xyz") || best_lang_known("")) {
    printf("FAIL best_lang_known\n");
    fails++;
  }
  /* the Sources-only picker lists a code only if it is known: the ones it offers all are */
  static const char *const offered[] = { "eng", "ara", "fre", "spa", "ger", "ita", "por", "pob", "rus", "tur", "pol", "dut",
                                         "swe", "heb", "hin", "tam", "tel", "mal", "kan", "ben", "mar", "pan", "jpn", "kor", "chi" };
  for (size_t i = 0; i < sizeof offered / sizeof *offered; i++)
    if (!best_lang_known(offered[i])) {
      printf("FAIL picker language %s not known\n", offered[i]);
      fails++;
    }
  /* the pick: same quality, the wanted language wins */
  Stream a = mk("Addon", "Parasite 2019 1080p WEB-DL ENG"), b = mk("Addon", "Parasite 2019 1080p WEB-DL KOR");
  const Stream *l[2] = { &a, &b };
  const Stream *p = best_pick_l(l, 2, 130, NULL, 100, NULL, &kor);
  if (p != &b) {
    printf("FAIL pick: %s\n", p ? p->title : "none");
    fails++;
  }
  p = best_pick_l(l, 2, 130, NULL, 100, NULL, &hin);
  if (p != &a) { /* English beats a language named that isn't wanted */
    printf("FAIL pick hin: %s\n", p ? p->title : "none");
    fails++;
  }
  /* the subtitle line's language is the wanted subtitles' */
  BestLangs enEs = { "eng", "", "spa" };
  Stream c = mk("Addon", "Movie 2024 1080p WEB-DL\nAudio: EN"),
         d = mk("Addon", "Movie 2024 1080p WEB-DL\nAudio: EN\nSubtitles: ES");
  const Stream *cd[2] = { &c, &d };
  p = best_pick_l(cd, 2, 130, NULL, 100, NULL, &enEs);
  if (p != &d) {
    printf("FAIL pick subs: %s\n", p ? p->title : "none");
    fails++;
  }
  printf(fails ? "%d failed\n" : "all passed\n", fails);
  return fails != 0;
}
