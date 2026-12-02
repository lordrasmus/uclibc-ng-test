/* The stack pthread_getattr_np reports is the stack a thread has, in
   either direction of growth.
   Licensed under the LGPL v2.1, see the file COPYING.LIB in this tarball.

   1. A thread can write the far end of the range reported for it: the
      lowest byte where the stack grows down, the highest where it grows
      up.  Where it grows up the guard lies below the descriptor at the
      top of the block, and a range reaching into it faults.
   2. The same on a stack from the cache that had a larger guard before:
      the surplus guard must be accessible again.
   3. A stack given with pthread_attr_setstackaddr alone holds the
      thread, and nothing is written outside it.
   4. The range for the initial thread holds its frame and does not run
      past the end of the address space.  */

#ifndef _GNU_SOURCE
# define _GNU_SOURCE
#endif
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if defined __hppa__ || defined __metag__
# define GROWS_UP 1
#else
# define GROWS_UP 0
#endif

#define CANARY 0xa5

static int bad;

static void *touch_far_end (void *arg)
{
  pthread_attr_t at;
  void *addr;
  size_t size;
  char here;

  (void) arg;
  if (pthread_getattr_np (pthread_self (), &at) != 0
      || pthread_attr_getstack (&at, &addr, &size) != 0)
    {
      puts ("pthread_getattr_np failed");
      bad = 1;
      return NULL;
    }
  pthread_attr_destroy (&at);

  if (&here < (char *) addr || &here >= (char *) addr + size)
    {
      printf ("frame %p outside the reported stack %p + %zu\n",
	      (void *) &here, addr, size);
      bad = 1;
      return NULL;
    }

  /* Faults if the range reaches into a guard.  Not on ia64, where the
     block starts with the register stack and the guard is in the
     middle.  */
#ifndef __ia64__
  if (GROWS_UP)
    *(volatile char *) ((char *) addr + size - 1) = 1;
  else
    *(volatile char *) addr = 1;
#endif
  return NULL;
}

static void run (pthread_attr_t *a, const char *what)
{
  pthread_t t;
  int ret = pthread_create (&t, a, touch_far_end, NULL);

  if (ret != 0)
    {
      printf ("pthread_create (%s): %s\n", what, strerror (ret));
      bad = 1;
      return;
    }
  pthread_join (t, NULL);
}

static void *inside (void *arg)
{
  char here;
  char **range = arg;

  if (&here < range[0] || &here >= range[1])
    {
      printf ("thread frame %p outside the given stack %p..%p\n",
	      (void *) &here, (void *) range[0], (void *) range[1]);
      bad = 1;
    }
  return NULL;
}

static int do_test (void)
{
  size_t ps = sysconf (_SC_PAGESIZE);
  size_t dflt, i;
  pthread_attr_t a;

  pthread_attr_init (&a);
  pthread_attr_getstacksize (&a, &dflt);
  pthread_attr_destroy (&a);

  /* 2 first, while the cache is empty: a cached default stack would
     be taken instead, its size matching exactly.  A small stack with a
     guard as large as the default stack; its block is large enough to
     be taken from the cache for the default thread that follows.  */
  pthread_attr_init (&a);
  pthread_attr_setstacksize (&a, 4 * PTHREAD_STACK_MIN);
  pthread_attr_setguardsize (&a, dflt);
  run (&a, "large guard");
  pthread_attr_destroy (&a);
  run (NULL, "default after a large guard");

  /* 1. An explicit size with a guard page (the default ran above).  */
  pthread_attr_init (&a);
  pthread_attr_setstacksize (&a, 4 * PTHREAD_STACK_MIN);
  pthread_attr_setguardsize (&a, ps);
  run (&a, "small stack");
  pthread_attr_destroy (&a);

  /* 3. pthread_attr_setstackaddr without a size: the default size, at
     the bottom of the buffer where the stack grows up and at the top
     where it grows down.  A page of canary on either side.  */
  {
    unsigned char *base;
    char *buf, *range[2];
    void *stackaddr;
    pthread_t t;
    int ret;

    if (posix_memalign ((void **) &base, ps, dflt + 2 * ps) != 0)
      {
	puts ("no memory for the user stack");
	return 1;
      }
    memset (base, CANARY, dflt + 2 * ps);
    buf = (char *) base + ps;
    range[0] = buf;
    range[1] = buf + dflt;
    stackaddr = GROWS_UP ? buf : buf + dflt;

    pthread_attr_init (&a);
    pthread_attr_setstackaddr (&a, stackaddr);
    ret = pthread_create (&t, &a, inside, range);
    pthread_attr_destroy (&a);
    if (ret != 0)
      {
	printf ("pthread_create (setstackaddr): %s\n", strerror (ret));
	bad = 1;
      }
    else
      {
	pthread_join (t, NULL);
	for (i = 0; i < ps; i++)
	  if (base[i] != CANARY || base[ps + dflt + i] != CANARY)
	    {
	      printf ("written outside the given stack at %s + %zu\n",
		      base[i] != CANARY ? "start - page" : "end", i);
	      bad = 1;
	      break;
	    }
      }
    free (base);
  }

  /* 4. The initial thread.  */
  {
    void *addr;
    size_t size;
    char here;

    if (pthread_getattr_np (pthread_self (), &a) != 0)
      puts ("pthread_getattr_np for the initial thread failed, not checked");
    else
      {
	pthread_attr_getstack (&a, &addr, &size);
	pthread_attr_destroy (&a);
	if ((uintptr_t) addr + size < (uintptr_t) addr
	    || (uintptr_t) addr + size == 0)
	  {
	    printf ("initial stack %p + %zu runs past the address space\n",
		    addr, size);
	    bad = 1;
	  }
	else if (&here < (char *) addr || &here >= (char *) addr + size)
	  {
	    printf ("initial frame %p outside %p + %zu\n",
		    (void *) &here, addr, size);
	    bad = 1;
	  }
      }
  }

  return bad;
}

#define TEST_FUNCTION do_test ()
#include "../test-skeleton.c"
