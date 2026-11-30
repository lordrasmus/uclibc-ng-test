/* For tst-thread-db: TLS that dlopen puts into the static block and the
   threads reach through initial-exec only, so their DTV never gets the
   module's slot.  The variable is the module's only TLS, at the start
   of its block.  */

__thread int db_ie_var __attribute__ ((tls_model ("initial-exec"))) = 7;

int *
db_ie_addr (void)
{
  return &db_ie_var;
}
