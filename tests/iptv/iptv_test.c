/* Live TV playlists: the M3U text read into channels (attributes, categories, line ends, bad lines, the caps), the
   Xtream login as an address, and the channel ids that stay the same when a playlist is fetched again. */
#include "core/iptv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c)                                           \
  do {                                                     \
    if (!(c)) {                                            \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
      fails++;                                             \
    }                                                      \
  } while (0)
#define LID "0a1b2c3d"
/* what version 3.2.1 gave the first and the third channel of tvg-id "la1" */
#define OLD_HD "1c30d55fb009"
#define OLD_4K "46c565dc8e37"

static int parse(const char *t, IptvList *l) {
  return iptv_parse(t, strlen(t), LID, l);
}
static int has_group(const IptvList *l, const char *g) {
  for (int i = 0; i < l->ngroups; i++)
    if (!strcmp(iptv_group_name(l, i), g))
      return 1;
  return 0;
}

static void basics(void) {
  const char *t = "#EXTM3U\n"
                  "#EXTINF:-1 tvg-id=\"bbc1.uk\" tvg-name=\"BBC One\" tvg-logo=\"http://l.example/bbc1.png\" "
                  "group-title=\"News\",BBC One HD\n"
                  "http://s.example:8080/live/u/p/1.ts\n"
                  "#EXTINF:-1 tvg-id=\"\" group-title=\"Sport\",Eurosport, 1\n"
                  "https://s.example/live/2.m3u8\n";
  IptvList l;
  CHECK(parse(t, &l) == 2);
  CHECK(l.n == 2 && l.skipped == 0 && !l.truncated);
  CHECK(!strcmp(iptv_name(&l, 0), "BBC One HD"));
  CHECK(!strcmp(iptv_logo(&l, 0), "http://l.example/bbc1.png"));
  CHECK(!strcmp(iptv_tvg_id(&l, 0), "bbc1.uk"));
  CHECK(!strcmp(iptv_url(&l, 0), "http://s.example:8080/live/u/p/1.ts"));
  CHECK(!strcmp(iptv_group(&l, 0), "News"));
  CHECK(!strcmp(iptv_name(&l, 1), "Eurosport, 1")); /* a comma inside the name */
  CHECK(!strcmp(iptv_group(&l, 1), "Sport"));
  CHECK(!strcmp(iptv_logo(&l, 1), ""));
  CHECK(has_group(&l, "News") && has_group(&l, "Sport") && has_group(&l, ""));
  int total = 0;
  for (int g = 0; g < l.ngroups; g++)
    total += l.groupCount[g];
  CHECK(total == 2);
  iptv_free(&l);
}

static void line_ends_and_bom(void) {
  const char *crlf = "\xef\xbb\xbf#EXTM3U\r\n#EXTINF:-1 group-title=\"A\",One\r\nhttp://a/1\r\n\r\n"
                     "#EXTINF:-1,Two\r\nhttp://a/2\r\n";
  IptvList l;
  CHECK(parse(crlf, &l) == 2);
  CHECK(!strcmp(iptv_name(&l, 0), "One") && !strcmp(iptv_url(&l, 0), "http://a/1"));
  CHECK(!strcmp(iptv_name(&l, 1), "Two") && !strcmp(iptv_group(&l, 1), ""));
  iptv_free(&l);
  const char *cr = "#EXTM3U\r#EXTINF:-1,One\rhttp://a/1\r#EXTINF:-1,Two\rhttp://a/2";
  CHECK(parse(cr, &l) == 2); /* old Mac line ends, no final line break */
  CHECK(!strcmp(iptv_url(&l, 1), "http://a/2"));
  iptv_free(&l);
}

