/* A small matcher for the JavaScript patterns addons send ("/S01E0?2\b/i", a stream's fileMustInclude): the same answer
   on every platform, where the system's regcomp does not read them (and Windows has none). It only says whether a name
   matches. It reads groups, (?:...), named groups, |, classes, \d \w \s \b and their opposites, * + ? {n,m} (also
   lazy), ^ $ . and lookahead; and (?i) or (?i:...), which other languages have. Not backreferences, lookbehind or
   \p{...}. */
#ifndef SB_JSRE_H
#define SB_JSRE_H

typedef struct JsRe JsRe;
/* pat: "/.../flags", or the pattern alone. NULL when it cannot be read, with *why for the log */
JsRe *jsre_new(const char *pat, const char **why);
/* 1 when text holds a match, 0 when not; -1 once the pattern has used all the steps it gets (for all its calls
   together: a pattern made to be slow cannot hold a thread) */
int jsre_test(JsRe *r, const char *text);
void jsre_free(JsRe *r);
#endif
