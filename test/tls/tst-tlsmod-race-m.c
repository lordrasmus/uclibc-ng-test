/* For tst-tls-dlopen-race, built with N = 0 .. 31: one TLS variable,
   reached through global-dynamic code here and through initial-exec code
   in tst-tlsmod-race-n.so, and a large initialized block behind it, which
   makes every copy of the initial image take a while.  */

#define CAT(a, b) a##b
#define XCAT(a, b) CAT (a, b)

#define RACE_INIT 0x5a5a1234
#define RACE_POISON (~RACE_INIT)

__thread int XCAT (m_var_, N) = RACE_INIT;
__thread char m_pad[1024] = { [0 ... 1023] = 1 };

/* Read the variable and leave a mark in it.  */
int
m_take (void)
{
  int v = XCAT (m_var_, N);

  XCAT (m_var_, N) = RACE_POISON;
  return v;
}

int
m_get (void)
{
  return XCAT (m_var_, N);
}

int *
m_addr (void)
{
  int *p = &XCAT (m_var_, N);

  __asm__ __volatile__ ("" : "+r" (p));
  return p;
}
