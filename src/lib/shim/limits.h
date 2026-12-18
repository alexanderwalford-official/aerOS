// The limits the C decoders and libraries want from <limits.h>, which on a normal computer comes with the C
// library, and the kernel has none: the compiler itself knows how big its types are
#ifndef SHIM_LIMITS_H
#define SHIM_LIMITS_H

#define CHAR_BIT   8
#define SHRT_MAX   __SHRT_MAX__
#define SHRT_MIN   (-__SHRT_MAX__ - 1)
#define USHRT_MAX  (__SHRT_MAX__ * 2 + 1)
#define INT_MAX    __INT_MAX__
#define INT_MIN    (-__INT_MAX__ - 1)
#define UINT_MAX   (__INT_MAX__ * 2U + 1U)
#define LONG_MAX   __LONG_MAX__
#define LONG_MIN   (-__LONG_MAX__ - 1L)
#define ULONG_MAX  (__LONG_MAX__ * 2UL + 1UL)

#endif
