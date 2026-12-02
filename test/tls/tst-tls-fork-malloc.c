/* fork with a malloc of the program that locks itself in an atfork
   prepare handler, as jemalloc and tcmalloc do, while other threads
   dlopen and create threads.  fork takes the TLS lock after the
   handlers; if ld.so allocates with this malloc under the TLS lock, the
   parent waits for a thread that waits for the malloc lock.  */

#include <dlfcn.h>
#include <pthread.h>
#include "tst-tls-atomic.h"
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define FORKS 300
#define LIMIT_SECONDS 180

/* The program's own malloc: size classes from 16 bytes up, a free list
   each, carved from mmap'd chunks, all under one lock.  */
#define CLASSES 28
struct hdr { void *base; size_t cls; };
static pthread_mutex_t alloc_lock = PTHREAD_MUTEX_INITIALIZER;
static void *freelist[CLASSES];
static char *chunk, *chunk_end;

static void *
take (size_t cls)
{
  size_t sz = (size_t) 16 << cls;
  void *p;

  if (freelist[cls] != NULL)
    {
      p = freelist[cls];
      freelist[cls] = *(void **) p;
      return p;
    }
  if (chunk == NULL || (size_t) (chunk_end - chunk) < sz)
    {
      size_t len = sz > (1 << 20) ? sz : (1 << 20);

      chunk = mmap (NULL, len, PROT_READ | PROT_WRITE,
		    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      if (chunk == MAP_FAILED)
	return NULL;
      chunk_end = chunk + len;
    }
  p = chunk;
  chunk += sz;
  return p;
}

static void *
my_alloc (size_t size, size_t align)
{
  size_t need = size + align + sizeof (struct hdr), cls = 0;
  char *base, *p;

  while (((size_t) 16 << cls) < need)
    ++cls;
  pthread_mutex_lock (&alloc_lock);
  base = take (cls);
  pthread_mutex_unlock (&alloc_lock);
  if (base == NULL)
    return NULL;
  p = base + sizeof (struct hdr);
  if (align > 1)
    p = (char *) (((uintptr_t) p + align - 1) & ~(uintptr_t) (align - 1));
  ((struct hdr *) p)[-1].base = base;
  ((struct hdr *) p)[-1].cls = cls;
  return p;
}

void *
malloc (size_t size)
{
  return my_alloc (size, 16);
}

void
free (void *p)
{
  struct hdr *h;

  if (p == NULL)
    return;
  h = (struct hdr *) p - 1;
  pthread_mutex_lock (&alloc_lock);
  *(void **) h->base = freelist[h->cls];
  freelist[h->cls] = h->base;
  pthread_mutex_unlock (&alloc_lock);
}

void *
calloc (size_t n, size_t s)
{
  void *p;

  if (s && n > (size_t) -1 / s)
    return NULL;
  p = malloc (n * s);
  if (p)
    memset (p, 0, n * s);
  return p;
}

void *
realloc (void *old, size_t size)
{
  struct hdr *h;
  size_t have;
  void *p;

  if (old == NULL)
    return malloc (size);
  h = (struct hdr *) old - 1;
  have = ((size_t) 16 << h->cls) - ((char *) old - (char *) h->base);
  p = malloc (size);
  if (p)
    {
      memcpy (p, old, have < size ? have : size);
      free (old);
    }
  return p;
}

void *
memalign (size_t align, size_t size)
{
  return my_alloc (size, align < 16 ? 16 : align);
}

int
posix_memalign (void **out, size_t align, size_t size)
{
  *out = memalign (align, size);
  return *out ? 0 : 12;
}

void *
aligned_alloc (size_t align, size_t size)
{
  return memalign (align, size);
}

static void prepare (void) { pthread_mutex_lock (&alloc_lock); }
static void parent (void) { pthread_mutex_unlock (&alloc_lock); }
static void child_reset (void) { pthread_mutex_init (&alloc_lock, NULL); }

static int stop;
static volatile int forks_done, in_fork, loads, creates;

static void *
loader (void *arg)
{
  (void) arg;
  while (!__atomic_load_n (&stop, __ATOMIC_ACQUIRE))
    {
      void *h = dlopen ("tst-tlsmod-race-m0.so", RTLD_NOW);

      if (h != NULL)
	dlclose (h);
      ++loads;
    }
  return NULL;
}

static void *
nothing (void *arg)
{
  return arg;
}

static void *
creator (void *arg)
{
  (void) arg;
  while (!__atomic_load_n (&stop, __ATOMIC_ACQUIRE))
    {
      pthread_t t;

      if (pthread_create (&t, NULL, nothing, NULL) == 0)
	pthread_join (t, NULL);
      ++creates;
    }
  return NULL;
}

static void
put_num (const char *label, int v)
{
  char buf[64], *p = buf + sizeof buf;
  size_t n = 0;

  while (label[n])
    ++n;
  write (1, label, n);
  do
    *--p = '0' + v % 10;
  while ((v /= 10) > 0);
  write (1, p, buf + sizeof buf - p);
}

static void
timeout (int sig)
{
  (void) sig;
  put_num ("tst-tls-fork-malloc: timeout, forks done ", forks_done);
  put_num (", in fork ", in_fork);
  put_num (", dlopen rounds ", loads);
  put_num (", pthread_create rounds ", creates);
  write (1, "\n", 1);
  _exit (1);
}

int
main (void)
{
  pthread_t tl, tc;
  int i, failed = 0;

  pthread_atfork (prepare, parent, child_reset);
  signal (SIGALRM, timeout);
  alarm (LIMIT_SECONDS);

  if (pthread_create (&tl, NULL, loader, NULL) != 0
      || pthread_create (&tc, NULL, creator, NULL) != 0)
    {
      puts ("thread failed");
      return 1;
    }

  for (i = 0; i < FORKS; ++i)
    {
      struct timespec d = { 0, 1000000 };
      int status = 0;
      pid_t pid;

      nanosleep (&d, NULL);
      in_fork = 1;
      pid = fork ();
      if (pid != 0)
	in_fork = 0;
      if (pid < 0)
	{
	  puts ("fork failed");
	  return 1;
	}
      if (pid == 0)
	{
	  free (malloc (64));
	  _exit (0);
	}
      if (waitpid (pid, &status, 0) != pid
	  || !WIFEXITED (status) || WEXITSTATUS (status) != 0)
	++failed;
      forks_done = i + 1;
    }

  __atomic_store_n (&stop, 1, __ATOMIC_RELEASE);
  pthread_join (tl, NULL);
  pthread_join (tc, NULL);

  printf ("tst-tls-fork-malloc: %d forks, %d children failed\n", FORKS,
	  failed);
  return failed != 0;
}
