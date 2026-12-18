// BearSSL needs none of <math.h>, but the JavaScript engine (lib/mujs) does: AerOS's own maths
// (lib/aer_math.c: the FPU's instructions for most) under the usual names
#ifndef SHIM_MATH_H
#define SHIM_MATH_H

#include "../aer_math.h"

#define isnan(x)    is_nan(x)
#define isinf(x)    is_infinite(x)
#define isfinite(x) (!is_nan(x) && !is_infinite(x))
#define signbit(x)  sign_bit(x)
#define INFINITY    (1.0 / 0.0)
#define NAN         (0.0 / 0.0)
#define HUGE_VAL    (1.0 / 0.0)

#endif
