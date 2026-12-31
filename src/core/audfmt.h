#ifndef SB_AUDFMT_H
#define SB_AUDFMT_H
/* The words for the sound that plays, in the player's info row: from the track itself, and what a track cannot say
   (Atmos, DTS-HD MA) from its title or from the release's name (tests/audfmt) */
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef struct {
  const char *codec; /* Matroska's or the platform's */
  int channels;
  char words[48]; /* read from the track's own title, as "DTS-HD MA 5.1", "Atmos" or "" */
  int atmos; /* the TV says so */
} AudSound;

/* the plain name of a codec, "" when it is not known here */
static inline const char *audfmt_base(const char *codec) {
  static const struct {
    const char *has, *name;
  } C[] = { { "truehd", "TrueHD" }, { "true-hd", "TrueHD" }, { "mlp", "TrueHD" },  { "dts", "DTS" },
            { "eac3", "EAC3" },     { "ac3", "AC3" },        { "aac", "AAC" },     { "opus", "Opus" },
            { "flac", "FLAC" },     { "mp3", "MP3" },        { "mpeg/l3", "MP3" }, { "mpeg/l2", "MP2" },
            { "pcm", "PCM" },       { "vorbis", "Vorbis" },  { "alac", "ALAC" } };
  if (!strncasecmp(codec, "A_", 2))
    codec += 2;
  for (size_t i = 0; i < sizeof C / sizeof *C; i++)
    if (!strncasecmp(codec, C[i].has, strlen(C[i].has)))
      return C[i].name;
  return "";
}
static inline void audfmt_channels(int n, char *out, size_t cap) {
  out[0] = 0;
  if (n == 6 || n == 7 || n == 8)
    snprintf(out, cap, "%d.1", n - 1);
  else if (n == 1 || n == 2)
    snprintf(out, cap, "%d.0", n);
}
/* "DTS-HD MA 5.1": the words and the channels */
static inline void audfmt_split(const char *s, char *words, size_t wcap, char *chs, size_t ccap) {
  snprintf(words, wcap, "%s", s);
  chs[0] = 0;
  char *sp = strrchr(words, ' ');
  if (sp && sp[1] >= '0' && sp[1] <= '9' && sp[2] == '.') {
    snprintf(chs, ccap, "%s", sp + 1);
    *sp = 0;
  }
}
static inline int audfmt_same(const char *words, const char *base) { /* "DTS:X" is DTS, "EAC3 Atmos" is EAC3 */
  size_t l = strlen(base);
  return !strncmp(words, base, l) && !(words[l] >= '0' && words[l] <= '9');
}
static inline int audfmt_atmos(const char *base) { /* the formats that can hold it */
  return !strcmp(base, "TrueHD") || !strcmp(base, "EAC3");
}
static inline int audfmt_fits(const AudSound *t, const char *words, const char *chs) {
  const char *base = audfmt_base(t->codec);
  char own[8];
  audfmt_channels(t->channels, own, sizeof own);
  int fits = !strcmp(words, "Atmos") ? audfmt_atmos(base) : *base && audfmt_same(words, base);
  return fits && (!chs[0] || !own[0] || !strcmp(chs, own));
}
/* t[cur] plays, of n; rel: read from the release's name ("TrueHD Atmos 7.1"). A name tells of the best track only: it
   is believed for the first track it fits, and for all where the track is not known */
static inline void audfmt_row(const AudSound *t, int n, int cur, const char *rel, char *fmt, size_t cap, char *chs,
                              size_t ccap) {
  char rw[48], rc[8];
  audfmt_split(rel, rw, sizeof rw, rc, sizeof rc);
  const char *base = cur >= 0 && cur < n ? audfmt_base(t[cur].codec) : "";
  if (!*base) {
    snprintf(fmt, cap, "%s", rw);
    snprintf(chs, ccap, "%s", rc);
    return;
  }
  int named = audfmt_fits(&t[cur], rw, rc);
  for (int i = 0; i < cur && named; i++)
    named = !audfmt_fits(&t[i], rw, rc);
  char own[48], oc[8];
  audfmt_split(t[cur].words, own, sizeof own, oc, sizeof oc);
  const char *w = audfmt_same(own, base) && strcmp(own, base) ? own : named && strcmp(rw, "Atmos") ? rw : base;
  int atmos = t[cur].atmos || strstr(own, "Atmos") || (named && strstr(rw, "Atmos"));
  atmos = atmos && !strstr(w, "Atmos") && audfmt_atmos(base);
  snprintf(fmt, cap, "%s%s", w, atmos ? " Atmos" : "");
  audfmt_channels(t[cur].channels, chs, ccap);
  if (!chs[0] && named)
    snprintf(chs, ccap, "%s", rc);
}
#endif