static void attribute_forms(void) {
  const char *t = "#EXTM3U\n"
                  "#EXTINF:-1 group-title='Kids' tvg-logo='http://l/x.png',Single quotes\nhttp://a/1\n"
                  "#EXTINF:0 group-title=Movies tvg-id=m1,Unquoted\nhttp://a/2\n"
                  "#EXTINF:-1 TVG-ID=\"up1\" Group-Title=\"Up\",Upper case keys\nhttp://a/3\n"
                  "#EXTINF:-1,\nhttp://a/4\n" /* no name at all */
                  "#EXTINF:-1 tvg-name=\"Only tvg name\",\nhttp://a/5\n"
                  "#EXTINF:-1 tvg-id=\"only.id\",\nhttp://a/6\n"
                  "#EXTINF:-1 group-title=\"Quoted, comma\" tvg-logo=\"http://l/y.png\",Name\nhttp://a/7\n"
                  "#EXTINF:-1 tvg-logo=\"http://l/z.png\"\nhttp://a/8\n"; /* no comma: no name */
  IptvList l;
  CHECK(parse(t, &l) == 8);
  CHECK(!strcmp(iptv_group(&l, 0), "Kids") && !strcmp(iptv_logo(&l, 0), "http://l/x.png"));
  CHECK(!strcmp(iptv_group(&l, 1), "Movies") && !strcmp(iptv_tvg_id(&l, 1), "m1"));
  CHECK(!strcmp(iptv_group(&l, 2), "Up") && !strcmp(iptv_tvg_id(&l, 2), "up1"));
  CHECK(!strcmp(iptv_name(&l, 3), "4")); /* the address's last part */
  CHECK(!strcmp(iptv_name(&l, 4), "Only tvg name"));
  CHECK(!strcmp(iptv_name(&l, 5), "only.id"));
  CHECK(!strcmp(iptv_group(&l, 6), "Quoted, comma") && !strcmp(iptv_name(&l, 6), "Name"));
  CHECK(!strcmp(iptv_logo(&l, 7), "http://l/z.png") && !strcmp(iptv_name(&l, 7), "8"));
  iptv_free(&l);
}

static void odd_lines(void) {
  const char *t = "#EXTM3U\n"
                  "#EXTINF:-1 group-title=\"G\",Has options\n#EXTVLCOPT:http-user-agent=VLC\n#KODIPROP:x=y\n"
                  "http://a/1|User-Agent=VLC&Referer=x\n" /* Kodi's header suffix is dropped */
                  "#EXTINF:-1,Rtmp\nrtmp://a/live\n"
                  "#EXTINF:-1,Rtsp\nrtsp://a/live\n"
                  "#EXTINF:-1,Spaced\nhttp://a/with space\n"
                  "#EXTINF:-1,Dangling\n" /* two #EXTINF, the address goes to the later */
                  "#EXTINF:-1,Later\nHTTP://A/2\n"
                  "#EXTGRP:From group line\n#EXTINF:-1,Grouped\nhttp://a/3\n"
                  "#EXTINF:-1,Last, no address\n";
  IptvList l;
  CHECK(parse(t, &l) == 3);
  CHECK(l.skipped == 3); /* rtmp, rtsp and the spaced one */
  CHECK(!strcmp(iptv_url(&l, 0), "http://a/1"));
  CHECK(!strcmp(iptv_name(&l, 1), "Later") && !strcmp(iptv_url(&l, 1), "HTTP://A/2"));
  CHECK(!strcmp(iptv_name(&l, 2), "Grouped"));
  iptv_free(&l);
  /* a plain list of addresses, no #EXTINF */
  CHECK(parse("http://h.example/live/one.ts\nhttp://h.example/live/two.ts\n", &l) == 2);
  CHECK(!strcmp(iptv_name(&l, 0), "one.ts"));
  iptv_free(&l);
}

static void not_a_playlist(void) {
  IptvList l;
  CHECK(parse("", &l) == 0);
  CHECK(parse("<html><body><a href=\"http://x\">404</a></body></html>", &l) == 0);
  CHECK(parse("{\"user_info\":{\"auth\":0}}", &l) == 0);
  CHECK(parse("#EXTM3U\n", &l) == 0);
  CHECK(parse("#EXTM3U\n#EXTINF:-1,Only rtmp\nrtmp://a/b\n", &l) == 0 && l.skipped == 1);
  CHECK(iptv_parse(NULL, 5, LID, &l) == 0);
  /* control characters in a name are spaces; an overlong name is cut, never in the middle of a letter */
  char *big = malloc(2000);
  strcpy(big, "#EXTINF:-1,Tab\there ");
  for (int i = 0; i < 400; i++)
    strcat(big, "\xc3\xa9");
  strcat(big, "\nhttp://a/1\n");
  CHECK(parse(big, &l) == 1);
  CHECK(!strncmp(iptv_name(&l, 0), "Tab here ", 9));
  size_t n = strlen(iptv_name(&l, 0));
  CHECK(n < 256 && n % 2 == 1); /* "Tab here " is 9 bytes, then whole two-byte letters */
  iptv_free(&l);
  free(big);
}

