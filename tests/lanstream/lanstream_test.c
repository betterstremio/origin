#include "core/lanstream.h"
#include "core/typed.h"
#include <assert.h>

#define HASH "0123456789abcdef0123456789abcdef01234567"
int main(void) {
  char out[256];
  assert(lan_stream("192.168.1.3", "p2p://" HASH "/?tr=udp%3A%2F%2Fa.invalid", out, sizeof out));
  assert(!strcmp(out, "http://192.168.1.3:11470/" HASH "/-1?tr=dht%3A" HASH
                      "&tr=tracker%3Audp%3A%2F%2Fa.invalid"));
  assert(lan_stream("10.0.0.1:8080", "p2p://" HASH "/0?unused=1", out, sizeof out));
  assert(!strcmp(out, "http://10.0.0.1:8080/" HASH "/0"));
  assert(lan_stream("10.0.0.1", "p2p://" HASH "/0?tr=a&tr=b", out, sizeof out));
  assert(strstr(out, "&tr=tracker%3Aa&tr=tracker%3Ab"));
  assert(!lan_stream("10.0.0.1", "p2p://" HASH "/0?tr=a&tr=b", out, strlen(out)));
  assert(lan_endpoint("http://192.168.1.3:11470/", out, sizeof out) && !strcmp(out, "192.168.1.3:11470"));
  assert(lan_endpoint("HTTP://192.168.1.3/", out, sizeof out) && !strcmp(out, "192.168.1.3:11470"));
  assert(!lan_endpoint("192.168.1.3//", out, sizeof out) && !lan_endpoint("/", out, sizeof out));
  assert(!lan_endpoint("192.168.1.3/x", out, sizeof out));
  /* what was typed, made ready */
  char t[64] = " \xe2\x80\x8e a@test\xc2\xa0\r\n";
  typed_tidy(t);
  assert(!strcmp(t, "a@test"));
  strcpy(t, "\xe2\x80\x8f \n");
  typed_tidy(t);
  assert(!t[0]);
  strcpy(t, "\xd9\x81 \xd9\x8a");
  typed_tidy(t);
  assert(!strcmp(t, "\xd9\x81 \xd9\x8a"));
  strcpy(t, "\xd9\xa1\xd9\xa9 \xdb\xb0\xdb\xb4 \xef\xbc\x97 5\xd9\x81");
  typed_digits(t);
  assert(!strcmp(t, "19 04 7 5\xd9\x81"));
  assert(!lan_endpoint("8.8.8.8", out, sizeof out));
  assert(!lan_endpoint("10.0.0.1:65536", out, sizeof out));
  assert(!lan_endpoint("10.0.0.1@other", out, sizeof out));
  assert(!lan_stream("10.0.0.1", "p2p://" HASH "/../x", out, sizeof out));
  assert(!lan_stream("10.0.0.1", "p2p://" HASH "/1", out, 8));
}
