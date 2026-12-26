#include "core/updlogic.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifndef _WIN32
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

int upd_ver_cmp(const char *a, const char *b) {
  for (int i = 0; i < 3; i++) {
    long x = a ? strtol(a, NULL, 10) : 0, y = b ? strtol(b, NULL, 10) : 0;
    if (x != y)
      return x > y ? 1 : -1;
    a = a ? strchr(a, '.') : NULL;
    if (a)
      a++;
    b = b ? strchr(b, '.') : NULL;
    if (b)
      b++;
  }
  return 0;
}

static int hex_val(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
int upd_sha_match(const char *got, const char *want) {
  if (!got || !want)
    return 0;
  for (int i = 0; i < 64; i++) {
    int g = hex_val(got[i]), w = hex_val(want[i]);
    if (g < 0 || w < 0 || g != w)
      return 0;
  }
  return !got[64] && !want[64];
}

static int is_app(const char *s) {
  size_t l = strlen(s);
  return l > 4 && s[0] != '.' && !strcmp(s + l - 4, ".app");
}
int upd_pick_app(const char *const *names, int n, const char *prefer, char *out, size_t cap) {
  int found = -1, count = 0;
  for (int i = 0; i < n; i++)
    if (names[i] && is_app(names[i])) {
      count++;
      if (found < 0 || (prefer && !strcmp(names[i], prefer)))
        found = i;
    }
  if (!count || (count > 1 && !(prefer && !strcmp(names[found], prefer))) || strlen(names[found]) >= cap)
    return 0;
  snprintf(out, cap, "%s", names[found]);
  return 1;
}

int upd_bundle_blocker(const char *path, int readOnly, int writable) {
  size_t l = path ? strlen(path) : 0;
  if (l < 6 || path[0] != '/' || strcmp(path + l - 4, ".app"))
    return UPD_BLOCK_NOT_APP;
  if (strstr(path, "/AppTranslocation/"))
    return UPD_BLOCK_TEMPORARY;
  if (readOnly)
    return UPD_BLOCK_READONLY;
  return writable ? UPD_BLOCK_NONE : UPD_BLOCK_FOLDER;
}

int upd_bundle_refusal(const char *runId, const char *runVer, const char *newId, const char *newVer,
                       const char *offeredVer) {
  if (!runId || !newId || !*runId || strcmp(runId, newId))
    return UPD_REFUSE_ID;
  if (!newVer || !*newVer || upd_ver_cmp(newVer, runVer) <= 0)
    return UPD_REFUSE_NOT_NEWER;
  if (offeredVer && *offeredVer && upd_ver_cmp(newVer, offeredVer) < 0)
    return UPD_REFUSE_OFFERED;
  return UPD_REFUSE_NONE;
}

int upd_sideload_url(const char *scheme, const char *ipaUrl, char *out, size_t cap) {
  static const char releasePath[] = "https://github.com/betterstremio/origin/releases/download/";
  if (!scheme || !*scheme || !ipaUrl || strncmp(ipaUrl, releasePath, sizeof releasePath - 1))
    return 0;
  const char *tag = ipaUrl + sizeof releasePath - 1;
  size_t l = strlen(ipaUrl), tagLen = strcspn(tag, "/");
  if (l > 1000 || !tagLen || tag[tagLen] != '/' ||
      tag[strspn(tag, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~/")] ||
      (tag[0] == '.' && (tagLen == 1 || (tagLen == 2 && tag[1] == '.'))))
    return 0;
  const char *asset = tag + tagLen + 1;
  if (strlen(asset) <= 4 || strchr(asset, '/') || strcmp(ipaUrl + l - 4, ".ipa"))
    return 0;
  size_t o = (size_t)snprintf(out, cap, "%s://install?url=", scheme);
  if (o >= cap)
    return 0;
  for (const char *p = ipaUrl; *p; p++) {
    unsigned char c = (unsigned char)*p;
    int plain = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '.' ||
                c == '_' || c == '~';
    if (o + (plain ? 1 : 3) >= cap)
      return 0;
    if (plain)
      out[o++] = (char)c;
    else
      o += (size_t)snprintf(out + o, cap - o, "%%%02X", c);
  }
  out[o] = 0;
  return 1;
}

void upd_safe_name(const char *ver, char *out, size_t cap) {
  size_t o = 0;
  for (const char *p = ver ? ver : ""; *p && o + 1 < cap; p++)
    if ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '.' || *p == '-')
      out[o++] = *p;
  out[o] = 0;
  if (!o)
    snprintf(out, cap, "0");
}

int upd_ver_ok(const char *ver) {
  if (!ver)
    return 0;
  for (int part = 0; part < 3; part++) {
    int n = 0;
    while (ver[n] >= '0' && ver[n] <= '9')
      n++;
    if (n < 1 || n > 6)
      return 0;
    ver += n;
    if (part < 2) {
      if (*ver != '.')
        return 0;
      ver++;
    }
  }
  return !*ver;
}

int upd_url_ok(const char *url) {
  static const char scheme[] = "https://", host[] = "github.com";
  if (!url || strncmp(url, scheme, sizeof scheme - 1))
    return 0;
  const char *h = url + sizeof scheme - 1;
  size_t hl = sizeof host - 1;
  if (strncmp(h, host, hl) ||
      h[hl] != '/') /* the host ends at the first slash: "github.com.evil", "github.com@evil" fail */
    return 0;
  for (const char *p = url; *p; p++)
    if ((unsigned char)*p <= ' ' || *p == 0x7f || *p == '\\')
      return 0;
  return 1;
}

#ifndef _WIN32
int upd_dir_claim(const char *dir) {
  char p[1300];
  if (snprintf(p, sizeof p, "%s/.lock", dir) >= (int)sizeof p)
    return -1;
  int fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600); /* (CLOEXEC: the programs it runs do not hold the lock on) */
  if (fd < 0)
    return -1;
  if (flock(fd, LOCK_EX | LOCK_NB)) {
    close(fd);
    return -1;
  }
  return fd;
}
int upd_dir_busy(const char *dir) {
  char p[1300];
  if (snprintf(p, sizeof p, "%s/.lock", dir) >= (int)sizeof p)
    return 0;
  int fd = open(p, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return 0;
  int busy = flock(fd, LOCK_EX | LOCK_NB) != 0; /* (taken, then let go at once: only a held lock says "busy") */
  close(fd);
  return busy;
}
#else /* (the Windows build has its own update: no work folder here, nothing to hold) */
int upd_dir_claim(const char *dir) {
  (void)dir;
  return -1;
}
int upd_dir_busy(const char *dir) {
  (void)dir;
  return 0;
}
#endif

int upd_work_name_ok(const char *name) {
  static const char P[] = "origin-update-";
  if (!name || strncmp(name, P, sizeof P - 1))
    return 0;
  const char *t = name + sizeof P - 1;
  if (strlen(t) != 6)
    return 0;
  for (int i = 0; i < 6; i++)
    if (!((t[i] >= 'a' && t[i] <= 'z') || (t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= '0' && t[i] <= '9')))
      return 0;
  return 1;
}
int upd_leftover_app_ok(const char *name) {
  static const char NEWP[] = ".Origin-new-", OLDP[] = ".Origin-old-", EXT[] = ".app";
  if (!name)
    return 0;
  const char *p;
  if (!strncmp(name, NEWP, sizeof NEWP - 1))
    p = name + sizeof NEWP - 1;
  else if (!strncmp(name, OLDP, sizeof OLDP - 1))
    p = name + sizeof OLDP - 1;
  else
    return 0;
  size_t n = strlen(p);
  if (n < sizeof EXT || strcmp(p + n - (sizeof EXT - 1), EXT))
    return 0;
  char body[96];
  if (n - (sizeof EXT - 1) >= sizeof body)
    return 0;
  memcpy(body, p, n - (sizeof EXT - 1));
  body[n - (sizeof EXT - 1)] = 0;
  char *dash = strrchr(body, '-');
  if (!dash || dash == body)
    return 0;
  *dash = 0;
  const char *pid = dash + 1;
  size_t pl = strlen(pid);
  if (pl < 1 || pl > 10)
    return 0;
  for (size_t i = 0; i < pl; i++)
    if (pid[i] < '0' || pid[i] > '9')
      return 0;
  return !strcmp(body, "0") || upd_ver_ok(body);
}
#ifndef _WIN32
int upd_work_marked(const char *dir) {
  static const char *const known[] = { ".lock", "Origin.dmg", "mnt" };
  char p[1300];
  for (size_t i = 0; i < sizeof known / sizeof *known; i++) {
    struct stat sb;
    if (snprintf(p, sizeof p, "%s/%s", dir, known[i]) < (int)sizeof p && !lstat(p, &sb))
      return 1;
  }
  DIR *d = opendir(dir);
  if (!d)
    return 0;
  int empty = 1;
  for (struct dirent *e; empty && (e = readdir(d));)
    if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
      empty = 0;
  closedir(d);
  return empty;
}
#else
int upd_work_marked(const char *dir) {
  (void)dir;
  return 0;
}
#endif

int upd_note_clean(char *s) {
  if (s[0] == '@' && strstr(s, " made their first contribution in http"))
    return 0;
  char *by = NULL;
  for (char *p = s; (p = strstr(p, " by @")); p++)
    by = p; /* the last one: a title may hold one of its own */
  if (by) {
    const char *in = strstr(by, " in https://");
    if (in && !strchr(in + 12, ' '))
      *by = 0;
  }
  return 1;
}
