/* Nuvio's Watch Together, the parts that are plain data and arithmetic (no network, no player, no clock): what the
   party's JSON says (the media, the playback state, a member's presence, the snapshot every RPC answers with), the sync
   rules (where the film should be now, whether to seek or nudge the speed, who coordinates, who is waited for), the
   6-character code, and how a stream is recognised as the host's. All of it follows what Nuvio's own clients do
   (NuvioTV's core/party, NuvioMedia/NuvioTV commit 7834d93 and NuvioTVSmart commit aeb171a), so the same rooms work
   from either side. Tests: tests/party. */
#ifndef SB_PARTYSYNC_H
#define SB_PARTYSYNC_H
#include <stddef.h>

struct cJSON;

#define PARTY_ID 48
#define PARTY_KEY 200 /* "movie|tt0111161||" */
#define PARTY_MAX_MEMBERS 16
#define PARTY_CODE_LENGTH 6

/* ---- the code ---- */
#define PARTY_CODE_ALPHABET "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
/* upper case, anything outside the alphabet dropped; the first 6 characters kept */
void party_code_normalize(const char *in, char out[PARTY_CODE_LENGTH + 1]);
int party_code_valid(
    const char *in); /* exactly 6 characters of the alphabet in it (spaces and dashes between are fine) */
void party_code_format(const char *code, char out[PARTY_CODE_LENGTH + 2]); /* "ABC DEF" */
/* a pasted invite: "nuvio://party/ABC234", "https://nuvio.tv/party/ABC234", "abc 234" or a bare code; 1 and the code
   when there is one */
int party_code_from_invite(const char *text, char out[PARTY_CODE_LENGTH + 1]);

/* ---- what the party plays ---- */
typedef struct {
  char infoHash[48];
  int fileIdx; /* -1: none */
  char filename[256];
  long long videoSize; /* -1: none */
  char bingeGroup[96];
  char name[160];
} PartySource;
typedef struct {
  char type[16], metaId[64], metaType[16], videoId[80];
  int season, episode; /* -1: none */
  char title[160], episodeTitle[160], description[640], poster[512], background[512], logo[512];
  int hasSource;
  PartySource source;
} PartyMedia;
/* Resolve an invite to a local addon lookup, never to an arbitrary URL. */
int party_video_id(const PartyMedia *m, char *out, size_t cap);
void party_media_key(const PartyMedia *m, char out[PARTY_KEY]);
void party_key_of(const char *metaType, const char *metaId, int season, int episode, char out[PARTY_KEY]);

typedef struct {
  long long seq;
  char memberId[PARTY_ID]; /* "" when the sender is not named */
  int paused;
  long long positionMs;
  float rate;
  long long at; /* the server's clock, ms, when positionMs was true */
  int hasMediaKey;
  char mediaKey[PARTY_KEY];
  int waiting; /* paused on purpose, for someone who is loading or buffering */
} PartyPlayback;

enum { PM_BROWSING, PM_LOADING, PM_BUFFERING, PM_READY, PM_BEHIND };
typedef struct {
  char memberId[PARTY_ID];
  int status; /* PM_* */
  int hasMediaKey;
  char mediaKey[PARTY_KEY];
  long long behindMs; /* -1: none */
} PartyPresence;

typedef struct {
  char id[PARTY_ID];
  char name[64];
  char color[12]; /* "#RRGGBB" or "" */
} PartyMember;

/* what every RPC but clock and enabled answers with */
typedef struct {
  int hasParty;
  char id[PARTY_ID], code[16], hostMemberId[PARTY_ID];
  int hostOnly, maxMembers;
  PartyMedia media;
  int hasPlayback;
  PartyPlayback playback;
  PartyMember members[PARTY_MAX_MEMBERS];
  int nMembers;
  char memberId[PARTY_ID]; /* this device's own */
  long long serverTimeMs; /* -1: none */
  char error[32]; /* "" when none: party_not_found, party_full, removed, not_member, party_ended, rate_limited,
                     unavailable... */
} PartySnapshot;

/* watch_party_preview's answer */
typedef struct {
  int hasMedia;
  PartyMedia media;
  char hostName[64];
  int members, maxMembers;
  char error[32];
} PartyPreview;

