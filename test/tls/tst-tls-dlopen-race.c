/* Measurement tool, not a regression test: first TLS accesses of other
   threads while dlopen moves the modules into the static TLS block.

   Each round loads 32 modules tst-tlsmod-race-m<i>.so and then
   tst-tlsmod-race-n.so, which reaches the TLS variable of each with
   initial-exec, so that dlopen puts them into the static block one
   after the other.  Meanwhile reader threads, which have not touched the
   fresh modules yet, read each variable through global-dynamic code and
   leave a mark in it.  The time at which they start is steered towards
   the point where dlopen decides: a refused dlopen means they came too
   early, a successful one that they came too late.

   What a correct library has to show:
   - the first read sees the initial value (else: read before dlopen
     initialized the block, case 2),
   - the mark is still there after dlopen (else: dlopen's initialization
     overwrote a write, case 2),
   - if dlopen succeeded, global-dynamic and initial-exec lead to the
     same address in every thread (else: case 1; on TCB-at-TP targets
     case 1 usually crashes instead, as the initial image lands right
     above the thread pointer),
   - a round without readers always loads (else the static block leaks,
     and refusals do not mean what they seem to).

   Many idle threads make dlopen's initialization of the static block take
   longer, which widens the window for case 2.  */

#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include "tst-tls-atomic.h"
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define NMODS 32
#define RACE_INIT 0x5a5a1234
#define RACE_POISON (~RACE_INIT)
#define MAX_SECONDS 45
#define CONTROL_EVERY 50

static int nreaders = 6;
static int nidle = 100;
#ifdef RACE_BY_INDEX
static int by_index = 1;
#else
static int by_index;
#endif

/* Set by main before it publishes a round through GO.  */
static int (*take[NMODS]) (void);
static int (*get[NMODS]) (void);
static int *(*maddr[NMODS]) (void);
static long long delay_ns;
static long long jitter_ns;
static int control;

/* Set by main before it publishes the end of dlopen through DONE.  */
static int *(*naddr) (int);
static int n_ok;

static int go, done, finished, stop;
/* The one read-modify-write: under a lock, as sparc v8 and arc700 have
   no atomic add and the test does not link libatomic.  */
static pthread_mutex_t finished_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int cur_round;

struct reader
{
  pthread_t th;
  unsigned int seed;
  int first[NMODS];
  long bad_first, lost_write, bad_addr, odd;
};

