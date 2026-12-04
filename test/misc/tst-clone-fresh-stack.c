/* clone must work when the caller's stack pointer sits right on the
   lowest committed stack page, so that clone's own frame lies in
   uncommitted memory (glibc BZ 31394).  After Michael Karcher's
   reproducer, made word- and page-size independent.  */
#include <stdio.h>

#ifdef __sparc__
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __arch64__
# define STACK_BIAS 2047
#else
# define STACK_BIAS 0
#endif

typedef int fn_t (void *);
typedef int clone_t (fn_t *, void *, int, void *, ...);

static int nop (void *arg) { (void) arg; return 0; }

static uintptr_t clone_fp;

static int __attribute__ ((noinline))
probe_clone (fn_t *fn, void *stack, int flags, void *arg, ...)
{
  (void) fn; (void) stack; (void) flags; (void) arg;
  uintptr_t fp;
  /* Force a frame of our own, then take %fp: the caller's %sp.  */
  __asm__ volatile ("mov %%fp, %0" : "=r" (fp) : "r" (__builtin_frame_address (0)));
  clone_fp = fp + STACK_BIAS;
  return -1;
}

static void *child_stack;

static int __attribute__ ((noinline))
call_clone (int waste, clone_t *fn)
{
  void *volatile pad[waste + 2];
  pad[waste + 1] = NULL;
  int pid = fn (nop, child_stack, CLONE_VM | SIGCHLD, NULL);
  if (pid < 0)
    return -1;
  if (waitpid (pid, NULL, 0) != pid)
    abort ();
  return 0;
}

int
main (void)
{
  long page = sysconf (_SC_PAGESIZE);
  char *st = mmap (NULL, 16384, PROT_READ | PROT_WRITE,
                   MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
  if (st == MAP_FAILED)
    return 1;
  child_stack = st + 16000;

  call_clone (0, probe_clone);
  int waste = (clone_fp & (page - 1)) / sizeof (void *);
  printf ("fp in clone %#lx, %d words above a page boundary\n",
          (unsigned long) clone_fp, waste);

  int step = page / sizeof (void *);
  for (int i = 0; i < 50; i++, waste += step)
    if (call_clone (waste, clone) < 0)
      {
        perror ("clone");
        printf ("failed at %d pages distance\n", i);
        return 1;
      }
  puts ("no problems found");
  return 0;
}

#else

int
main (void)
{
  puts ("SKIP: sparc register windows only");
  return 23;
}

#endif
