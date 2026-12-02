/* The race tests load and store their flags with __atomic_load_n and
   __atomic_store_n.  gcc has these builtins only since 4.7; for an older
   one (metag's gcc 4.2) a volatile access stands in, with a compiler
   barrier for acquire and release.  */
#ifndef __ATOMIC_RELAXED
# define __ATOMIC_RELAXED	0
# define __ATOMIC_ACQUIRE	2
# define __ATOMIC_RELEASE	3
# define __atomic_load_n(p, mo)						\
  ({ __typeof__ (*(p)) __al_v = *(volatile __typeof__ (*(p)) *) (p);	\
     if ((mo) != __ATOMIC_RELAXED)					\
       __asm__ __volatile__ ("" ::: "memory");				\
     __al_v; })
# define __atomic_store_n(p, v, mo)					\
  do {									\
    if ((mo) != __ATOMIC_RELAXED)					\
      __asm__ __volatile__ ("" ::: "memory");				\
    *(volatile __typeof__ (*(p)) *) (p) = (v);				\
  } while (0)
#endif
