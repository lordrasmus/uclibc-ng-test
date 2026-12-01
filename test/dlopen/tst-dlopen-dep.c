/* dlopen of a module that is loaded only as a dependency of another
   (libtest2.so, needed by libtest1.so): the direct handle has to keep
   the module, also after the other handle is closed, its last dlclose
   has to unload it, and RTLD_NODELETE on it has to hold.  Each round
   repeats it, so that freed memory gets reused.  */

#include <dlfcn.h>
#include <stdio.h>

#define ROUNDS 200
#define PARENT "./libtest1.so"
#define DEP "./libtest2.so"

static int
check (void *h, const char *what)
{
  int (*f) (const char *) = (int (*) (const char *)) dlsym (h, "libtest2_func");

  if (f == NULL)
    {
      printf ("%s: libtest2_func not found: %s\n", what, dlerror ());
      return 1;
    }
  return f (what);
}

int
main (void)
{
  int i;

  for (i = 0; i < ROUNDS; ++i)
    {
      void *hp, *hd;

      hp = dlopen (PARENT, RTLD_NOW);
      if (hp == NULL)
	{
	  printf ("dlopen parent: %s\n", dlerror ());
	  return 1;
	}
      hd = dlopen (DEP, RTLD_NOW);
      if (hd == NULL)
	{
	  printf ("dlopen dep: %s\n", dlerror ());
	  return 1;
	}
      if (dlclose (hp) != 0)
	{
	  printf ("dlclose parent: %s\n", dlerror ());
	  return 1;
	}
      if (check (hd, "dep after closing the parent"))
	return 1;
      if (dlclose (hd) != 0)
	{
	  printf ("dlclose dep: %s\n", dlerror ());
	  return 1;
	}
      if (dlopen (DEP, RTLD_NOW | RTLD_NOLOAD) != NULL)
	{
	  printf ("round %d: dep still loaded after its last dlclose\n", i);
	  return 1;
	}
    }

  /* RTLD_NODELETE on a module loaded as a dependency only.  */
  {
    void *hp = dlopen (PARENT, RTLD_NOW);
    void *hd = hp ? dlopen (DEP, RTLD_NOW | RTLD_NODELETE) : NULL;

    if (hd == NULL)
      {
	printf ("dlopen dep NODELETE: %s\n", dlerror ());
	return 1;
      }
    dlclose (hd);
    dlclose (hp);
    hd = dlopen (DEP, RTLD_NOW | RTLD_NOLOAD);
    if (hd == NULL)
      {
	puts ("dep unloaded despite RTLD_NODELETE");
	return 1;
      }
    if (check (hd, "dep after NODELETE"))
      return 1;
  }

  printf ("tst-dlopen-dep: %d rounds ok\n", ROUNDS);
  return 0;
}
