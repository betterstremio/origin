/* "Play the best stream automatically" (autoBest): what this TV can show and decode (asked once, kept as
   tvCaps2), how fast the line is (measured once when the setting is switched on, kept as netMbps), one score
   per stream read from its own text, and the wait for the addons before the pick. Results come back on the
   main thread from best_tick(). */
#ifndef SB_BEST_H
#define SB_BEST_H
#include "core/stremio.h"

/* ---- what the TV can show and decode ---- */
typedef struct {
  int maxRes, hdr, dv, av1, dts, truehd, noac3, noeac3;
} TvCaps;
/* noac3/noeac3: the device can't play Dolby Digital (Plus); 0 on every TV, some Android phones and boxes */ /* dts:
                                                                                                                1
                                                                                                                only
                                                                                                                once
                                                                                                                this
                                                                                                                TV
                                                                                                                was
                                                                                                                seen
                                                                                                                playing
                                                                                                                DTS
                                                                                                              */
const TvCaps *best_caps(void); /* the kept answer, or NULL when never asked */
/* what playback taught about this TV, kept in tvCaps2 (a "no" for 14 days): "dts" (its decoder plays DTS: an error 200
   on its own DTS track, picked by Origin, says no; nothing says yes, as the TV doesn't confirm the track it plays),
   "hlsHevcOk" (HEVC inside the local HLS stream plays), "dv81Hls" (a profile 7 picture converted to 8.1 shows as Dolby
   Vision, not HDR10), "dv5Hls" (a profile 5 picture from the local stream shows as Dolby Vision). -1 while not known
 */
int best_learned(const char *what);
void best_learn(const char *what, int yes);
int best_dts_mode(void); /* Settings > Audio > DTS sound: 0 auto, 1 convert, 2 off (the TV plays it) */
/* asks once (two luna calls on a worker, then kept); cb on the main thread, at once when already known */
void best_caps_probe(void (*cb)(const TvCaps *c, void *ud), void *ud);

/* ---- the line ---- */
double best_net_mbps(void); /* the last measured speed, 0 = never measured */
int best_speed_busy(void);
double best_speed_live(void); /* the running test's speed so far in Mbps (0 before it has one) */
double best_speed_since(void); /* seconds since the running test began (-1 when none runs) */
/* three parallel downloads for about 7 s on workers; cb(ok, mbps) on the main thread. Does nothing (and never
   calls cb) while a test runs, as the helper's endpoint did */
void best_speed_run(void (*cb)(int ok, double mbps, void *ud), void *ud);
void best_speed_cancel(void); /* stops the downloads; cb is not called */

int best_on(void); /* the setting */
int best_first_on(void); /* Automatic pick (Settings > Playback) is "First in the addon's list" */

/* ---- the score (pure: no state, unit-testable) ---- */
typedef struct {
  const Stream *s;
  double sc, need, cap;
  int mute, res, weak, sized;
  char sum[192];
} BestRate; /* mute: its text names only DTS / TrueHD and this TV can't decode it; res: the resolution read from its
               text (0 none); weak: it plays, but on a stand-in (the sound is another track), or not at all (AV1, or
               Dolby Vision with no HDR fallback, on a TV lacking it); sized: its size is known (Stream.size, else its
               text), so need is its bitrate and not a guess from the resolution */
/* 0 = the stream is left out (a cam, an uncached debrid file, a thin swarm, above the panel) */
int best_rate(const Stream *s, const TvCaps *c, double mbps, double durMin, BestRate *out);
StreamCache best_stream_cache_label(const char *name, const char *description);
/* the pick among n streams: the panel's own resolution first, then lower ones, each only among streams the line
   carries, and in each the ones whose sound plays here before the DTS / TrueHD-only ones; NULL when nothing is left. c
   NULL = the kept caps (or a 1080p panel), mbps < 0 = the measured speed */
const Stream *best_pick(const Stream *const *list, int n, double durMin, const TvCaps *c, double mbps, BestRate *out);
/* the languages one choice is scored for, as 3-letter codes: pri first (none: no language ordering), then fb (the
   default language when Force original language put the title's own first), subs for "vost" style streams. Every
   screen and the Play choice keep their own copy, so one never scores with another's (core/audiolang.h fills it) */
