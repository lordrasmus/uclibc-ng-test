#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>

int dlld_exit_present (void);
int dlld_exit_present (void) { return 1; }

static void __attribute__ ((destructor))
dlld_exit_dtor (void)
{
  if (dlopen ("libdlld-exit.so", RTLD_NOW | RTLD_NOLOAD) == NULL)
    {
      printf ("dlopen at exit: %s\n", dlerror ());
      fflush (stdout);
      _exit (1);
    }
}