/* a playlist of n channels */
static char *make(int n, int shuffle, const char *tail) {
  size_t cap = (size_t)n * 160 + 64;
  char *t = malloc(cap + strlen(tail));
  size_t o = (size_t)snprintf(t, cap, "#EXTM3U\n");
  for (int k = 0; k < n; k++) {
    int i = shuffle ? (k * 7919) % n : k;
    o += (size_t)snprintf(t + o, cap - o,
                          "#EXTINF:-1 tvg-id=\"ch%d.x\" tvg-logo=\"http://l/%d.png\" group-title=\"G%d\",Channel %d\n"
                          "http://h/live/%d.ts?t=%d\n",
                          i, i, i % 40, i, i, shuffle ? 1000 + k : 0);
  }
  strcpy(t + o, tail);
  return t;
}

static void caps(void) {
  IptvList l;
  char *t = make(IPTV_MAX_CHANNELS + 500, 0, "");
  int n = parse(t, &l);
  CHECK(n == IPTV_MAX_CHANNELS && l.n == IPTV_MAX_CHANNELS && l.truncated);
  CHECK(l.ngroups == 41); /* 40 and the empty one */
  CHECK(!strcmp(iptv_name(&l, IPTV_MAX_CHANNELS - 1), "Channel 19999"));
  iptv_free(&l);
  free(t);
  /* a text past the byte cap: its start is read, cut at a line end */
  size_t big = (size_t)IPTV_MAX_BYTES + 4096;
  char *b = malloc(big + 1);
  size_t o = (size_t)snprintf(b, big + 1, "#EXTM3U\n");
  while (o + 80 < big)
    o += (size_t)snprintf(b + o, big + 1 - o, "#EXTINF:-1,x\nhttp://h/1\n");
  b[o] = 0;
  n = iptv_parse(b, o, LID, &l);
  CHECK(n > 0 && l.truncated);
  iptv_free(&l);
  free(b);
  /* more categories than are told apart: the later ones are channels of no category */
  size_t cap = (size_t)(IPTV_MAX_GROUPS + 100) * 80 + 64;
  char *g = malloc(cap);
  o = (size_t)snprintf(g, cap, "#EXTM3U\n");
  for (int i = 0; i < IPTV_MAX_GROUPS + 100; i++)
    o += (size_t)snprintf(g + o, cap - o, "#EXTINF:-1 group-title=\"Cat %d\",C%d\nhttp://h/%d\n", i, i, i);
  CHECK(parse(g, &l) == IPTV_MAX_GROUPS + 100);
  CHECK(l.ngroups == IPTV_MAX_GROUPS);
  CHECK(!strcmp(iptv_group(&l, IPTV_MAX_GROUPS + 50), ""));
  CHECK(!strcmp(iptv_group(&l, 3), "Cat 3"));
  iptv_free(&l);
  free(g);
  /* an address and a name past their limits are left out or cut */
  char *u = malloc(IPTV_URL_MAX + 100);
  strcpy(u, "#EXTM3U\n#EXTINF:-1,Long\nhttp://h/");
  size_t ul = strlen(u);
  memset(u + ul, 'a', IPTV_URL_MAX);
  strcpy(u + ul + IPTV_URL_MAX, "\n#EXTINF:-1,Short\nhttp://h/ok\n");
  CHECK(parse(u, &l) == 1 && l.skipped == 1 && !strcmp(iptv_name(&l, 0), "Short"));
  iptv_free(&l);
  free(u);
}