/* ---- the JSON ---- */
int party_media_parse(const struct cJSON *j,
                      PartyMedia *m); /* 1 when it has what a media needs (type, meta_id, meta_type) */
struct cJSON *party_media_json(const PartyMedia *m); /* null fields left out, as Nuvio's clients send it */
int party_playback_parse(const struct cJSON *j, PartyPlayback *p); /* seq, paused and position_ms are needed */
struct cJSON *party_playback_json(const PartyPlayback *p);
int party_presence_parse(const struct cJSON *j, PartyPresence *p); /* missing status: browsing */
struct cJSON *party_presence_json(const PartyPresence *p);
int party_snapshot_parse(const char *body, size_t n, PartySnapshot *s); /* 0 when it is not a JSON object */
int party_preview_parse(const char *body, size_t n, PartyPreview *p);

/* ---- the rules ---- */
#define PARTY_NUDGE_START_MS 250LL
#define PARTY_NUDGE_STOP_MS 80LL
#define PARTY_SEEK_THRESHOLD_MS 1500LL
#define PARTY_PAUSED_TOLERANCE_MS 500LL
#define PARTY_NUDGE_FACTOR 0.05f
#define PARTY_SEEK_NOTICE_MS 2000LL
#define PARTY_REJOIN_GAP_MS 2000LL
#define PARTY_BEHIND_STEP_MS 5000LL

/* where the film is meant to be at nowMs (the server's clock); durationMs 0: no end known */
long long party_expected_ms(const PartyPlayback *p, long long nowMs, long long durationMs);
/* the candidate wins when its seq is higher; equal seqs go to the higher member id (so every device picks the same) */
int party_is_newer(const PartyPlayback *candidate, const PartyPlayback *current);

enum { PC_INSYNC, PC_SEEK, PC_NUDGE };
/* localMs against expectedMs: paused, only a seek past 500 ms; playing, a seek past 1.5 s, else a speed nudge of 5 %
   (up from 250 ms of drift, and kept until it is down to 80 ms) toward the party. *value: the position (PC_SEEK) or the
   rate (PC_NUDGE) */
int party_correction(long long localMs, long long expectedMs, const PartyPlayback *p, int nudging, double *value);

/* what the others see happen when a playback state arrives: PN_* or 0 for nothing worth a note */
enum { PN_NONE, PN_PAUSED, PN_RESUMED, PN_SEEKED, PN_SPEED };
int party_action_of(const PartyPlayback *prev, const PartyPlayback *next);

/* a guest who seeks back by hand stays on their own timeline ("behind"); */
enum { OS_BEHIND, OS_CATCH_UP, OS_BLOCKED };
int party_own_seek(long long targetMs, long long partyMs, int behind);
int party_should_rejoin(long long gapMs, int playing);
long long party_reported_gap_ms(long long gapMs); /* to the nearest 5 s, at least 5 s */

/* the party as the rules see it */
typedef struct {
  char self[PARTY_ID], host[PARTY_ID];
  int hostOnly;
  PartyMember members[PARTY_MAX_MEMBERS];
  int nMembers;
  PartyPresence presence[PARTY_MAX_MEMBERS]; /* those in the channel, self included once it has said what it does */
  int nPresence;
  char mediaKey[PARTY_KEY];
} PartyView;
/* the member who runs the shared pause (waits for loaders): the host when online, else (in a room anyone controls) the
   first listed member who is online, else self. "" cannot happen. */
const char *party_coordinator(const PartyView *v);
/* members with this media loading or buffering, not in ignored (n ids); out gets up to cap pointers, count returned */
int party_waiting_ids(const PartyView *v, const char *const *ignored, int nIgnored, const char **out, int cap);

/* ---- recognising the host's stream ---- */
/* 1: the host's infoHash (and file, when both name one) or, with no hash on a side, its filename (case-insensitive);
   0: not it */
int party_source_matches(const PartySource *src, const char *infoHash, int fileIdx, const char *filename);
/* an address a guest may be told to open: http(s) to a host that is not this device or a private network */
int party_url_shareable(const char *url);
#endif
