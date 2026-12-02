/* Needs libdlld-nodel.so only, but uses dlld_dep of libdlld-dep.so, which
   libdlld-nodel.so needs: underlinked, as old linkers allowed.  The
   pointer is relocated at dlopen.  */
int dlld_dep (void);
int dlld_under (void);
static int (*const dep) (void) = dlld_dep;
int dlld_under (void) { return dep (); }