static void ids(void) {
  IptvList a, b;
  char *t1 = make(300, 0, ""), *t2 = make(300, 1, "");
  CHECK(parse(t1, &a) == 300 && parse(t2, &b) == 300);
  int same = 0;
  for (int i = 0; i < a.n; i++) {
    int j = iptv_find(&b, a.ch[i].id); /* the order and the addresses differ: the id of a channel does not */
    if (j >= 0 && !strcmp(iptv_name(&a, i), iptv_name(&b, j)) && strcmp(iptv_url(&a, i), iptv_url(&b, j)))
      same++;
  }
  CHECK(same == 300);
  for (int i = 0; i < a.n; i++) /* and each is found where it is, with the table or without it */
    CHECK(iptv_find(&a, a.ch[i].id) == i);
  CHECK(a.nslots >= 600 && iptv_find(&a, "iptv:" LID ":000000000000") < 0 && iptv_find(&a, "") < 0);
  free(a.slots);
  a.slots = NULL;
  CHECK(iptv_find(&a, a.ch[299].id) == 299 && iptv_find(&a, "x") < 0);
  for (int i = 0; i < a.n; i += 7) /* all different, all well formed */
    CHECK(strlen(a.ch[i].id) == 26 && !strncmp(a.ch[i].id, "iptv:" LID ":", 14));
  for (int i = 1; i < 50; i++)
    CHECK(strcmp(a.ch[i].id, a.ch[i - 1].id));
  char lid[9];
  CHECK(iptv_id_list(a.ch[0].id, lid) && !strcmp(lid, LID));
  CHECK(!iptv_id_list("iptv:zz", lid) && !iptv_id_list("tt1234567", lid) && !iptv_id_list("iptv:0a1b2c3dXabc", lid));
  CHECK(iptv_is_id(a.ch[3].id) && !iptv_is_id("tt0111161") && !iptv_is_id(NULL));
  iptv_free(&a);
  iptv_free(&b);
  free(t1);
  free(t2);

  /* another playlist: another id for the same channel */
  const char *one = "#EXTINF:-1 tvg-id=\"x\",X\nhttp://a/1\n";
  CHECK(parse(one, &a) == 1 && iptv_parse(one, strlen(one), "ffffffff", &b) == 1);
  CHECK(strcmp(a.ch[0].id, b.ch[0].id) && !strncmp(b.ch[0].id, "iptv:ffffffff:", 14));
  iptv_free(&a);
  iptv_free(&b);

  /* with no tvg-id the name is the key, whatever its case, spaces or marks; the group and address are not */
  const char *n1 = "#EXTINF:-1 group-title=\"A\",Das Erste HD\nhttp://a/1\n";
  const char *n2 = "#EXTINF:-1 group-title=\"B\",das-erste  hd\nhttp://other/9?token=abc\n";
  CHECK(parse(n1, &a) == 1 && parse(n2, &b) == 1 && !strcmp(a.ch[0].id, b.ch[0].id));
  iptv_free(&a);
  iptv_free(&b);

  /* the same key twice: told apart by the order, and the same on every fetch */
  const char *twin = "#EXTINF:-1 tvg-id=\"cnn\",CNN HD\nhttp://a/hd\n#EXTINF:-1 tvg-id=\"cnn\",CNN SD\nhttp://a/sd\n"
                     "#EXTINF:-1,CNN HD\nhttp://a/x\n#EXTINF:-1,Same\nhttp://a/s1\n#EXTINF:-1,Same\nhttp://a/s2\n";
  CHECK(parse(twin, &a) == 5 && parse(twin, &b) == 5);
  for (int i = 0; i < 5; i++) {
    CHECK(!strcmp(a.ch[i].id, b.ch[i].id));
    for (int j = 0; j < i; j++)
      CHECK(strcmp(a.ch[i].id, a.ch[j].id));
  }
  iptv_free(&a);
  iptv_free(&b);

  /* a bad list id is not trusted into the ids */
  CHECK(iptv_parse(one, strlen(one), "../../x", &a) == 1 && !strncmp(a.ch[0].id, "iptv:00000000:", 14));
  iptv_free(&a);
}

/* a channel's id by its name; "" when it is not there */
static const char *id_of(const IptvList *l, const char *name) {
  for (int i = 0; i < l->n; i++)
    if (!strcmp(iptv_name(l, i), name))
      return l->ch[i].id;
  return "";
}
static uint64_t bits(const char *id) {
  return *id ? strtoull(id + 14, NULL, 16) : 0;
}
#define CH(tvg, name) "#EXTINF:-1 tvg-id=\"" tvg "\"," name "\nhttp://a/" tvg "/" name "\n"
/* channels of one tvg-id (HD, FHD, 4K): each keeps its id, and what the viewer chose for it, whatever the provider adds
   or removes around it */
