#include "core/jsre.h"
#include "ui/textcase.h"
#include <stdlib.h>
#include <string.h>

/* The pattern becomes a short program, and the program runs in all its places at once, one character of the name after
   the other (no going back): the time is at most the program's length times the name's, whatever the pattern. */
#define PROG_MAX 1024 /* instructions, {n,m} written out */
#define RANGES_MAX 512
#define TEXT_MAX 1024 /* characters of a name that are looked at */
#define DEPTH_MAX 40 /* groups inside groups */
#define LOOKS 4 /* lookaheads inside lookaheads, and the pattern itself */
#define STEPS_MAX 50000000L /* thousands of names against a usual pattern take a tenth of it */

enum { O_CHAR, O_ANY, O_SET, O_BOL, O_EOL, O_WORDB, O_NWORDB, O_SPLIT, O_JMP, O_LOOK, O_NLOOK, O_END };
typedef struct {
  unsigned char op, icase;
  short a, b; /* O_SPLIT, O_JMP, O_LOOK: how far to go on from here; O_SET: its first range and how many */
  int c; /* O_CHAR: the character; O_ANY: 1 when it takes line ends too; O_SET: 1 when it is a [^...] */
} Ins;
typedef struct {
  unsigned short now[PROG_MAX], next[PROG_MAX], stack[PROG_MAX];
  unsigned mark[PROG_MAX], gen;
} Work;
struct JsRe {
  Ins p[PROG_MAX];
  int n;
  int range[RANGES_MAX][2], nr;
  int text[TEXT_MAX], len;
  long steps;
  Work w[LOOKS];
};

/* ---- reading the pattern ---- */
typedef struct {
  JsRe *r;
  const unsigned char *s;
  int n, i;
  int icase, dotall, depth, looks;
  const char *why;
} Parse;