static long long
now_ns (void)
{
  struct timespec ts;

  clock_gettime (CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void
say (const char *buf, int len)
{
  int fd;

  if (write (1, buf, len) < 0)
    ;
  fd = open ("/dev/console", O_WRONLY);
  if (fd >= 0)
    {
      if (write (fd, buf, len) < 0)
	;
      close (fd);
    }
}

static void
on_segv (int sig)
{
  char buf[80];
  int len = snprintf (buf, sizeof buf,
		      "tst-tls-dlopen-race: signal %d in round %d\n",
		      sig, cur_round);

  say (buf, len);
  signal (sig, SIG_DFL);
  raise (sig);
}

static void *
idle (void *arg)
{
  (void) arg;
  for (;;)
    pause ();
  return NULL;
}

static void *
reader (void *arg)
{
  struct reader *r = arg;
  int round = 0, i;

  for (;;)
    {
      long long until;

      ++round;
      /* Yield while waiting: there are more readers than CPUs, and the
	 main thread has to load the modules meanwhile.  */
      while (__atomic_load_n (&go, __ATOMIC_ACQUIRE) != round)
	{
	  if (__atomic_load_n (&stop, __ATOMIC_ACQUIRE))
	    return NULL;
	  sched_yield ();
	}

      if (!control)
	{
	  until = now_ns () + delay_ns
		  + (long long) (rand_r (&r->seed) % 2001 - 1000)
		    * jitter_ns / 1000;
	  while (now_ns () < until)
	    ;
	  for (i = 0; i < NMODS; ++i)
	    r->first[i] = take[i] ();
	}

      while (__atomic_load_n (&done, __ATOMIC_ACQUIRE) != round)
	sched_yield ();

      if (!control)
	for (i = 0; i < NMODS; ++i)
	  {
	    int v = get[i] ();

	    if (r->first[i] != RACE_INIT)
	      ++r->bad_first;
	    if (v == RACE_INIT)
	      ++r->lost_write;
	    else if (v != RACE_POISON)
	      ++r->odd;
	    if (n_ok && maddr[i] () != naddr (i))
	      ++r->bad_addr;
	  }

      pthread_mutex_lock (&finished_lock);
      __atomic_store_n (&finished, finished + 1, __ATOMIC_RELEASE);
      pthread_mutex_unlock (&finished_lock);
    }
}

int
main (int argc, char **argv)
{
  struct reader *rd;
  pthread_attr_t attr;
  void *m[NMODS], *n;
  long long start, window_ns = 100000;
  long rounds = 0, controls = 0, loaded = 0, refused = 0, control_refused = 0;
  long main_bad = 0, bad_first = 0, lost_write = 0, bad_addr = 0, odd = 0;
  long stale = 0;
  char buf[400];
  int i, len;

  (void) argc;

  /* The 32 modules with their 1 KiB blocks need more static TLS than the
     default reserve.  */
  if (getenv ("LD_STATIC_TLS_EXTRA") == NULL)
    {
      setenv ("LD_STATIC_TLS_EXTRA", "131072", 1);
      execv ("/proc/self/exe", argv);
      execv (argv[0], argv);
      puts ("re-exec failed");
      return 1;
    }
  if (getenv ("RACE_READERS"))
    nreaders = atoi (getenv ("RACE_READERS"));
  if (getenv ("RACE_IDLE"))
    nidle = atoi (getenv ("RACE_IDLE"));
  if (getenv ("RACE_CLOSE_BY_INDEX"))
    by_index = atoi (getenv ("RACE_CLOSE_BY_INDEX"));

  signal (SIGSEGV, on_segv);
  signal (SIGBUS, on_segv);
  alarm (MAX_SECONDS + 120);

  pthread_attr_init (&attr);
  /* Room for the enlarged static TLS block as well.  */
  pthread_attr_setstacksize (&attr, 512 * 1024);
  for (i = 0; i < nidle; ++i)
    {
      pthread_t t;

      if (pthread_create (&t, &attr, idle, NULL) != 0)
	{
	  printf ("idle thread %d failed\n", i);
	  return 1;
	}
    }

  rd = calloc (nreaders, sizeof *rd);
  for (i = 0; i < nreaders; ++i)
    {
      rd[i].seed = (unsigned int) now_ns () + i;
      if (pthread_create (&rd[i].th, &attr, reader, &rd[i]) != 0)
	{
	  puts ("reader thread failed");
	  return 1;
	}
    }

  start = now_ns ();
  while ((now_ns () - start) / 1000000000LL < MAX_SECONDS)
    {
      long long t0, t1;
      int round = rounds + 1;

      cur_round = round;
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
	  take[i] = (int (*) (void)) dlsym (m[i], "m_take");
	  get[i] = (int (*) (void)) dlsym (m[i], "m_get");
	  maddr[i] = (int *(*) (void)) dlsym (m[i], "m_addr");
	  if (take[i] == NULL || get[i] == NULL || maddr[i] == NULL)
	    {
	      printf ("dlsym in %s failed\n", name);
	      return 1;
	    }
	}

      /* The first round is one without readers too: it measures how
	 long dlopen takes, which the readers' start time is scaled by.  */
      control = round % CONTROL_EVERY == 1;
      jitter_ns = window_ns / 8;
      n_ok = 0;
      naddr = NULL;
      __atomic_store_n (&finished, 0, __ATOMIC_RELAXED);
      __atomic_store_n (&go, round, __ATOMIC_RELEASE);

      t0 = now_ns ();
      n = dlopen ("tst-tlsmod-race-n.so", RTLD_NOW);
      t1 = now_ns ();

      if (n != NULL)
	{
	  naddr = (int *(*) (int)) dlsym (n, "n_addr");
	  if (naddr == NULL)
	    {
	      puts ("dlsym n_addr failed");
	      return 1;
	    }
	  n_ok = 1;
	}
      __atomic_store_n (&done, round, __ATOMIC_RELEASE);

      while (__atomic_load_n (&finished, __ATOMIC_ACQUIRE) != nreaders)
	sched_yield ();

      if (n != NULL)
	for (i = 0; i < NMODS; ++i)
	  if (maddr[i] () != naddr (i) || *naddr (i) != RACE_INIT)
	    {
	      if (main_bad < 5)
		printf ("round %d module %d: initial-exec %p, "
			"global-dynamic %p\n", round, i,
			(void *) naddr (i), (void *) maddr[i] ());
	      ++main_bad;
	    }

      ++rounds;
      if (control)
	{
	  ++controls;
	  if (n == NULL)
	    {
	      if (control_refused == 0)
		printf ("round %d: control dlopen refused: %s\n", round,
			dlerror ());
	      ++control_refused;
	    }
	  else
	    window_ns = t1 - t0;
	}
      else if (n != NULL)
	{
	  ++loaded;
	  /* Came too late: start earlier.  */
	  delay_ns -= window_ns / 32;
	  if (delay_ns < 0)
	    delay_ns = 0;
	}
      else
	{
	  ++refused;
	  delay_ns += window_ns / 32;
	  if (delay_ns > 2 * window_ns)
	    delay_ns = 2 * window_ns;
	}

      if (n != NULL && dlclose (n) != 0)
	{
	  printf ("dlclose n: %s\n", dlerror ());
	  return 1;
	}
      /* dlclose gives static TLS back only when the block is the last
	 one in use, so close the modules in the reverse order of their
	 offsets, which is the order of n's relocations, not of i.  The
	 offset grows with the distance from the thread pointer.  */
      {
	long dist[NMODS];
	int order[NMODS], j, k;

	for (i = 0; i < NMODS; ++i)
	  {
	    dist[i] = (char *) maddr[i] () - (char *) pthread_self ();
	    if (dist[i] < 0)
	      dist[i] = -dist[i];
	    order[i] = i;
	  }
	for (j = 1; j < NMODS; ++j)
	  for (k = j; k > 0 && dist[order[k]] > dist[order[k - 1]]; --k)
	    {
	      int t = order[k];

	      order[k] = order[k - 1];
	      order[k - 1] = t;
	    }
	/* RACE_CLOSE_BY_INDEX=1 closes them in the order of i instead,
	   which only gives the space back if dlclose can do it in any
	   order.  */
	if (by_index)
	  for (j = 0; j < NMODS; ++j)
	    order[j] = j;
	for (j = 0; j < NMODS; ++j)
	  if (dlclose (m[order[j]]) != 0)
	    {
	      printf ("dlclose m%d: %s\n", order[j], dlerror ());
	      return 1;
	    }
      }

      /* Every module must be gone now, or the next round gets the old
	 one back, with its TLS already decided.  */
      for (i = 0; i < NMODS; ++i)
	{
	  char name[40];
	  void *h;

	  snprintf (name, sizeof name, "tst-tlsmod-race-m%d.so", i);
	  h = dlopen (name, RTLD_NOW | RTLD_NOLOAD);
	  if (h != NULL)
	    {
	      if (stale == 0)
		printf ("round %d (%s): %s still loaded after dlclose\n",
			round, n != NULL ? "loaded" : "refused", name);
	      ++stale;
	      dlclose (h);
	    }
	}
    }

  __atomic_store_n (&stop, 1, __ATOMIC_RELEASE);
  for (i = 0; i < nreaders; ++i)
    {
      pthread_join (rd[i].th, NULL);
      bad_first += rd[i].bad_first;
      lost_write += rd[i].lost_write;
      bad_addr += rd[i].bad_addr;
      odd += rd[i].odd;
    }

  len = snprintf (buf, sizeof buf,
		  "tst-tls-dlopen-race: %ld rounds (%d readers, %d idle%s), "
		  "dlopen %lld us, delay %lld us: %ld loaded, %ld refused, "
		  "%ld/%ld control refused | first read wrong %ld, "
		  "write lost %ld, address reader %ld, address main %ld, "
		  "other %ld, still loaded %ld\n",
		  rounds, nreaders, nidle, by_index ? ", close by index" : "",
		  window_ns / 1000, delay_ns / 1000,
		  loaded, refused, control_refused, controls, bad_first,
		  lost_write, bad_addr, main_bad, odd, stale);
  say (buf, len);
  return (control_refused || bad_first || lost_write || bad_addr
	  || main_bad || odd);
}