static void shared_ids(void) {
  IptvList one, two, three;
  IptvKept *kept = NULL;
  int nkept = 0;
  /* the order does not matter any more */
  CHECK(parse(CH("la1", "HD") CH("la1", "FHD") CH("x", "X"), &one) == 3 &&
        parse(CH("x", "X") CH("la1", "4K") CH("la1", "FHD") CH("la1", "HD"), &two) == 4);
  CHECK(!strcmp(id_of(&one, "HD"), id_of(&two, "HD")) && !strcmp(id_of(&one, "FHD"), id_of(&two, "FHD")) &&
        !strcmp(id_of(&one, "X"), id_of(&two, "X")) && strcmp(id_of(&two, "HD"), id_of(&two, "4K")));
  uint64_t used[4] = { bits(id_of(&one, "HD")), bits(id_of(&one, "X")) };
  CHECK(iptv_keep_ids(&one, &two, used, 2, &kept, &nkept) == 0 && !nkept); /* nothing to remember */
  iptv_free(&one);
  iptv_free(&two);

  /* alone with its tvg-id, then not, then the other way round */
  char was[IPTV_ID_MAX];
  CHECK(parse(CH("la1", "HD") CH("x", "X"), &one) == 2);
  snprintf(was, sizeof was, "%s", id_of(&one, "HD"));
  used[0] = bits(was);
  CHECK(parse(CH("la1", "4K") CH("la1", "HD") CH("x", "X"), &two) == 3);
  CHECK(strcmp(id_of(&two, "HD"), was) && iptv_keep_ids(&one, &two, used, 1, &kept, &nkept) == 1 && nkept == 1);
  CHECK(!strcmp(id_of(&two, "HD"), was) && strcmp(id_of(&two, "4K"), was) && iptv_find(&two, was) == 1);
  /* it leaves: its id does not go to the one that is left, which is alone now */
  CHECK(parse(CH("la1", "4K") CH("x", "X"), &three) == 2);
  CHECK(!strcmp(id_of(&three, "4K"), was));
  iptv_keep_ids(&two, &three, used, 1, &kept, &nkept);
  CHECK(strcmp(id_of(&three, "4K"), was) && iptv_find(&three, was) < 0 &&
        iptv_find_other(&three, was, kept, nkept) < 0);
  CHECK(!strcmp(id_of(&three, "4K"), id_of(&two, "4K"))); /* (and that one keeps its own) */
  /* and comes back */
  iptv_free(&two);
  CHECK(parse(CH("la1", "FHD") CH("la1", "4K") CH("la1", "HD"), &two) == 3);
  iptv_keep_ids(&three, &two, used, 1, &kept, &nkept);
  CHECK(!strcmp(id_of(&two, "HD"), was) && nkept == 1);
  iptv_free(&one);
  iptv_free(&two);
  iptv_free(&three);
  free(kept);
  kept = NULL;
  nkept = 0;

  /* chosen among several, then left alone: the id stays, though the tvg-id's own would be another */
  CHECK(parse(CH("la1", "4K") CH("la1", "HD"), &one) == 2 && parse(CH("la1", "4K"), &two) == 1);
  snprintf(was, sizeof was, "%s", id_of(&one, "4K"));
  used[0] = bits(was);
  CHECK(strcmp(id_of(&two, "4K"), was) &&
        iptv_find_other(&two, was, NULL, 0) == 0); /* (found even if nobody kept it) */
  iptv_free(&two);
  CHECK(parse(CH("la1", "4K"), &two) == 1 && iptv_keep_ids(&one, &two, used, 1, &kept, &nkept) == 1);
  CHECK(!strcmp(id_of(&two, "4K"), was));
  iptv_free(&one);
  iptv_free(&two);
  free(kept);
  kept = NULL;
  nkept = 0;

  /* alone, and renamed: the same channel, as it always was */
  CHECK(parse(CH("la1", "HD"), &one) == 1 && parse(CH("la1", "Uno"), &two) == 1);
  used[0] = bits(one.ch[0].id);
  CHECK(!strcmp(one.ch[0].id, two.ch[0].id) && iptv_keep_ids(&one, &two, used, 1, &kept, &nkept) == 0);
  CHECK(!strcmp(one.ch[0].id, two.ch[0].id));
  iptv_free(&one);
  iptv_free(&two);

  /* choices made with an older version: the first of a tvg-id had the tvg-id's id, the next ones "#2", "#3" */
  const char *hd = "iptv:" LID ":" OLD_HD, *k4 = "iptv:" LID ":" OLD_4K;
  CHECK(parse(CH("la1", "HD") CH("la1", "FHD") CH("la1", "4K"), &one) == 3);
  CHECK(iptv_find(&one, hd) < 0 && iptv_find_other(&one, hd, NULL, 0) == 0 && iptv_find_other(&one, k4, NULL, 0) == 2);
  CHECK(iptv_find_other(&one, "iptv:" LID ":000000000001", NULL, 0) < 0 && iptv_find_other(&one, "x", NULL, 0) < 0 &&
        iptv_find_other(&one, "iptv:ffffffff:" OLD_HD, NULL, 0) < 0);
  used[0] = bits(hd);
  used[1] = bits(k4);
  CHECK(iptv_keep_ids(NULL, &one, used, 2, &kept, &nkept) == 2);
  CHECK(!strcmp(id_of(&one, "HD"), hd) && !strcmp(id_of(&one, "4K"), k4));
  CHECK(iptv_keep_ids(NULL, &one, used, 2, &kept, &nkept) == 0 && nkept == 2); /* (once) */
  /* the change that moved them */
  CHECK(parse(CH("la1", "8K") CH("la1", "4K") CH("la1", "HD") CH("la1", "FHD"), &two) == 4);
  CHECK(iptv_keep_ids(&one, &two, used, 2, &kept, &nkept) == 0);
  CHECK(!strcmp(id_of(&two, "HD"), hd) && !strcmp(id_of(&two, "4K"), k4));
  for (int i = 0; i < two.n; i++)
    for (int j = 0; j < i; j++)
      CHECK(strcmp(two.ch[i].id, two.ch[j].id));
  iptv_free(&one);
  iptv_free(&two);
  free(kept);
}
/* the User-Agent and Referer a channel's server wants, however the playlist says it, and only for that channel */
static void headers_other_ways(void) {
  static const char *const T[][2] = {
    { "#EXTINF:-1,A\nhttp://h/a.m3u8?|Referer=\"https://r.example/?a=1&b=2\"|User-Agent=\"Mozilla/5.0 (TV)\"|Origin=\"x\"\n",
      "User-Agent: Mozilla/5.0 (TV)\nReferer: https://r.example/?a=1&b=2\n" },
    { "#EXTINF:-1,B\nhttp://h/b|User-Agent=One%20two|Referer=http%3A%2F%2Fr%2F\n",
      "User-Agent: One two\nReferer: http://r/\n" },
    { "#EXTINF:-1,C\n#EXTHTTP:{\"User-Agent\" : \"T \\\"x\\\" 1\",\"Cookie\":\"a:b\",\"Referer\":\"https:\\/\\/r\\/\"}\nhttp://h/c\n",
      "User-Agent: T \"x\" 1\nReferer: https://r/\n" },
    { "#EXTINF:-1,D\n#EXTHTTP:{\"n\":1,\"Referer\":\nhttp://h/d\n", "" },
    { "#EXTINF:-1,U\n#EXTHTTP:{\"User-Agent\":\"TV \\u0028x\\u0029\",\"Referer\":\"http://r/\"}\nhttp://h/u\n",
      "Referer: http://r/\n" },
    { "#EXTINF:-1,E\n#EXTHTTP:{\"Referer\":\"http://no.end\nhttp://h/e|Referer=\"http://r\n", "Referer: \"http://r\n" },
  };
  for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
    IptvList l;
    CHECK(parse(T[i][0], &l) == 1);
    if (strcmp(iptv_headers(&l, 0), T[i][1])) {
      fprintf(stderr, "headers %d: %s", (int)i, iptv_headers(&l, 0));
      fails++;
    }
    iptv_free(&l);
  }
}
static void headers(void) {
  const char *t =
      "#EXTINF:-1,A\n#EXTVLCOPT:http-user-agent=My Player/1.0 (x; y)\n"
      "#EXTVLCOPT:http-referrer=\"https://site.example/a?b=c&d=e\"\n#EXTVLCOPT:network-caching=1000\n"
      "http://h/a.m3u8\n"
      "#EXTINF:-1,B\nhttp://h/b.ts\n"
      "#EXTINF:-1,C\nhttp://h/c.ts|User-Agent=Mozilla%2F5.0%20(TV)&Referer=http%3A%2F%2Fr%2F&verifypeer=false\n"
      "#KODIPROP:inputstream.adaptive.stream_headers=user-agent=K%0d%0aCookie: x&referer=http://r/\n"
      "#EXTINF:-1,D\nhttp://h/d.mpd\n"
      "#EXTINF:-1 http-user-agent=\"In line\" tvg-id=\"e\" group-title=\"G\",E\nhttp://h/e.ts\n"
      "#KODIPROP:inputstream.adaptive.license_type=clearkey\n#EXTVLCOPT:\n#KODIPROP\n"
      "#EXTINF:-1,F\nhttp://h/f.ts|\n"
      "#EXTINF:-1,G\n#EXTVLCOPT:http-user-agent=lost\nrtmp://h/g\n#EXTINF:-1,H\nhttp://h/h.ts\n";
  IptvList l;
  CHECK(parse(t, &l) == 7);
  CHECK(!strcmp(iptv_headers(&l, 0), "User-Agent: My Player/1.0 (x; y)\nReferer: https://site.example/a?b=c&d=e\n"));
  CHECK(!*iptv_headers(&l, 1));
  CHECK(!strcmp(iptv_headers(&l, 2), "User-Agent: Mozilla/5.0 (TV)\nReferer: http://r/\n") &&
        !strcmp(iptv_url(&l, 2), "http://h/c.ts"));
  CHECK(!strcmp(iptv_headers(&l, 3), "User-Agent: KCookie: x\nReferer: http://r/\n")); /* (never a line of its own) */
  CHECK(!strcmp(iptv_headers(&l, 4), "User-Agent: In line\n") && !strcmp(iptv_group(&l, 4), "G"));
  CHECK(!*iptv_headers(&l, 5) && !*iptv_headers(&l, 6));
  iptv_free(&l);
  /* one too long is left out, not cut; the same text is kept once */
  char big[1200], x[401];
  memset(x, 'x', 400);
  x[400] = 0;
  snprintf(big, sizeof big, "#EXTINF:-1,A\nhttp://h/a|User-Agent=%s&Referer=r\n#EXTINF:-1,B\nhttp://h/b|Referer=r\n",
           x);
  CHECK(parse(big, &l) == 2 && !strcmp(iptv_headers(&l, 0), "Referer: r\n") && l.ch[0].hdrs == l.ch[1].hdrs);
  iptv_free(&l);
}

