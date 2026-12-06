/* Run the dynamic loader as a program: "ld.so PROG ARGS".  This is how
   ldd and some tools start a program.  ld.so then has no interpreter of
   its own, the kernel passes AT_BASE 0, and ld.so has to find its own ELF
   header another way.  */

#include <elf.h>
#include <errno.h>
#include <link.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHILD_STATUS 42

static const char *
find_interp (void)
{
  const ElfW(Phdr) *phdr = (const ElfW(Phdr) *) getauxval (AT_PHDR);
  unsigned long phnum = getauxval (AT_PHNUM);
  ElfW(Addr) bias = 0;
  const char *interp = NULL;
  unsigned long i;

  if (phdr == NULL)
    return NULL;
  for (i = 0; i < phnum; i++)
    if (phdr[i].p_type == PT_PHDR)
      bias = (ElfW(Addr)) phdr - phdr[i].p_vaddr;
  for (i = 0; i < phnum; i++)
    if (phdr[i].p_type == PT_INTERP)
      interp = (const char *) (bias + phdr[i].p_vaddr);
  return interp;
}

int
main (int argc, char **argv)
{
  const char *interp;
  char err[512];
  ssize_t n, len = 0;
  int pfd[2], status;
  pid_t pid;

  if (argc > 1 && strcmp (argv[1], "--child") == 0)
    return CHILD_STATUS;

  interp = find_interp ();
  if (interp == NULL)
    {
      puts ("SKIP: no PT_INTERP, not a dynamically linked program");
      return 0;
    }

  if (pipe (pfd) != 0)
    {
      perror ("pipe");
      return 1;
    }
  pid = fork ();
  if (pid < 0)
    {
      perror ("fork");
      return 1;
    }
  if (pid == 0)
    {
      close (pfd[0]);
      dup2 (pfd[1], STDERR_FILENO);
      execl (interp, interp, argv[0], "--child", (char *) NULL);
      fprintf (stderr, "exec %s: %s\n", interp, strerror (errno));
      _exit (127);
    }
  close (pfd[1]);
  while (len < (ssize_t) sizeof (err) - 1
	 && (n = read (pfd[0], err + len, sizeof (err) - 1 - len)) > 0)
    len += n;
  err[len] = '\0';
  close (pfd[0]);
  if (waitpid (pid, &status, 0) != pid)
    {
      perror ("waitpid");
      return 1;
    }

  if (WIFSIGNALED (status))
    {
      printf ("FAIL: %s %s killed by signal %d (%s)\n", interp, argv[0],
	      WTERMSIG (status), strsignal (WTERMSIG (status)));
      return 1;
    }
  if (WEXITSTATUS (status) == CHILD_STATUS)
    return 0;
  if (strstr (err, "Standalone execution is not enabled") != NULL)
    {
      puts ("SKIP: ld.so built without LDSO_STANDALONE_SUPPORT");
      return 0;
    }
  printf ("FAIL: %s %s exited with %d, expected %d\n%s", interp, argv[0],
	  WEXITSTATUS (status), CHILD_STATUS, err);
  return 1;
}