typedef struct {
  char pri[4], fb[4], subs[4];
} BestLangs;
const Stream *best_pick_l(const Stream *const *list, int n, double durMin, const TvCaps *c, double mbps, BestRate *out,
                          const BestLangs *langs);
/* the "First in the addon's list" pick: no scoring, and one candidate kept however long the lists are. Every addon's
   answer is offered with its place (gi) in the account's addon order; the candidate is the first playable stream (a url
   set: a cam or a big file is still taken) of the lowest addon seen. ok (may be NULL) drops streams that cannot work */
#define BEST_FIRST_ADDONS 128
typedef struct {
  Stream pick;
  int have, at;
  unsigned char ans[BEST_FIRST_ADDONS]; /* the addons that have answered (with streams or without) */
} BestFirst;
void best_first_reset(BestFirst *f);
void best_first_answered(BestFirst *f, int idx);
void best_first_offer(BestFirst *f, const Stream *items, int n, int gi, int (*ok)(const Stream *));
/* the candidate once every addon before its own has answered (or waitedOut: they took too long); else NULL. *at (when
   given) is the addon it came from */
const Stream *best_first_ready(const BestFirst *f, int waitedOut, int *at);
/* how a stream's text fits the languages: 0 names pri, 1 names fb, 2 names none (or English, or "multi"), 3 names only
   others. 2 when langs is NULL or has no pri. For ordering each addon's streams */
int best_lang_tier(const Stream *s, const BestLangs *langs);
int best_langs_eq(const BestLangs *a, const BestLangs *b);
/* 1 when a pick (r from best_pick_l) is as good as this TV and line allow, so waiting for more addons can only find
   a marginally better one: the panel's own resolution, a direct (debrid / http) stream, the line measured (mbps > 0)
   and carrying it with best_pick's 30% headroom by a size the stream names, an http(s) address (no YouTube entry), not
   a debrid file still being prepared, a sound that plays here, no AV1 stand-in, and the first wanted audio language
   named (when one is set). Anything doubtful says 0: the wait goes on as before */
int best_pick_is_ideal(const BestRate *r, const TvCaps *c, double mbps, const BestLangs *langs);
int best_lang_known(const char *code); /* a 3-letter code the stream text is read for ("tam" 1, "xyz" 0) */
/* the title's own running time in minutes, 0 when the metadata names none */
int best_runtime(const cJSON *meta);
/* the running time used for bitrates: the title's own, else 45 min an episode, 110 a film */
int best_dur(const cJSON *meta, const char *type);
/* the text a stream is read from (name or addon, title, file name), as the player reads it */
void best_stream_info(const Stream *s, char *out, size_t cap);
/* the tags read from that text, as the player's info chips read them ("4K", "DV · HDR10", "EAC3 Atmos 5.1") */
const char *best_res_of(const char *label);
void best_hdr_of(const char *label, char *out, size_t cap);
void best_audio_of(const char *label, char *out, size_t cap);

/* ---- choosing for Play ---- */
/* Fetches the streams of type/vid and picks one: at once when every addon answered, else after up to 12 s
   (30 s while nothing usable came). status(text) gets the quiet line for the player ("Choosing the best stream
   · 12 found · waiting for 2 addons") and, at the end, the pick's summary. done(s, r) gets the pick, or s NULL
   when nothing suits this TV ("No stream suits this TV. Pick one from the list"); s and r live only during
   the call. Returns a token for best_choose_cancel. */
typedef void (*BestStatusCb)(const char *text, void *ud);
typedef void (*BestDoneCb)(const Stream *s, const BestRate *r, void *ud);
void best_set_langs(const char *audio,
                    const char *subs); /* the user's languages: streams in them first, ones naming only others last */
/* durMin: the title's own running time, 0 when unknown (45 min an episode, 110 a film stand in, and no early pick) */
unsigned best_choose(const char *type, const char *vid, int durMin, BestStatusCb status, BestDoneCb done, void *ud);
void best_choose_cancel(unsigned tok);
void best_skip(
    const char *url); /* a stream that failed to play: left out of the next choices (until the app restarts) */

void best_tick(void); /* once a frame: hands back worker results, runs the waits */
#endif
