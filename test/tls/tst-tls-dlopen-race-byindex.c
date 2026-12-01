/* tst-tls-dlopen-race, closing the modules in the order they were
   opened rather than of their static TLS offsets.  */
#define RACE_BY_INDEX 1
#include "tst-tls-dlopen-race.c"