static int xt(const char *s, const char *u, const char *p, char *out, size_t cap) {
  return iptv_xtream_url(s, u, p, out, cap);
}
static void xtream(void) {
  char o[400];
  CHECK(xt("host.example:8080", "user", "pass", o, sizeof o) &&
        !strcmp(o, "http://host.example:8080/get.php?username=user&password=pass&type=m3u_plus&output=ts"));
  CHECK(xt("http://host.example:8080", "u", "p", o, sizeof o) && !strncmp(o, "http://host.example:8080/get.php?", 33));
  CHECK(xt("https://host.example/", "u", "p", o, sizeof o) && !strncmp(o, "https://host.example/get.php?", 29));
  CHECK(xt("  HTTP://Host.Example:80/c/  ", "u", "p", o, sizeof o) &&
        !strncmp(o, "http://Host.Example:80/get.php?", 31));
  CHECK(xt("1.2.3.4", "u", "p", o, sizeof o) && !strncmp(o, "http://1.2.3.4/get.php?", 23));
  /* characters that would break the query are encoded */
  CHECK(xt("h.example", "a b&c", "p@ss/w=rd#1%", o, sizeof o) &&
        strstr(o, "username=a%20b%26c&password=p%40ss%2Fw%3Drd%231%25&type="));
  CHECK(xt("h.example", "ü", "p", o, sizeof o) && strstr(o, "username=%C3%BC&"));
  /* nothing usable */
  CHECK(!xt("", "u", "p", o, sizeof o) && !xt("h.example", "", "p", o, sizeof o) &&
        !xt("h.example", "u", "", o, sizeof o));
  CHECK(!xt("   ", "u", "p", o, sizeof o) && !xt("h.example", "  ", "p", o, sizeof o));
  CHECK(!xt("ftp://h.example", "u", "p", o, sizeof o) && !xt("h.example:abc", "u", "p", o, sizeof o));
  CHECK(!xt("h.example:", "u", "p", o, sizeof o) && !xt("my host", "u", "p", o, sizeof o));
  CHECK(!xt("h.example:123456", "u", "p", o, sizeof o));
  CHECK(xt("h.example/some path", "u", "p", o, sizeof o) &&
        !strncmp(o, "http://h.example/get.php?", 25)); /* (a path goes) */
  CHECK(!xt(NULL, "u", "p", o, sizeof o) && !xt("h", NULL, "p", o, sizeof o) && !xt("h", "u", NULL, o, sizeof o));
  /* too small an output: nothing half written is a success */
  CHECK(!xt("host.example:8080", "user", "pass", o, 20) && !xt("host.example", "user", "pass", o, 0));
  char ex[120];
  size_t need = strlen("http://host.example/get.php?username=user&password=pass&type=m3u_plus&output=ts") + 1;
  CHECK(xt("host.example", "user", "pass", ex, need) && !xt("host.example", "user", "pass", ex, need - 1));
  /* a built address is a good playlist address and reads back as its host only */
  CHECK(xt("host.example:8080", "user", "pass", o, sizeof o) && iptv_url_ok(o));
  char lb[64];
  iptv_url_label(o, lb, sizeof lb);
  CHECK(!strcmp(lb, "host.example"));
  /* an address with credentials in it never gives them as its label */
  iptv_url_label("http://me:secret@pl.example:99/list.m3u?token=abc", lb, sizeof lb);
  CHECK(!strcmp(lb, "pl.example"));
  iptv_url_label("https://[::1]:8080/x", lb, sizeof lb);
  CHECK(!strcmp(lb, "[::1]"));
  iptv_url_label("not a url", lb, sizeof lb);
  CHECK(!lb[0]);
  iptv_url_label("http://averyveryverylonghostnamethatdoesnotfit.example/x", lb, 10);
  CHECK(strlen(lb) == 9);
}

