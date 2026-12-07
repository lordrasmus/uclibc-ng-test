/* dl_iterate_phdr reports the program itself, static or dynamic.
   Licensed under the LGPL v2.1, see the file COPYING.LIB in this tarball.

   The first entry is the program, and its program headers are the ones
   the kernel passed in AT_PHDR and AT_PHNUM.  binfmt_flat passes no aux
   vector and FLAT has no program headers: nothing to compare there.  */

#ifndef _GNU_SOURCE
# define _GNU_SOURCE
#endif
#include <link.h>
#include <stdio.h>
#include <sys/auxv.h>

static int calls;
static const void *first_phdr;
static unsigned long first_phnum;

static int callback (struct dl_phdr_info *info, size_t size, void *data)
{
  (void) size;
  (void) data;
  if (calls++ == 0)
    {
      first_phdr = info->dlpi_phdr;
      first_phnum = info->dlpi_phnum;
    }
  return 0;
}

int main (void)
{
  unsigned long phdr = getauxval (AT_PHDR);
  unsigned long phnum = getauxval (AT_PHNUM);

  if (phdr == 0 || phnum == 0)
    {
      puts ("SKIP: no program headers in the aux vector");
      return 0;
    }

  dl_iterate_phdr (callback, NULL);

  if (calls == 0)
    {
      puts ("dl_iterate_phdr did not call back");
      return 1;
    }
  if (first_phdr != (const void *) phdr || first_phnum != phnum)
    {
      printf ("first entry: phdr %p phnum %lu, AT_PHDR %#lx AT_PHNUM %lu\n",
	      first_phdr, first_phnum, phdr, phnum);
      return 1;
    }
  return 0;
}
