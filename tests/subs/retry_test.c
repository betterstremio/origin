#include "core/subretry.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
  double at = 0;
  assert(sub_retry_schedule(&at, 10, 0));
  assert(!sub_retry_due(&at, 10.4));
  assert(sub_retry_due(&at, 10.5));
  assert(!sub_retry_due(&at, 11) && !sub_retry_schedule(&at, 11, 503));
  at = 0;
  assert(!sub_retry_schedule(&at, 12, 404));
  assert(!sub_retry_schedule(&at, 12, 429));
  assert(!sub_retry_schedule(&at, 12, 200));
  assert(sub_retry_schedule(&at, 12, 503));
  assert(!sub_retry_due(&at, 13));
  at = 0; /* track changed */
  assert(!sub_retry_due(&at, 14));
  assert(sub_retry_schedule(&at, 15, 408));
  assert(sub_retry_due(&at, 16));
  puts("external subtitle retry passed");
}
