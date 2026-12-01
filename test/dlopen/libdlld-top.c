/* Calls into libdlld-nodel.so, so that --as-needed keeps it.  */
int dlld_nodel (void);
int dlld_top (void);
int dlld_top (void) { return dlld_nodel (); }
