/* why a stream did not play, or stopped: what the device can do is blamed only when something points at it */
#include "core/failreason.h"
#include <stdio.h>

static int bad, ran;
/* what a line below leaves out: a link whose server answered 200, a player that said nothing, a name that says nothing
 */
static FailWhy why(FailSeen f) {
  if (!f.http && !f.p2p && !f.local) {
    f.http = 1;
    if (!f.status)
      f.status = 200;
  }
  if (!f.said)
    f.said = "";
  if (!f.label)
    f.label = "";
  if (!f.hdr)
    f.hdr = "";
  return fail_why(&f);
}
#define IS(want, ...)                                                   \
  do {                                                                  \
    FailWhy got_ = why((FailSeen){ __VA_ARGS__ });                      \
    ran++;                                                              \
    if (got_ != (want)) {                                               \
      printf("FAIL line %d: %s, got %d\n", __LINE__, #want, (int)got_); \
      bad++;                                                            \
    }                                                                   \
  } while (0)

/* each platform's words, as it says them */
#define A_FAILED "ERROR_CODE_IO_NETWORK_CONNECTION_FAILED: Source error (java.net.SocketException: Connection reset)"
#define A_TIMEOUT "ERROR_CODE_IO_NETWORK_CONNECTION_TIMEOUT: Source error (timeout)"
#define A_IO "ERROR_CODE_IO_UNSPECIFIED: Source error (unexpected end of stream)"
#define A_STATUS "ERROR_CODE_IO_BAD_HTTP_STATUS: Source error (Response code: 403)"
#define A_DECODER                                                                                                  \
  "ERROR_CODE_DECODING_FAILED: MediaCodecVideoRenderer error, index=0, format=Format(1, null, null, video/hevc), " \
  "format_supported=YES (Decoder failed: c2.qti.hevc.decoder)"
#define A_FORMAT                                                                              \
  "ERROR_CODE_DECODING_FORMAT_EXCEEDS_CAPABILITIES: MediaCodecVideoRenderer error, index=0, " \
  "format_supported=NO_EXCEEDS_CAPABILITIES (Decoder failed: OMX.x)"
#define A_BOX "ERROR_CODE_PARSING_CONTAINER_UNSUPPORTED: Source error (None of the available extractors could read it.)"
#define A_STUCK "ERROR_CODE_FAILED_RUNTIME_CHECK: Unexpected runtime error (Playback stuck buffering and not loading)"
#define T_STOPPED "the TV's player stopped (0xfe6c0022)"
#define T_DROPPED "the TV's player stopped (0xfe6c0026)"
#define T_SOUND "200 audio codec not supported (0xfe6c002e)"
#define T_FORMAT "203 video codec or format not supported (0xfe6c002f)"
#define W_FORMAT "203 AV Type Not Founded"
#define W_BOTH "202 Media Not Found; 100 Playing error; 203 AV Type Not Founded"
#define W_NET "301 Network Error"

static const TvCaps sdr = { .maxRes = 1080 }, full = { 2160, 1, 1, 1, 1, 1, 0, 0 };

/* names with something in them the SDR device lacks, and what is said of each when its format is to blame */
static const struct {
  const char *label, *hdr, *res;
  FailWhy why;
} names[] = {
  { "film 1080p bluray hdr10 x264", "HDR10", "1080p", FAIL_HDR },
  { "film 2160p web-dl x264", "", "4K", FAIL_4K },
  { "film 1080p hevc x265 10bit", "", "1080p", FAIL_HEVC10 },
  { "film 1080p dv x264", "DV", "1080p", FAIL_DV },
  { "film 1080p av1", "", "1080p", FAIL_AV1 },
  { "film 1080p hlg", "HLG", "1080p", FAIL_HDR },
};
#define NAMES (sizeof names / sizeof *names)
#define NAME(i) .label = names[i].label, .hdr = names[i].hdr, .res = names[i].res, .caps = &sdr

int main(void) {
  /* a film that was playing: its name is never blamed for a connection, or for an end nobody explains */
  static const char *const cut[] = { A_FAILED, A_TIMEOUT, A_IO, "loading failed", T_DROPPED, W_NET };
  static const char *const other[] = { A_DECODER,
                                       A_STUCK,
                                       T_STOPPED,
                                       "",
                                       "something happened",
                                       "100 Playing error",
                                       "ERROR_CODE_TIMEOUT: Unexpected",
                                       "audio output initialization failed",
                                       "unrecognized file format",
                                       "no audio or video data played" };
  for (size_t i = 0; i < NAMES; i++) {
    for (size_t k = 0; k < sizeof cut / sizeof *cut; k++) {
      IS(FAIL_DROPPED, .said = cut[k], .pictured = 1, NAME(i));
      IS(FAIL_DROPPED, .said = cut[k], .pictured = 1, .p2p = 1, .peers = 5, NAME(i));
    }
    for (size_t k = 0; k < sizeof other / sizeof *other; k++)
      IS(FAIL_PLAIN, .said = other[k], .pictured = 1, NAME(i));
    IS(FAIL_NOT_SENT, .said = A_STATUS, .pictured = 1, NAME(i));
    IS(FAIL_OPEN, .said = W_BOTH, .pictured = 1, NAME(i)); /* (203 here is the TV's echo of 202) */
    /* ... unless the player names the format */
    IS(names[i].why, .said = A_FORMAT, .pictured = 1, NAME(i));
    IS(names[i].why, .said = W_FORMAT, .pictured = 1, NAME(i));
    IS(names[i].why, .said = T_FORMAT, .pictured = 1, NAME(i));

    /* no picture ever came: the name is a fair guess, as before, but not over a connection the player names */
    IS(names[i].why, .said = W_BOTH, NAME(i));
    IS(names[i].why, .said = W_FORMAT, NAME(i));
    IS(names[i].why, .said = A_DECODER, NAME(i));
    IS(names[i].why, .said = T_STOPPED, NAME(i));
    IS(names[i].why, .gaveUp = 1, NAME(i));
    IS(FAIL_DROPPED, .said = A_FAILED, NAME(i));
    IS(FAIL_DROPPED, .said = T_DROPPED, NAME(i));
    IS(FAIL_PLAIN, .said = A_IO, NAME(i));
    IS(FAIL_NOT_SENT, .said = A_STATUS, NAME(i));
    IS(FAIL_SOUND, .said = T_SOUND, .soundOff = 1, NAME(i)); /* (it is the sound the TV names) */

    /* a computer (no caps): mpv plays them all */
    IS(FAIL_PLAIN, .said = "loading failed", .label = names[i].label, .hdr = names[i].hdr, .res = names[i].res);
    IS(FAIL_FORMAT, .said = "unrecognized file format", .label = names[i].label, .hdr = names[i].hdr);
    /* a device that plays it */
    IS(FAIL_FORMAT, .said = W_FORMAT, .label = names[i].label, .hdr = names[i].hdr, .res = names[i].res, .caps = &full);
  }

  /* the sound */
#define DTS .label = "film 1080p dts-hd", .caps = &sdr
  IS(FAIL_SOUND, .said = T_SOUND, .soundOff = 1, .pictured = 1, DTS);
  IS(FAIL_SOUND, .said = W_FORMAT, DTS);
  IS(FAIL_SOUND, .said = W_FORMAT, .pictured = 1, DTS);
  IS(FAIL_FORMAT, .said = "201 Video codec not supported", DTS);
  IS(FAIL_SOUND, .said = "100 Playing error", .soundOff = 1, DTS);
  IS(FAIL_DROPPED, .said = A_FAILED, .soundOff = 1, .pictured = 1, DTS);
  IS(FAIL_PLAIN, .said = "100 Playing error", .soundOff = 1, .pictured = 1, DTS); /* (it played on without it) */

  /* the server's answer comes first */
  IS(FAIL_NO_ANSWER, .http = 1, .said = W_BOTH, NAME(0));
  IS(FAIL_REFUSED, .status = 401, .said = W_BOTH, NAME(0));
  IS(FAIL_REFUSED, .status = 403, .said = A_STATUS);
  IS(FAIL_NOT_FOUND, .status = 404, .pictured = 1);
  IS(FAIL_NOT_FOUND, .status = 410);
  IS(FAIL_BUSY, .status = 429);
  IS(FAIL_SERVER, .status = 503, .pictured = 1);
  IS(FAIL_NOT_SENT, .status = 416);
  /* a page or a few words where the film should be: nothing is said about the device */
  for (size_t i = 0; i < NAMES; i++) {
    IS(FAIL_NOT_SENT, .status = 202, .said = W_FORMAT, NAME(i));
    IS(FAIL_NOT_SENT, .status = 204, .said = A_BOX, NAME(i));
    IS(FAIL_NOT_SENT, .size = 1200, .said = "unrecognized file format", NAME(i));
    IS(FAIL_NOT_SENT, .size = 1200, .said = W_BOTH, NAME(i));
    IS(names[i].why, .size = 3e9, .said = W_FORMAT, NAME(i));
    IS(names[i].why, .size = 900, .said = W_FORMAT, NAME(i)); /* (a playlist the TV has read) */
  }
  IS(FAIL_PEERS, .p2p = 1, .peers = 1, .said = A_FAILED);

  /* channels */
  IS(FAIL_NO_ANSWER, .live = 1, .http = 1);
  IS(FAIL_CHANNEL_REFUSED, .live = 1, .status = 403);
  IS(FAIL_CHANNEL_OFF, .live = 1, .status = 404);
  IS(FAIL_BUSY, .live = 1, .status = 429);
  IS(FAIL_CHANNEL_OFF, .live = 1);
  IS(FAIL_CHANNEL_OFF, .live = 1, .said = "loading failed", NAME(0));
  IS(FAIL_CHANNEL_OFF, .live = 1, .said = "unrecognized file format");
  IS(FAIL_CHANNEL_OFF, .live = 1, .pictured = 1, .said = A_STUCK, NAME(1));
  IS(FAIL_DROPPED, .live = 1, .pictured = 1, .said = A_FAILED, NAME(1));

  /* a download: no connection to blame */
  IS(FAIL_PLAIN, .local = 1, .pictured = 1, .said = A_IO, NAME(0));
  IS(FAIL_PLAIN, .local = 1, .said = "ERROR_CODE_IO_FILE_NOT_FOUND: Source error", NAME(1));

  IS(FAIL_FORMAT, .said = A_BOX);
  IS(FAIL_FORMAT, .said = A_DECODER);
  IS(FAIL_OPEN, .said = "202 Media Not Found");
  IS(FAIL_OPEN, .gaveUp = 1);
  if (bad)
    return 1;
  printf("fail reasons: all %d ok\n", ran);
  return 0;
}
