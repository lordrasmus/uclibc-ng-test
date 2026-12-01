/* Measurement tool, not a regression test: a thread on a stack from the
   cache, whose DTV was sized for the modules of an earlier day.

   A first thread leaves its stack, and with it a DTV for the module IDs
   in use then, in the stack cache.  Then 32 modules with TLS are loaded,
   more than the DTV's spare slots.  The next thread gets the cached
   stack, and setting up its TLS has to grow the DTV first; writing the
   new module IDs into the old one runs past its end, into the heap.
   The thread then reaches all 32 modules and churns the heap, which
   rarely survives such a write.  */

#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#define NMODS 32
#define ROUNDS 200
#define RACE_INIT 0x5a5a1234

static int (*get[NMODS]) (void);
static int bad;

static void *
nothing (void *arg)
{
  return arg;
}

static void *
reader (void *arg)
{
  void *p[64];
  int i, j;

  (void) arg;
  for (i = 0; i < NMODS; ++i)
    if (get[i] () != RACE_INIT)
      ++bad;
  for (j = 0; j < 100; ++j)
    {
      for (i = 0; i < 64; ++i)
	p[i] = malloc (16 + 8 * i);
      for (i = 0; i < 64; ++i)
	free (p[i]);
    }
  return NULL;
}

int
main (void)
{
  void *m[NMODS];
  pthread_t t;
  int round, i;

  for (round = 0; round < ROUNDS; ++round)
    {
      /* Park a stack, with a DTV for what is loaded now, in the cache.  */
      if (pthread_create (&t, NULL, nothing, NULL) != 0
	  || pthread_join (t, NULL) != 0)
	{
	  puts ("first thread failed");
	  return 1;
	}

      for (i = 0; i < NMODS; ++i)
	{
	  char name[40];

	  snprintf (name, sizeof name, "tst-tlsmod-race-m%d.so", i);
	  m[i] = dlopen (name, RTLD_NOW);
	  if (m[i] == NULL)
	    {
	      printf ("dlopen %s: %s\n", name, dlerror ());
	      return 1;
	    }
	  get[i] = (int (*) (void)) dlsym (m[i], "m_get");
	  if (get[i] == NULL)
	    {
	      printf ("dlsym in %s failed\n", name);
	      return 1;
	    }
	}

      if (pthread_create (&t, NULL, reader, NULL) != 0
	  || pthread_join (t, NULL) != 0)
	{
	  puts ("second thread failed");
	  return 1;
	}

      for (i = NMODS - 1; i >= 0; --i)
	dlclose (m[i]);
    }

  printf ("tst-tls-dtv-cache: %d rounds, %d wrong values\n", round, bad);
  return bad != 0;
}
