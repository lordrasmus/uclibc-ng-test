/* Run the dynamic loader as a program: "ld.so PROG ARGS".  This is how
   ldd and some tools start a program.  ld.so then has no interpreter of
   its own, the kernel passes AT_BASE 0, and ld.so has to find its own ELF
   header another way.  ld.so also has to drop its own arguments: the
   child checks that argc, argv, the environment and the auxiliary vector
   arrive as if the kernel had started it directly, once without and once
   with --library-path.  */

#include <elf.h>
#include <libgen.h>
#include <link.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHILD_STATUS 42
#define CHILD_ARG "two words"

extern char **environ;

static int
child (int argc, char **argv)
{
  char **p = environ;
  ElfW(auxv_t) *av;
  unsigned long pagesz = 0;
  int n = 0;

  if (argc != 3 || strcmp (argv[2], CHILD_ARG) != 0 || argv[3] != NULL)
    {
      printf ("child: argc %d, argv[2] '%s'\n", argc,
	      argc > 2 ? argv[2] : "(none)");
      return 1;
    }
  for (; *p != NULL; p++)
    n++;
  if (n != 2 || getenv ("TST_LDSO_A") == NULL || getenv ("TST_LDSO_B") == NULL
      || strcmp (getenv ("TST_LDSO_B"), "b") != 0)
    {
      printf ("child: %d environment entries, TST_LDSO_B '%s'\n", n,
	      getenv ("TST_LDSO_B") ? getenv ("TST_LDSO_B") : "(none)");
      return 1;
    }
  /* The auxiliary vector follows the environment's NULL.  */
  for (av = (ElfW(auxv_t) *) (p + 1); av->a_type != AT_NULL; av++)
    if (av->a_type == AT_PAGESZ)
      pagesz = av->a_un.a_val;
  if (pagesz == 0 || pagesz != getauxval (AT_PAGESZ))
    {
      printf ("child: AT_PAGESZ %lu on the stack, %lu from getauxval\n",
	      pagesz, getauxval (AT_PAGESZ));
      return 1;
    }
  return CHILD_STATUS;
}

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

/* 0 passed, 1 failed, 2 ld.so cannot run as a program.  */
static int
run (const char *interp, const char *prog, const char *libpath)
{
  static char *env[] = { "TST_LDSO_A=a", "TST_LDSO_B=b", NULL };
  char err[512];
  ssize_t n, len = 0;
  int pfd[2], status;
  pid_t pid;

  if (pipe (pfd) != 0)
    {
      perror ("pipe");
      return 1;
    }
  pid = vfork ();
  if (pid < 0)
    {
      perror ("vfork");
      return 1;
    }
  if (pid == 0)
    {
      close (pfd[0]);
      dup2 (pfd[1], STDERR_FILENO);
      if (libpath != NULL)
	execle (interp, interp, "--library-path", libpath, prog, "--child",
		CHILD_ARG, (char *) NULL, env);
      else
	execle (interp, interp, prog, "--child", CHILD_ARG, (char *) NULL,
		env);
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
      printf ("FAIL: %s%s%s %s killed by signal %d (%s)\n", interp,
	      libpath ? " --library-path " : "", libpath ? libpath : "",
	      prog, WTERMSIG (status), strsignal (WTERMSIG (status)));
      return 1;
    }
  if (WEXITSTATUS (status) == CHILD_STATUS)
    return 0;
  if (strstr (err, "Standalone execution is not enabled") != NULL)
    return 2;
  printf ("FAIL: %s%s%s %s exited with %d, expected %d\n%s", interp,
	  libpath ? " --library-path " : "", libpath ? libpath : "",
	  prog, WEXITSTATUS (status), CHILD_STATUS, err);
  return 1;
}

int
main (int argc, char **argv)
{
  const char *interp;
  char libdir[256];
  int ret;

  if (argc > 1 && strcmp (argv[1], "--child") == 0)
    return child (argc, argv);

  interp = find_interp ();
  if (interp == NULL)
    {
      puts ("SKIP: no PT_INTERP, not a dynamically linked program");
      return 0;
    }

  ret = run (interp, argv[0], NULL);
  if (ret == 2)
    {
      puts ("SKIP: ld.so built without LDSO_STANDALONE_SUPPORT");
      return 0;
    }
  snprintf (libdir, sizeof (libdir), "%s", interp);
  if (run (interp, argv[0], dirname (libdir)) != 0)
    ret = 1;
  return ret;
}
