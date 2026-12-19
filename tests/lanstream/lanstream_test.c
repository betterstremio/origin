#include "core/lanstream.h"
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
  assert(!lan_endpoint("8.8.8.8", out, sizeof out));
  assert(!lan_endpoint("10.0.0.1:65536", out, sizeof out));
  assert(!lan_endpoint("10.0.0.1@other", out, sizeof out));
  assert(!lan_stream("10.0.0.1", "p2p://" HASH "/../x", out, sizeof out));
  assert(!lan_stream("10.0.0.1", "p2p://" HASH "/1", out, 8));
}
