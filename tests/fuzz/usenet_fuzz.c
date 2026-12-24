/* A short mutation fuzz of what a Usenet stream reads from strangers (core/nzb.c, yenc.c, rar.c, nntp.c's address):
   an NZB, a yEnc post and RAR 4 / RAR 5 headers, each valid to start with, then with bytes changed, cut, repeated and
   inserted. Nothing may crash or overrun (run under AddressSanitizer and UBSan by tests/fuzz/run.sh when SB_ASAN is
   set); a buffer is copied to its exact length first, so a read one byte past it is caught. Deterministic: the same
   seed, the same inputs. */
#include "core/nntp.h"
#include "core/nzb.h"
#include "core/rar.h"
#include "core/yenc.h"
#include "core/net.h"
#include <zlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long rs = 7;
static unsigned rnd(void) {
  rs = rs * 6364136223846793005ULL + 1442695040888963407ULL;
  return (unsigned)(rs >> 33);
}
static const char NZB[] =
    "<?xml version=\"1.0\"?>\n<nzb xmlns=\"http://www.newzbin.com/DTD/2003/nzb\"><head><meta type=\"password\">p"
    "</meta></head><file poster=\"a\" subject=\"&quot;Film.part01.rar&quot; yEnc (1/2)\"><groups><group>a.b</group>"
    "</groups><segments><segment bytes=\"10\" number=\"2\">&lt;b@x&gt;</segment><segment bytes=\"10\" number=\"1\">"
    "a&amp;@x</segment></segments></file><file subject='x.par2'><segments><segment bytes='1' number='1'>c@x"
    "</segment></segments></file></nzb>";
static const char YENC[] = "=ybegin part=1 total=2 line=128 size=10 name=a b.mkv\r\n=ypart begin=1 end=5\r\n"
                           "\x72\x8f\x96\x96\x99\r\n=yend size=5 part=1 pcrc32=f7d18982\r\n";
