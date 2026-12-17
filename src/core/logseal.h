/* The pieces of "Share logs" that touch no state: taking secrets out of log text, the code, and sealing a
   bundle to the public keys of the people listed in logkeys.inc so that only a matching private key opens it (the code
   only finds it). */
#ifndef SB_LOGSEAL_H
#define SB_LOGSEAL_H
#include <stddef.h>

/* one app log line as it is kept: query strings, key-like runs and emails out (malloc'd) */
char *logscrub_line(const char *line);
/* the whole bundle before it leaves the TV: account / addon / debrid tokens, link queries and token-like
   path parts, emails, IP addresses, info hashes shortened (malloc'd) */
char *logscrub_share(const char *text);
/* 4 characters from a 32-letter alphabet, from the system's random source; 0 when it cannot be read */
int logseal_code(char out[5]);
/* a base64 text to bytes; the count */
size_t logseal_unb64(const char *s, unsigned char *out, size_t cap);
/* who may read shared logs: the lines of core/logkeys.inc, one P-256 public key (65 bytes, uncompressed, base64) and
   a name each. logkeys_get gives line i (its name too) and says whether the key is a valid one; logkeys_load keeps the
   valid ones (at most cap, in the file's order) and returns how many */
#define LOGSEAL_MAX_RECIPIENTS 32 /* 64 bytes of header each: the page keeps room for them */
size_t logkeys_count(void);
int logkeys_get(size_t i, unsigned char pub[65], const char **who);
size_t logkeys_load(unsigned char (*pubs)[65], size_t cap);
/* the page left on the relay, base64 of
     "SBL4" | recipients n (1) | one-time key (65) | n x (key id (4) | iv (12) | wrapped content key (32) | tag (16)) |
     iv (12) | tag (16) | AES-256-GCM(gzip(text))
   one random content key encrypts the text once; for each recipient's P-256 public key it is wrapped with
   kek = sha256("stremioorigin-logs-v2|" + code + "|" + one-time key + that public key + shared secret) (AES-256-GCM,
   AAD "SBL4w|" + code), key id = the first 4 bytes of sha256(that public key). The text's AAD is "SBL4|" + code + "|"
   + every header byte before its iv, so a recipient cannot be added, dropped or swapped without the tag failing. The
   first format, "SBL3" (one recipient, no wrapping), is still opened by tools/unseal-log.js. The gzip keeps the newest
   part under 40 000 bytes (the page holds about 64 KB). malloc'd, NULL on failure */
char *logseal_seal(const char *code, const unsigned char (*pubs)[65], size_t n, const char *text, size_t len);
#endif