static void url_check(void) {
  CHECK(iptv_url_ok("http://h.example/list.m3u") &&
        iptv_url_ok("https://h.example:8443/get.php?username=a&password=b"));
  CHECK(iptv_url_ok("HTTPS://1.2.3.4/x"));
  CHECK(!iptv_url_ok("ftp://h.example/x") && !iptv_url_ok("h.example/x") && !iptv_url_ok("http://") &&
        !iptv_url_ok("http:///x"));
  CHECK(!iptv_url_ok("http://h.example/a b") && !iptv_url_ok("http://h.example/a\nb") && !iptv_url_ok(NULL) &&
        !iptv_url_ok(""));
  CHECK(!iptv_url_ok("file:///etc/passwd") && !iptv_url_ok("javascript:alert(1)") &&
        !iptv_url_ok("http://h:99999999/x"));
  char *long_url = malloc(IPTV_URL_MAX + 50);
  strcpy(long_url, "http://h.example/");
  memset(long_url + strlen(long_url), 'a', IPTV_URL_MAX);
  long_url[17 + IPTV_URL_MAX] = 0;
  CHECK(!iptv_url_ok(long_url));
  free(long_url);
}

/* broken pieces of a playlist stuck together: nothing may crash or read past a text (the sanitizer build is the judge)
 */