static int other_case(int c) { /* the same letter in the other case (Latin-1, Greek, Cyrillic), else c */
  if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) ||
      (c >= 0x410 && c <= 0x42F))
    return c + 32;
  if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) ||
      (c >= 0x430 && c <= 0x44F))
    return c - 32;
  return c;
}
static int fail(Parse *q, const char *why) {
  if (!q->why)
    q->why = why;
  return 0;
}
static int peek(const Parse *q, const char *s) {
  size_t l = strlen(s);
  return (size_t)(q->n - q->i) >= l && !memcmp(q->s + q->i, s, l);
}
static int take(Parse *q, const char *s) {
  if (!peek(q, s))
    return 0;
  q->i += (int)strlen(s);
  return 1;
}
static int next_char(Parse *q) {
  int c = text_utf8_decode(q->s, q->n, &q->i);
  return c < 0 ? 0xFFFD : c;
}
static int emit(Parse *q, int at, Ins in) { /* put in at at: the blocks after it keep their own jumps (all relative) */
  JsRe *r = q->r;
  if (r->n >= PROG_MAX)
    return fail(q, "too long");
  memmove(r->p + at + 1, r->p + at, (size_t)(r->n - at) * sizeof *r->p);
  r->p[at] = in;
  r->n++;
  return 1;
}
static int add_range(Parse *q, int lo, int hi) {
  JsRe *r = q->r;
  if (r->nr >= RANGES_MAX)
    return fail(q, "too many characters in classes");
  r->range[r->nr][0] = lo;
  r->range[r->nr++][1] = hi;
  return 1;
}
/* \d \w \s and their opposites as ranges; 0 when kind is none of them */
static int add_kind(Parse *q, int kind) {
  static const int D[] = { '0', '9', -1 };
  static const int W[] = { '0', '9', 'A', 'Z', '_', '_', 'a', 'z', -1 };
  static const int S[] = { 9,      13,     32,     32,     0xA0,   0xA0,   0x1680, 0x1680, 0x2000, 0x200A, 0x2028,
                           0x2029, 0x202F, 0x202F, 0x205F, 0x205F, 0x3000, 0x3000, 0xFEFF, 0xFEFF, -1 };
  int k = kind | 32, from = 0;
  const int *t = k == 'd' ? D : k == 'w' ? W : k == 's' ? S : NULL;
  if (!t)
    return 0;
  for (; *t >= 0; t += 2) {
    if (kind == k)
      add_range(q, t[0], t[1]);
    else if (t[0] > from)
      add_range(q, from, t[0] - 1);
    from = t[1] + 1;
  }
  if (kind != k)
    add_range(q, from, 0x10FFFF);
  return 1;
}
static int hex(Parse *q, int digits) {
  int v = 0;
  for (int k = 0; k < digits; k++) {
    int c = q->i < q->n ? q->s[q->i] : 0, l = c | 32;
    int d = c >= '0' && c <= '9' ? c - '0' : l >= 'a' && l <= 'f' ? l - 'a' + 10 : -1;
    if (d < 0)
      return fail(q, "an escape cut short");
    v = v * 16 + d;
    q->i++;
  }
  return v;
}
/* the character an escape stands for (the '\' and its letter c are read already) */
static int escaped(Parse *q, int c) {
  switch (c) {
  case 't':
    return '\t';
  case 'n':
    return '\n';
  case 'r':
    return '\r';
  case 'f':
    return '\f';
  case 'v':
    return '\v';
  case 'x':
    return hex(q, 2);
  case 'u':
    return hex(q, 4);
  }
  if (c == '0' && !(q->i < q->n && q->s[q->i] >= '0' && q->s[q->i] <= '9'))
    return 0;
  if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
    return fail(q, "an escape this does not know");
  return c;
}
static int parse_class(Parse *q) { /* (after the '[') */
  JsRe *r = q->r;
  Ins in = { O_SET, (unsigned char)q->icase, (short)r->nr, 0, take(q, "^") };
  while (!q->why) {
    if (q->i >= q->n)
      return fail(q, "a [ without its ]");
    if (take(q, "]"))
      break;
    int c = next_char(q), kind = 0;
    if (c == '\\') {
      if (q->i >= q->n)
        return fail(q, "a \\ at the end");
      c = next_char(q);
      kind = add_kind(q, c);
      c = c == 'b' || c == '-' ? (c == 'b' ? 8 : '-') : kind ? 0 : escaped(q, c);
    }
    if (kind)
      continue;
    int hi = c;
    if (q->i + 1 < q->n && q->s[q->i] == '-' && q->s[q->i + 1] != ']') { /* a range, unless \d or so ends it */
      int back = q->i++;
      hi = next_char(q);
      if (hi == '\\') {
        int e = q->i < q->n ? next_char(q) : 0;
        if (e && strchr("dDwWsS", e)) {
          q->i = back + 1; /* (the '-' is itself, and the \d is read next) */
          hi = c;
          add_range(q, '-', '-');
        } else
          hi = e == 'b' ? 8 : e == '-' ? '-' : escaped(q, e);
      }
      if (hi < c)
        return fail(q, "a range that goes back");
    }
    add_range(q, c, hi);
  }
  in.b = (short)(r->nr - in.a);
  return emit(q, r->n, in);
}
static int parse_alt(Parse *q);
static int parse_group(Parse *q) { /* (after the '(') */
  JsRe *r = q->r;
  int icase = q->icase, dotall = q->dotall, look = 0, at = r->n;
  if (take(q, "?")) {
    look = take(q, "=") ? O_LOOK : take(q, "!") ? O_NLOOK : 0;
    if (look) {
      if (++q->looks >= LOOKS)
        return fail(q, "too many lookaheads inside each other");
      if (!emit(q, at, (Ins){ (unsigned char)look, 0, 0, 0, 0 }))
        return 0;
    } else if (take(q, "<") || take(q, "P<")) {
      if (peek(q, "=") || peek(q, "!"))
        return fail(q, "it looks behind");
      while (q->i < q->n && q->s[q->i] != '>')
        q->i++;
      if (!take(q, ">"))
        return fail(q, "a group's name without its >");
    } else if (!take(q, ":")) { /* (?i) for what follows in this group, (?i:...) for its own */
      int on = 1;
      for (;; q->i++) {
        int c = q->i < q->n ? q->s[q->i] : 0;
        if (c == 'i')
          q->icase = on;
        else if (c == 's')
          q->dotall = on;
        else if (c == '-' && on)
          on = 0;
        else if (c != 'm') /* (a name has one line) */
          break;
      }
      if (take(q, ")"))
        return -1;
      if (!take(q, ":"))
        return fail(q, "a kind of group this does not know");
    }
  }
  if (!parse_alt(q))
    return 0;
  if (!take(q, ")"))
    return fail(q, "a ( without its )");
  q->icase = icase;
  q->dotall = dotall;
  if (look) {
    q->looks--;
    if (!emit(q, r->n, (Ins){ O_END, 0, 0, 0, 0 }))
      return 0;
    r->p[at].a = (short)(r->n - at);
  }
  return 1;
}
/* one piece: a character, a class, a group. 1; -1 when it is nothing that can be repeated (^, \b, (?i)); 0: failed */
static int parse_atom(Parse *q) {
  JsRe *r = q->r;
  Ins in = { O_CHAR, (unsigned char)q->icase, 0, 0, 0 };
  int c = next_char(q);
  switch (c) {
  case '(':
    return parse_group(q);
  case '[':
    return parse_class(q);
  case '^':
    in.op = O_BOL;
    return emit(q, r->n, in) ? -1 : 0;
  case '$':
    in.op = O_EOL;
    return emit(q, r->n, in) ? -1 : 0;
  case '.':
    in.op = O_ANY;
    in.c = q->dotall;
    return emit(q, r->n, in);
  case '*':
  case '+':
  case '?':
    return fail(q, "nothing to repeat");
  case '\\':
    if (q->i >= q->n)
      return fail(q, "a \\ at the end");
    c = next_char(q);
    if (c == 'b' || c == 'B') {
      in.op = c == 'b' ? O_WORDB : O_NWORDB;
      return emit(q, r->n, in) ? -1 : 0;
    }
    in.a = (short)r->nr;
    if (add_kind(q, c)) {
      in.op = O_SET;
      in.icase = 0;
      in.b = (short)(r->nr - in.a);
    } else {
      in.a = 0;
      in.c = escaped(q, c);
    }
    return q->why ? 0 : emit(q, r->n, in);
  }
  in.c = c;
  return emit(q, r->n, in);
}
static int number(Parse *q, int *v) {
  int from = q->i;
  for (*v = 0; q->i < q->n && q->s[q->i] >= '0' && q->s[q->i] <= '9'; q->i++)
    *v = *v > PROG_MAX ? *v : *v * 10 + q->s[q->i] - '0';
  return q->i > from;
}
/* * + ? {n} {n,} {n,m} after a piece: 1 with lo and hi (-1: no end), 0 when there is none */
static int parse_count(Parse *q, int *lo, int *hi) {
  int from = q->i;
  *lo = 0;
  *hi = -1;
  if (take(q, "*"))
    ;
  else if (take(q, "+"))
    *lo = 1;
  else if (take(q, "?"))
    *hi = 1;
  else if (take(q, "{")) {
    int ok = number(q, lo);
    *hi = *lo;
    if (ok && take(q, ",") && !number(q, hi))
      *hi = -1;
    if (!ok || !take(q, "}")) { /* (a brace that is only a brace) */
      q->i = from;
      return 0;
    }
  } else
    return 0;
  take(q, "?"); /* (as few as possible: the same names match) */
  return 1;
}
static int repeat(Parse *q, int at, int lo, int hi) { /* the piece from at to the end, lo to hi times */
  JsRe *r = q->r;
  int l = r->n - at, copies = hi < 0 ? lo + 1 : hi;
  if (hi >= 0 && hi < lo)
    return fail(q, "a {n,m} that goes back");
  if (!l)
    return 1;
  if ((long)copies * (l + 2) + at > PROG_MAX)
    return fail(q, "too long");
  Ins *one = malloc((size_t)l * sizeof *one);
  if (!one)
    return fail(q, "no memory");
  memcpy(one, r->p + at, (size_t)l * sizeof *one);
  r->n = at;
  for (int k = 0; k < copies; k++) { /* (there is room for all of it: seen above) */
    int loop = hi < 0 && k == lo;
    if (k >= lo)
      r->p[r->n++] = (Ins){ O_SPLIT, 0, 1, (short)(l + 1 + loop), 0 };
    memcpy(r->p + r->n, one, (size_t)l * sizeof *one);
    r->n += l;
    if (loop)
      r->p[r->n++] = (Ins){ O_JMP, 0, (short)-(l + 1), 0, 0 };
  }
  free(one);
  return 1;
}
static int parse_alt(Parse *q) { /* up to a ')' or the end */
  JsRe *r = q->r;
  if (++q->depth > DEPTH_MAX)
    return fail(q, "too many groups inside each other");
  int jump[64], nj = 0, start = r->n;
  while (!q->why && q->i < q->n && q->s[q->i] != ')') {
    if (take(q, "|")) { /* what came before, or what follows */
      if (nj == (int)(sizeof jump / sizeof *jump))
        return fail(q, "too many choices");
      if (!emit(q, start, (Ins){ O_SPLIT, 0, 1, (short)(r->n - start + 2), 0 }))
        return 0;
      jump[nj++] = r->n;
      if (!emit(q, r->n, (Ins){ O_JMP, 0, 0, 0, 0 }))
        return 0;
      start = r->n;
      continue;
    }
    int at = r->n, lo, hi, k = parse_atom(q);
    if (!k)
      return 0;
    if (parse_count(q, &lo, &hi) && (k < 0 ? !fail(q, "nothing to repeat") : !repeat(q, at, lo, hi)))
      return 0;
  }
  for (int k = 0; k < nj; k++)
    r->p[jump[k]].a = (short)(r->n - jump[k]);
  q->depth--;
  return !q->why;
}
JsRe *jsre_new(const char *pat, const char **why) {
  Parse q = { 0 };
  size_t l = strlen(pat);
  *why = "";
  q.s = (const unsigned char *)pat;
  if (l >= 2 && pat[0] == '/') { /* "/.../i": the slashes and the flags are JavaScript's */
    const char *end = strrchr(pat, '/');
    if (end > pat && strspn(end + 1, "dgimsuvy") == strlen(end + 1)) {
      q.icase = strchr(end, 'i') != NULL;
      q.dotall = strchr(end, 's') != NULL;
      l = (size_t)(end - pat - 1);
      q.s++;
    }
  }
  if (!l || l > 2000) {
    *why = l ? "too long" : "it is empty";
    return NULL;
  }
  q.n = (int)l;
  q.r = calloc(1, sizeof *q.r);
  if (!q.r) {
    *why = "no memory";
    return NULL;
  }
  q.r->steps = STEPS_MAX;
  if (parse_alt(&q) && q.i < q.n)
    fail(&q, "a ) without its (");
  if (!q.why)
    emit(&q, q.r->n, (Ins){ O_END, 0, 0, 0, 0 });
  if (q.why) {
    *why = q.why;
    free(q.r);
    return NULL;
  }
  return q.r;
}
void jsre_free(JsRe *r) {
  free(r);
}

