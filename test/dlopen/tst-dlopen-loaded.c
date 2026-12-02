/* dlopen of modules that are loaded already, and what dlclose leaves.

   - libtest2.so is a DT_NEEDED of the program; dlopen by its soname
     returns it, and its functions still work after (on MIPS the GOT of
     the modules loaded before must not be relocated again).
   - libdlld-nodel.so is linked with -z nodelete: dlclose keeps it and
     the module it needs, libdlld-dep.so, also when it came in as a
     dependency of libdlld-top.so.
   - libdlld-under.so needs libdlld-nodel.so only, but uses a function of
     libdlld-dep.so, which that one needs: a module sees the modules it
     needs through others too.
   - libdlld-exit.so is a DT_NEEDED too; its destructor, run at exit,
     dlopens it by its soname, which has to work: the module is
     finalized, but not unloaded.  */

#include <dlfcn.h>
#include <stdio.h>

extern int libtest2_func (const char *);
/* A reference, so that --as-needed keeps libdlld-exit.so.  */
extern int dlld_exit_present (void);

int
main (void)
{
  int (*f) (const char *);
  int (*g) (void);
  void *h;
  int i;

  if (dlld_exit_present () != 1)
    return 1;

  for (i = 0; i < 3; ++i)
    {
      h = dlopen ("libtest2.so", RTLD_LAZY);
      if (h == NULL)
	{
	  printf ("dlopen libtest2.so: %s\n", dlerror ());
	  return 1;
	}
      f = (int (*) (const char *)) dlsym (h, "libtest2_func");
      if (f == NULL || f ("dlsym") != 0)
	{
	  puts ("libtest2_func through dlsym failed");
	  return 1;
	}
      if (dlclose (h) != 0)
	{
	  printf ("dlclose libtest2.so: %s\n", dlerror ());
	  return 1;
	}
      if (libtest2_func ("direct") != 0)
	return 1;
    }

  /* Brought in by libdlld-top.so, which goes again before the first
     call into it: its lazy binding still has to find libdlld-dep.so.  */
  h = dlopen ("./libdlld-top.so", RTLD_LAZY);
  g = h ? (int (*) (void)) dlsym (h, "dlld_nodel") : NULL;
  if (g == NULL)
    {
      printf ("dlopen libdlld-top.so: %s\n", dlerror ());
      return 1;
    }
  dlclose (h);
  if (g () != 42)
    {
      puts ("the -z nodelete module brought in by another fails");
      return 1;
    }

  h = dlopen ("./libdlld-nodel.so", RTLD_NOW);
  if (h == NULL)
    {
      printf ("dlopen libdlld-nodel.so: %s\n", dlerror ());
      return 1;
    }
  dlclose (h);
  if (dlopen ("libdlld-dep.so", RTLD_NOW | RTLD_NOLOAD) == NULL)
    {
      puts ("the dependency of a -z nodelete module was unloaded");
      return 1;
    }
  h = dlopen ("libdlld-nodel.so", RTLD_NOW | RTLD_NOLOAD);
  g = h ? (int (*) (void)) dlsym (h, "dlld_nodel") : NULL;
  if (g == NULL || g () != 42)
    {
      puts ("the -z nodelete module does not work after dlclose");
      return 1;
    }

  /* A module sees all the modules it needs, also through others.  */
  h = dlopen ("./libdlld-under.so", RTLD_NOW);
  g = h ? (int (*) (void)) dlsym (h, "dlld_under") : NULL;
  if (g == NULL)
    {
      printf ("dlopen libdlld-under.so: %s\n", dlerror ());
      return 1;
    }
  if (g () != 41)
    {
      puts ("dlld_under does not reach libdlld-dep.so");
      return 1;
    }

  puts ("tst-dlopen-loaded: ok");
  return 0;
}