/* the seeds' RAR volumes, made with their checks right: a stored "Film.mkv" split on, 16 bytes of it here */
static unsigned char RAR4[96], RAR5[96];
static size_t rar4n, rar5n;
static size_t vput(unsigned char *p, unsigned long long v) {
  size_t n = 0;
  do {
    p[n] = (unsigned char)(v & 0x7f) | (v > 0x7f ? 0x80 : 0);
    v >>= 7;
    n++;
  } while (v);
  return n;
}
static void le32put(unsigned char *p, unsigned long v) {
  for (int i = 0; i < 4; i++)
    p[i] = (unsigned char)(v >> (8 * i));
}
static void seeds(void) {
  unsigned char *b = RAR4;
  memcpy(b, "Rar!\x1a\x07\x00", 7);
  unsigned char *m = b + 7;
  memset(m, 0, 13);
  m[2] = 0x73;
  m[3] = 0x11;
  m[4] = 0x01;
  m[5] = 13;
  unsigned c = (unsigned)crc32(0L, m + 2, 11);
  m[0] = (unsigned char)c;
  m[1] = (unsigned char)(c >> 8);
  unsigned char *f = b + 20;
  memset(f, 0, 40);
  f[2] = 0x74;
  f[3] = 0x02;
  f[4] = 0x80;
  f[5] = 40;
  le32put(f + 7, 16);
  le32put(f + 11, 40);
  f[24] = 29;
  f[25] = 0x30;
  f[26] = 8;
  memcpy(f + 32, "Film.mkv", 8);
  c = (unsigned)crc32(0L, f + 2, 38);
  f[0] = (unsigned char)c;
  f[1] = (unsigned char)(c >> 8);
  memset(b + 60, 'D', 16);
  rar4n = 76;
  b = RAR5;
  memcpy(b, "Rar!\x1a\x07\x01\x00", 8);
  size_t o = 8;
  unsigned char h[64], body[64];
  for (int blk = 0; blk < 2; blk++) {
    size_t k = 0;
    if (!blk) {
      k += vput(body + k, 1);
      k += vput(body + k, 0);
      k += vput(body + k, 1);
    } else {
      k += vput(body + k, 2);
      k += vput(body + k, 2 | 0x10);
      k += vput(body + k, 16);
      k += vput(body + k, 0);
      k += vput(body + k, 40);
      k += vput(body + k, 0x20);
      k += vput(body + k, 0);
      k += vput(body + k, 0);
      k += vput(body + k, 8);
      memcpy(body + k, "Film.mkv", 8);
      k += 8;
    }
    size_t hk = vput(h, k);
    memcpy(h + hk, body, k);
    hk += k;
    le32put(b + o, crc32(0L, h, (uInt)hk));
    memcpy(b + o + 4, h, hk);
    o += 4 + hk;
  }
  memset(b + o, 'D', 16);
  rar5n = o + 16;
}
/* (nntp.c's connection is never opened here) */
NetSock *net_sock_open(const char *host, int port, int tls, int timeoutMs, char *why, size_t whyCap) {
  return NULL;
}
int net_sock_send(NetSock *s, const void *p, size_t n, int timeoutMs) {
  return 0;
}
long net_sock_recv(NetSock *s, void *p, size_t cap, int timeoutMs) {
  return -1;
}
void net_sock_close(NetSock *s) {}
/* a copy of src, changed a little, in a buffer of its exact length (*n) */
static unsigned char *mutate(const void *src, size_t sn, size_t *n) {
  size_t cap = sn * 2 + 64, l = sn;
  unsigned char *b = malloc(cap);
  memcpy(b, src, sn);
  int k = 1 + rnd() % 8;
  while (k--) {
    unsigned r = rnd() % 6;
    if (r < 2 && l) /* a byte changed */
      b[rnd() % l] = (unsigned char)(rnd() % 4 ? rnd() : "<>&\"'=\r\n.0123456789"[rnd() % 20]);
    else if (r == 2 && l) /* cut short */
      l = rnd() % l;
    else if (r == 3 && l + 16 < cap) { /* bytes inserted */
      size_t at = rnd() % (l + 1), m = 1 + rnd() % 16;
      memmove(b + at + m, b + at, l - at);
      for (size_t i = 0; i < m; i++)
        b[at + i] = (unsigned char)rnd();
      l += m;
    } else if (r == 4 && l && l * 2 < cap) { /* a piece repeated */
      size_t at = rnd() % l, m = 1 + rnd() % (l - at);
      memmove(b + at + m, b + at, l - at);
      l += m;
    } else if (l) /* a bit flipped */
      b[rnd() % l] ^= (unsigned char)(1u << (rnd() % 8));
  }
  unsigned char *exact = malloc(l ? l : 1);
  memcpy(exact, b, l);
  free(b);
  *n = l;
  return exact;
}
int main(int argc, char **argv) {
  long it = argc > 1 ? atol(argv[1]) : 20000;
  rs = argc > 2 ? strtoull(argv[2], NULL, 10) : 7;
  long nzbOk = 0, yOk = 0, rOk = 0;
  seeds();
  {
    RarArc a;
    RarEntry e;
    long long at, nx;
    if (!rar_open(RAR4, rar4n, &a, &at) || rar_block(&a, RAR4 + at, rar4n - (size_t)at, at, &e, &nx) != RAR_FILE ||
        !rar_open(RAR5, rar5n, &a, &at) || rar_block(&a, RAR5 + at, rar5n - (size_t)at, at, &e, &nx) != RAR_FILE) {
      printf("usenet fuzz: the RAR seeds do not read\n");
      return 1;
    }
  }
  for (long i = 0; i < it; i++) {
    size_t n;
    unsigned char *b = mutate(NZB, sizeof NZB - 1, &n);
    Nzb z;
    if (nzb_parse((const char *)b, n, &z)) {
      nzbOk++;
      for (int f = 0; f < z.n; f++)
        for (int s = 0; s < z.files[f].nsegs; s++)
          if (!z.files[f].segs[s].msgid[0])
            return 1;
      nzb_free(&z);
    }
    free(b);
    b = mutate(YENC, sizeof YENC - 1, &n);
    unsigned char out[512];
    size_t ol;
    YencInfo yi;
    yOk += yenc_decode((const char *)b, n, out, n < sizeof out ? n : sizeof out, &ol, &yi) == YENC_OK;
    yenc_head((const char *)b, n, &yi);
    free(b);
    for (int v = 0; v < 2; v++) {
      b = v ? mutate(RAR5, rar5n, &n) : mutate(RAR4, rar4n, &n);
      RarArc a;
      long long at;
      if (rar_open(b, n, &a, &at)) {
        for (int blocks = 0; blocks < 8 && at >= 0 && (size_t)at < n; blocks++) {
          RarEntry e;
          long long nx;
          int r = rar_block(&a, b + at, n - (size_t)at, at, &e, &nx);
          if (r == RAR_FILE)
            rOk++;
          if (r <= 0 || r == RAR_END || nx <= at)
            break;
          at = nx;
        }
      }
      free(b);
    }
    b = mutate("nntps://user:pa%40ss@news.example.com:563/8", 43, &n);
    char s[128];
    memcpy(s, b, n < sizeof s - 1 ? n : sizeof s - 1);
    s[n < sizeof s - 1 ? n : sizeof s - 1] = 0;
    NntpServer sv;
    if (nntp_server_parse(s, &sv)) {
      char f[1024];
      nntp_server_format(&sv, f, sizeof f);
      nntp_server_label(&sv, f, sizeof f);
    }
    free(b);
  }
  printf("usenet fuzz: %ld inputs; %ld NZBs, %ld yEnc posts and %ld RAR entries still read\n", it, nzbOk, yOk, rOk);
  return 0;
}
