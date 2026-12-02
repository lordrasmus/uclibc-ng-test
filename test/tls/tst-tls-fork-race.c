/* Measurement tool, not a regression test: fork while another thread
   loads and unloads modules.

   A thread keeps calling dlopen and dlclose, so that it often holds the
   loader's locks.  The main thread forks; the child has only the forking
   thread, and if it inherited a lock held by the other one, its own
   dlopen or pthread_create waits forever.  A child that does not finish
   within a few seconds counts as hung and is killed.  */

#include <dlfcn.h>
#include <pthread.h>
#include "tst-tls-atomic.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define FORKS 300
#define CHILD_SECONDS 20

/* Where a child got to, in memory it shares with the parent.  */
static volatile int *stage;

static int stop;

static void *
loader (void *arg)
{
  (void) arg;
  while (!__atomic_load_n (&stop, __ATOMIC_ACQUIRE))
    {
      void *h = dlopen ("tst-tlsmod-race-m0.so", RTLD_NOW);

      if (h != NULL)
	dlclose (h);
    }
  return NULL;
}

static void *
nothing (void *arg)
{
  return arg;
}

static void
child (void)
{
  void *h;
  pthread_t t;

  /* Stage 1 is malloc alone, which fork does not reset; stage 5 is
     dlopen.  */
  *stage = 1;
  free (malloc (64));
  *stage = 5;
  h = dlopen ("tst-tlsmod-race-m1.so", RTLD_NOW);
  if (h == NULL)
    _exit (2);
  *stage = 2;
  if (pthread_create (&t, NULL, nothing, NULL) != 0)
    _exit (3);
  *stage = 3;
  if (pthread_join (t, NULL) != 0)
    _exit (4);
  *stage = 4;
  dlclose (h);
  _exit (0);
}

int
main (void)
{
  pthread_t t;
  int i, hung = 0, failed = 0;

  stage = mmap (NULL, sizeof *stage, PROT_READ | PROT_WRITE,
		MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (stage == MAP_FAILED)
    {
      puts ("mmap failed");
      return 1;
    }

  if (pthread_create (&t, NULL, loader, NULL) != 0)
    {
      puts ("loader thread failed");
      return 1;
    }

  for (i = 0; i < FORKS; ++i)
    {
      struct timespec d = { 0, 1000000 };
      pid_t pid, r;
      int status = 0, waited;

      nanosleep (&d, NULL);
      *stage = 0;
      pid = fork ();
      if (pid < 0)
	{
	  puts ("fork failed");
	  return 1;
	}
      if (pid == 0)
	child ();

      for (waited = 0; waited < CHILD_SECONDS * 100; ++waited)
	{
	  struct timespec w = { 0, 10000000 };

	  r = waitpid (pid, &status, WNOHANG);
	  if (r == pid)
	    break;
	  nanosleep (&w, NULL);
	}
      if (r != pid)
	{
	  printf ("fork %d: child hung at stage %d\n", i, *stage);
	  ++hung;
	  kill (pid, SIGKILL);
	  waitpid (pid, &status, 0);
	}
      else if (!WIFEXITED (status) || WEXITSTATUS (status) != 0)
	{
	  printf ("fork %d: child status %#x at stage %d\n", i, status,
		  *stage);
	  ++failed;
	}
    }

  __atomic_store_n (&stop, 1, __ATOMIC_RELEASE);
  pthread_join (t, NULL);

  printf ("tst-tls-fork-race: %d forks, %d children hung, %d failed\n",
	  FORKS, hung, failed);
  return hung != 0 || failed != 0;
}
