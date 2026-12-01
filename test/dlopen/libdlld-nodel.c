int dlld_dep (void);
int dlld_nodel (void);
int dlld_nodel (void) { return dlld_dep () + 1; }