static void garbage(void) {
  static const char *const bit[] = {
    "#EXTM3U",  "#EXTINF:", "-1",           " ",    ",",       "=",        "\"",  "'",      "tvg-id", "group-title",
    "tvg-logo", "\n",       "\r\n",         "\r",   "http://", "https://", "a.b", "/x",     "|",      "#EXTGRP:",
    "\xc3",     "\xe2\x82", "\xef\xbb\xbf", "name", ":80",     "?q=1",     "\t",  "rtmp://"
  };
  unsigned x = 12345;
  for (int round = 0; round < 3000; round++) {
    char t[600];
    size_t o = 0;
    int parts = 1 + (int)(x % 40);
    for (int i = 0; i < parts; i++) {
      x = x * 1103515245u + 12345u;
      const char *b = bit[(x >> 8) % (sizeof bit / sizeof bit[0])];
      size_t bl = strlen(b);
      if (o + bl >= sizeof t)
        break;
      memcpy(t + o, b, bl);
      o += bl;
    }
    IptvList l;
    int n = iptv_parse(t, o, LID, &l);
    for (int i = 0; i < n; i++)
      CHECK(strlen(iptv_name(&l, i)) < 256 && (iptv_url(&l, i)[0] | 32) == 'h');
    iptv_free(&l);
    char out[200];
    iptv_url_label(t, out, sizeof out);
    (void)iptv_url_ok(t);
    (void)iptv_xtream_url(t, t, t, out, sizeof out);
  }
}

int main(void) {
  basics();
  line_ends_and_bom();
  attribute_forms();
  odd_lines();
  not_a_playlist();
  caps();
  ids();
  shared_ids();
  headers();
  headers_other_ways();
  xtream();
  url_check();
  garbage();
  if (fails) {
    fprintf(stderr, "%d check(s) failed\n", fails);
    return 1;
  }
  printf("iptv: all checks passed\n");
  return 0;
}
