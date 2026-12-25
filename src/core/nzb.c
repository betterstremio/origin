#include "core/nzb.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define NZB_FILES_MAX 20000
#define NZB_SEGS_MAX 2000000

/* text with XML's entities decoded (&amp; &lt; &gt; &quot; &apos; &#N; &#xN;), cut to cap */
static void xml_text(const char *p, size_t n, char *out, size_t cap) {
  size_t o = 0;
  for (size_t i = 0; i < n && o + 1 < cap;) {
    if (p[i] != '&') {
      out[o++] = p[i++];
      continue;
    }
    const char *semi = memchr(p + i, ';', n - i < 12 ? n - i : 12);
    if (!semi) {
      out[o++] = p[i++];
      continue;
    }
    size_t el = (size_t)(semi - (p + i)) + 1;
    const char *ent = p + i + 1;
    unsigned long cp = 0;
    if (!strncmp(ent, "amp;", 4))
      cp = '&';
    else if (!strncmp(ent, "lt;", 3))
      cp = '<';
    else if (!strncmp(ent, "gt;", 3))
      cp = '>';
    else if (!strncmp(ent, "quot;", 5))
      cp = '"';
    else if (!strncmp(ent, "apos;", 5))
      cp = '\'';
    else if (ent[0] == '#')
      cp = ent[1] == 'x' || ent[1] == 'X' ? strtoul(ent + 2, NULL, 16) : strtoul(ent + 1, NULL, 10);
    if (!cp || cp > 0x10ffff) {
      out[o++] = p[i++];
      continue;
    }
    char u[4];
    int ul = 0;
    if (cp < 0x80)
      u[ul++] = (char)cp;
    else if (cp < 0x800) {
      u[ul++] = (char)(0xc0 | cp >> 6);
      u[ul++] = (char)(0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
      u[ul++] = (char)(0xe0 | cp >> 12);
      u[ul++] = (char)(0x80 | ((cp >> 6) & 0x3f));
      u[ul++] = (char)(0x80 | (cp & 0x3f));
    } else {
      u[ul++] = (char)(0xf0 | cp >> 18);
      u[ul++] = (char)(0x80 | ((cp >> 12) & 0x3f));
      u[ul++] = (char)(0x80 | ((cp >> 6) & 0x3f));
      u[ul++] = (char)(0x80 | (cp & 0x3f));
    }
    if (o + (size_t)ul + 1 > cap)
      break;
    memcpy(out + o, u, (size_t)ul);
    o += (size_t)ul;
    i += el;
  }
  out[o] = 0;
}
/* the value of attribute name inside a tag [t, te); 0 when absent */
static int attr(const char *t, const char *te, const char *name, char *out, size_t cap) {
  size_t nl = strlen(name);
  for (const char *s = t + 1; s + nl + 2 < te; s++) {
    if (!isspace((unsigned char)s[-1]) || strncasecmp(s, name, nl))
      continue;
    const char *v = s + nl;
    while (v < te && isspace((unsigned char)*v))
      v++;
    if (v >= te || *v != '=')
      continue;
    v++;
    while (v < te && isspace((unsigned char)*v))
      v++;
    if (v >= te || (*v != '"' && *v != '\''))
      continue;
    char q = *v++;
    const char *ve = memchr(v, q, (size_t)(te - v));
    if (!ve)
      return 0;
    xml_text(v, (size_t)(ve - v), out, cap);
    return 1;
  }
  return 0;
}
/* the next tag named name ("<name" then a space, '>' or '/') at or after p: its start, *te its '>' */
static const char *tag(const char *p, const char *e, const char *name, const char **te) {
  size_t nl = strlen(name);
  for (const char *s = p; s && s < e; s++) {
    s = memchr(s, '<', (size_t)(e - s));
    if (!s)
      return NULL;
    if ((size_t)(e - s) > nl + 1 && !strncasecmp(s + 1, name, nl) &&
        (isspace((unsigned char)s[nl + 1]) || s[nl + 1] == '>' || s[nl + 1] == '/')) {
      const char *g = memchr(s, '>', (size_t)(e - s));
      if (!g)
        return NULL;
      *te = g;
      return s;
    }
  }
  return NULL;
}
static const char *find(const char *p, const char *e, const char *what) {
  size_t wl = strlen(what);
  for (const char *s = p; s + wl <= e; s++) {
    s = memchr(s, what[0], (size_t)(e - s));
    if (!s || s + wl > e)
      return NULL;
    if (!strncasecmp(s, what, wl))
      return s;
  }
  return NULL;
}
static const char *ext_of(const char *name) {
  const char *d = strrchr(name, '.');
  return d ? d + 1 : "";
}
int nzb_is_media_name(const char *name) {
  static const char *const M[] = {
    "mkv", "mp4", "avi", "m4v", "mov", "ts", "m2ts", "webm", "wmv", "mpg", "mpeg", NULL
  };
  const char *x = ext_of(name);
  for (int i = 0; M[i]; i++)
    if (!strcasecmp(x, M[i]))
      return 1;
  return 0;
}
int nzb_rar_vol(const char *name) {
  const char *x = ext_of(name);
  size_t l = strlen(name);
  if (!strcasecmp(x, "rar")) {
    /* name.partNN.rar: NN - 1; name.rar: 0 */
    const char *p = name + l - 4;
    const char *d = p;
    while (d > name && isdigit((unsigned char)d[-1]))
      d--;
    if (d < p && d - name >= 5 && !strncasecmp(d - 5, ".part", 5))
      return atoi(d) > 0 ? atoi(d) - 1 : 0;
    return 0;
  }
  if ((x[0] == 'r' || x[0] == 'R') && isdigit((unsigned char)x[1]) && isdigit((unsigned char)x[2]) &&
      (!x[3] || (isdigit((unsigned char)x[3]) && !x[4])))
    return atoi(x + 1) + 1; /* .r00 follows .rar */
  if (isdigit((unsigned char)x[0]) && isdigit((unsigned char)x[1]) && isdigit((unsigned char)x[2]) && !x[3])
    return atoi(x); /* .001, .002...: a split file, the first one is 1 */
  return -1;
}
size_t nzb_rar_set(const char *name) {
  const char *x = ext_of(name);
  if (nzb_rar_vol(name) < 0)
    return strlen(name);
  size_t l = (size_t)(x - name) - 1, d = l;
  while (!strcasecmp(x, "rar") && d && isdigit((unsigned char)name[d - 1]))
    d--;
  return d < l && d >= 5 && !strncasecmp(name + d - 5, ".part", 5) ? d - 5 : l;
}
int nzb_kind(const char *name) {
  if (!name[0])
    return NZB_OTHER;
  const char *x = ext_of(name);
  if (!strcasecmp(x, "par2"))
    return NZB_PAR2;
  if (nzb_is_media_name(name))
    return NZB_MEDIA;
  if (nzb_rar_vol(name) >= 0 && strcasecmp(x, "001") && (x[0] == 'r' || x[0] == 'R'))
    return NZB_RAR;
  return NZB_OTHER;
}
/* the file's name in a subject: what is between the first pair of double quotes, else the first word with a known
   extension */
static void subject_name(const char *subj, char *out, size_t cap) {
  out[0] = 0;
  const char *q = strchr(subj, '"'), *q2 = q ? strchr(q + 1, '"') : NULL;
  if (q && q2 && q2 > q + 1) {
    size_t l = (size_t)(q2 - q - 1);
    if (l >= cap)
      l = cap - 1;
    memcpy(out, q + 1, l);
    out[l] = 0;
    return;
  }
  for (const char *s = subj; *s;) {
    while (*s == ' ')
      s++;
    size_t l = strcspn(s, " ");
    if (l && l < cap) {
      char w[256];
      size_t wl = l < sizeof w ? l : sizeof w - 1;
      memcpy(w, s, wl);
      w[wl] = 0;
      if (nzb_kind(w) != NZB_OTHER || nzb_rar_vol(w) >= 0) {
        memcpy(out, w, wl + 1);
        return;
      }
    }
    s += l;
  }
}
static int seg_cmp(const void *a, const void *b) {
  const NzbSeg *x = a, *y = b;
  return x->number < y->number ? -1 : x->number > y->number;
}
void nzb_free(Nzb *z) {
  for (int i = 0; i < z->n; i++) {
    for (int k = 0; k < z->files[i].nsegs; k++)
      free(z->files[i].segs[k].msgid);
    free(z->files[i].segs);
  }
  free(z->files);
  memset(z, 0, sizeof *z);
}
static int add_seg(NzbFile *f, int *cap, int number, long bytes, const char *id, size_t idl) {
  if (f->nsegs >= NZB_SEGS_MAX)
    return 0;
  if (f->nsegs == *cap) {
    int nc = *cap ? *cap * 2 : 64;
    NzbSeg *ns = realloc(f->segs, (size_t)nc * sizeof *ns);
    if (!ns)
      return 0;
    f->segs = ns;
    *cap = nc;
  }
  char buf[512];
  xml_text(id, idl, buf, sizeof buf);
  char *b = buf;
  while (*b && isspace((unsigned char)*b))
    b++;
  size_t bl = strlen(b);
  while (bl && isspace((unsigned char)b[bl - 1]))
    b[--bl] = 0;
  if (*b == '<' && bl > 1 && b[bl - 1] == '>') {
    b[--bl] = 0;
    b++;
    bl--;
  }
  if (!bl || strpbrk(b, "\r\n<> \t"))
    return 1; /* (an id that could break the command it goes into is left out: the part then counts as missing) */
  char *m = malloc(bl + 1);
  if (!m)
    return 0;
  memcpy(m, b, bl + 1);
  NzbSeg *s = &f->segs[f->nsegs++];
  s->number = number;
  s->bytes = bytes;
  s->msgid = m;
  return 1;
}
int nzb_parse(const char *xml, size_t n, Nzb *out) {
  memset(out, 0, sizeof *out);
  const char *p = xml, *e = xml + n, *te;
  int fcap = 0;
  /* <head><meta type="password">...</meta></head> */
  const char *h = tag(p, e, "head", &te), *he = h ? find(te, e, "</head") : NULL;
  for (const char *m = he ? tag(te, he, "meta", &te) : NULL; m; m = tag(te, he, "meta", &te)) {
    char ty[32];
    if (attr(m, te, "type", ty, sizeof ty) && !strcasecmp(ty, "password") && te[-1] != '/') {
      const char *c = find(te + 1, he, "</meta");
      if (c)
        xml_text(te + 1, (size_t)(c - te - 1), out->password, sizeof out->password);
    }
  }
  for (const char *f = tag(p, e, "file", &te); f; f = tag(p, e, "file", &te)) {
    const char *fe = find(te, e, "</file");
    if (!fe)
      fe = e;
    if (out->n >= NZB_FILES_MAX)
      break;
    if (out->n == fcap) {
      int nc = fcap ? fcap * 2 : 16;
      NzbFile *nf = realloc(out->files, (size_t)nc * sizeof *nf);
      if (!nf)
        break;
      out->files = nf;
      fcap = nc;
    }
    NzbFile *z = &out->files[out->n];
    memset(z, 0, sizeof *z);
    attr(f, te, "subject", z->subject, sizeof z->subject);
    subject_name(z->subject, z->name, sizeof z->name);
    int scap = 0;
    const char *st;
    for (const char *s = tag(te, fe, "segment", &st); s; s = tag(st, fe, "segment", &st)) {
      char num[24] = "", by[24] = "";
      attr(s, st, "number", num, sizeof num);
      attr(s, st, "bytes", by, sizeof by);
      if (st[-1] == '/')
        continue; /* (<segment .../>: no message id) */
      /* the id is text, which has no "<" (XML writes it &lt;): the end tag is the next "<", or this is not a segment.
         (A search to the file's end for each tag made a list of unclosed ones take time with the square of its size) */
      const char *c = memchr(st + 1, '<', (size_t)(fe - st - 1));
      if (!c || (size_t)(fe - c) < 9 || strncasecmp(c, "</segment", 9))
        continue;
      long number = strtol(num, NULL, 10), bytes = strtol(by, NULL, 10);
      if (number < 1 || number > NZB_SEGS_MAX || bytes < 0)
        continue;
      if (!add_seg(z, &scap, (int)number, bytes, st + 1, (size_t)(c - st - 1)))
        break;
    }
    p = fe < e ? fe + 1 : e;
    if (!z->nsegs) {
      free(z->segs);
      continue;
    }
    qsort(z->segs, (size_t)z->nsegs, sizeof *z->segs, seg_cmp);
    int k = 0;
    for (int i = 0; i < z->nsegs; i++) { /* the same number twice (a repost): the first one is kept */
      if (k && z->segs[k - 1].number == z->segs[i].number) {
        free(z->segs[i].msgid);
        continue;
      }
      z->segs[k++] = z->segs[i];
    }
    z->nsegs = k;
    for (int i = 0; i < z->nsegs; i++)
      z->bytes += z->segs[i].bytes;
    z->kind = nzb_kind(z->name);
    z->vol = nzb_rar_vol(z->name);
    out->n++;
  }
  if (!out->n) {
    nzb_free(out);
    return 0;
  }
  return 1;
}