/* ---- running it ---- */
static int in_set(const JsRe *r, const Ins *in, int c) {
  for (int k = in->a; k < in->a + in->b; k++)
    if (c >= r->range[k][0] && c <= r->range[k][1])
      return 1;
  return 0;
}
static int takes(const JsRe *r, const Ins *in, int c) {
  switch (in->op) {
  case O_CHAR:
    return c == in->c || (in->icase && other_case(c) == in->c);
  case O_ANY:
    return in->c || (c != '\n' && c != '\r' && c != 0x2028 && c != 0x2029);
  default:
    return (in_set(r, in, c) || (in->icase && in_set(r, in, other_case(c)))) != in->c;
  }
}
static int word_at(const JsRe *r, int at) {
  int c = at >= 0 && at < r->len ? r->text[at] : 0;
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static int run(JsRe *r, int pc, int at, int anywhere, int level);
/* the places reached from pc before the next character, added to list: 1 when one of them is the end, -1 out of steps
 */
static int reach(JsRe *r, Work *w, int pc, int at, int level, unsigned short *list, int *n) {
  int sp = 0;
  if (w->mark[pc] == w->gen)
    return 0;
  w->mark[pc] = w->gen;
  w->stack[sp++] = (unsigned short)pc;
  while (sp) {
    pc = w->stack[--sp];
    const Ins *in = &r->p[pc];
    int to[2] = { -1, -1 };
    if (--r->steps < 0)
      return -1;
    switch (in->op) {
    case O_END:
      return 1;
    case O_JMP:
      to[0] = pc + in->a;
      break;
    case O_SPLIT:
      to[0] = pc + in->a;
      to[1] = pc + in->b;
      break;
    case O_BOL:
      to[0] = at == 0 ? pc + 1 : -1;
      break;
    case O_EOL:
      to[0] = at == r->len ? pc + 1 : -1;
      break;
    case O_WORDB:
    case O_NWORDB:
      to[0] = (word_at(r, at - 1) != word_at(r, at)) == (in->op == O_WORDB) ? pc + 1 : -1;
      break;
    case O_LOOK:
    case O_NLOOK: {
      int m = run(r, pc + 1, at, 0, level + 1);
      if (m < 0)
        return -1;
      to[0] = m == (in->op == O_LOOK) ? pc + in->a : -1;
      break;
    }
    default:
      list[(*n)++] = (unsigned short)pc;
    }
    for (int k = 0; k < 2; k++)
      if (to[k] >= 0 && w->mark[to[k]] != w->gen) { /* (each place once: it fits, and an empty loop ends) */
        w->mark[to[k]] = w->gen;
        w->stack[sp++] = (unsigned short)to[k];
      }
  }
  return 0;
}
static int run(JsRe *r, int pc, int at, int anywhere, int level) {
  Work *w = &r->w[level];
  unsigned short *now = w->now, *next = w->next;
  int n = 0, m;
  w->gen++;
  for (int from = at;; at++) {
    if ((at == from || anywhere) && (m = reach(r, w, pc, at, level, now, &n)))
      return m;
    if (at >= r->len || (!n && !anywhere))
      return 0;
    int nn = 0;
    w->gen++;
    for (int k = 0; k < n; k++) {
      if (--r->steps < 0)
        return -1;
      if (takes(r, &r->p[now[k]], r->text[at]) && (m = reach(r, w, now[k] + 1, at + 1, level, next, &nn)))
        return m;
    }
    unsigned short *t = now;
    now = next;
    next = t;
    n = nn;
  }
}
int jsre_test(JsRe *r, const char *text) {
  int l = (int)strnlen(text, TEXT_MAX * 4), i = 0;
  for (r->len = 0; i < l && r->len < TEXT_MAX;) {
    int c = text_utf8_decode((const unsigned char *)text, l, &i);
    r->text[r->len++] = c < 0 ? 0xFFFD : c;
  }
  return run(r, 0, 0, 1, 0);
}
