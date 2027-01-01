/* A launcher's link, as webOS hands it to a native app: {"event":"launch"|"relaunch",...,"parameters":{...}} (argv[1]
   at the start on webOS 6 and later, and SAM's registerApp answer while the app runs), or the parameters themselves
   (argv[1] on older TVs). parameters.contentTarget is the stremio:///detail/<type>/<id>[/<video id>] that launchers
   such as Home+ send for a Continue Watching card; "fromStart": true (only that value) asks for the start. Header
   only: the app (core/app.c) and its test (tests/launchlink) share it. */
#ifndef SB_LAUNCHLINK_H
#define SB_LAUNCHLINK_H
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

/* 1 with the link as origin:///detail/... in out, and *fromStart; 0 when the launch names no title (out is then "") */
static inline int launch_link(const char *json, char *out, size_t n, int *fromStart) {
  *fromStart = 0;
  if (n)
    out[0] = 0;
  cJSON *j = json ? cJSON_Parse(json) : NULL;
  cJSON *p = j ? cJSON_GetObjectItemCaseSensitive(j, "parameters") : NULL;
  if (!cJSON_IsObject(p))
    p = j;
  const char *ct = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(p, "contentTarget"));
  int ok = ct && !strncmp(ct, "stremio:///detail/", 18) && ct[18] && strlen(ct) - 11 + 10 < n;
  if (ok) {
    snprintf(out, n, "origin:///%s", ct + 11); /* (stremio:/// -> origin:///, the rest as it is) */
    *fromStart = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "fromStart"));
  }
  cJSON_Delete(j);
  return ok;
}
#endif
