/* For tst-tls-dlopen-race: reaches the variable of each
   tst-tlsmod-race-m<N>.so with initial-exec, so dlopen has to put all of
   them into the static TLS block, one after the other.  */

#define LIST X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9)		\
	     X(10) X(11) X(12) X(13) X(14) X(15) X(16) X(17) X(18) X(19)	\
	     X(20) X(21) X(22) X(23) X(24) X(25) X(26) X(27) X(28) X(29)	\
	     X(30) X(31)

#define X(i) extern __thread int m_var_##i \
	       __attribute__ ((tls_model ("initial-exec")));
LIST
#undef X

int *
n_addr (int i)
{
  int *p;

  switch (i)
    {
#define X(i) case i: p = &m_var_##i; break;
    LIST
#undef X
    default:
      return 0;
    }
  __asm__ __volatile__ ("" : "+r" (p));
  return p;
}
