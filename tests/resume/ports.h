/* read before every file of the test: the app's fixed ports become a run's own (another copy of the app may have the
   real ones). TEST_PORTS: run.sh */
#include "core/cast.h"
#include "core/httpd.h"
#undef HTTPD_PORT
#undef CAST_UDP_PORT
#undef CAST_WS_PORT
#define HTTPD_PORT (TEST_PORTS)
#define CAST_UDP_PORT (TEST_PORTS + HTTPD_PORTS)
#define CAST_WS_PORT (TEST_PORTS + HTTPD_PORTS + 1)
