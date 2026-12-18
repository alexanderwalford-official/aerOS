/*
    aer_int64.c - dividing 64 bit whole numbers, which a 32 bit processor has no instruction for

    When C code divides or takes the remainder of two 64 bit numbers (uint64_t, or a long long),
    the compiler on a 32 bit processor doesn't do it itself: it calls a helper from its own library
    (libgcc), by these names. The kernel isn't linked with that library, so here they are. It is the
    schoolbook way, a bit at a time, 64 steps, for a divisor of more than 32 bits (rare); a divisor that fits in
    32 bits (the JavaScript engine in lib/mujs divides by 10 and the like, to turn numbers into text) uses
    the processor's own divide.
*/

#include <stdint.h>
#include <stddef.h>

// Divide n by d, a bit at a time, like long division: the answer, and the remainder in *rest (if rest isn't NULL).
// Dividing by 0 gives the largest number, and n as the remainder
uint64_t __udivmoddi4 (uint64_t n, uint64_t d, uint64_t* rest) {
    if (d == 0) {
        if (rest != NULL) {
            *rest = n;
        }
        return ~(uint64_t)0;
    }
    // The usual case, by far: a divisor that fits in 32 bits. The processor can divide a 64 bit number
    // by a 32 bit one in two steps (divl divides edx:eax, and needs the top half to be less than the divisor)
    if ((d >> 32) == 0) {
        uint32_t divisor = (uint32_t)d;
        uint32_t high = (uint32_t)(n >> 32);
        uint32_t low = (uint32_t)n;
        uint32_t quotient_high = high / divisor;
        uint32_t quotient_low;
        uint32_t rest_low;
        __asm__ ("divl %4" : "=a"(quotient_low), "=d"(rest_low) : "a"(low), "d"(high % divisor), "r"(divisor));
        if (rest != NULL) {
            *rest = rest_low;
        }
        return ((uint64_t)quotient_high << 32) | quotient_low;
    }
    uint64_t quotient = 0;
    uint64_t remainder = 0;
    for (int bit = 63; bit >= 0; bit--) {
        // bring down the next bit of n, and take d away if it fits
        remainder = (remainder << 1) | ((n >> bit) & 1);
        if (remainder >= d) {
            remainder -= d;
            quotient |= (uint64_t)1 << bit;
        }
    }
    if (rest != NULL) {
        *rest = remainder;
    }
    return quotient;
}

// n / d for unsigned 64 bit numbers
uint64_t __udivdi3 (uint64_t n, uint64_t d) {
    return __udivmoddi4(n, d, NULL);
}

// n % d for unsigned 64 bit numbers
uint64_t __umoddi3 (uint64_t n, uint64_t d) {
    uint64_t rest;
    __udivmoddi4(n, d, &rest);
    return rest;
}

// n / d for signed 64 bit numbers: the answer is negative if exactly one of them is, and rounds towards zero
int64_t __divdi3 (int64_t n, int64_t d) {
    uint64_t size = __udivmoddi4(n < 0 ? -(uint64_t)n : (uint64_t)n, d < 0 ? -(uint64_t)d : (uint64_t)d, NULL);
    return (n < 0) != (d < 0) ? -(int64_t)size : (int64_t)size;
}

// n % d for signed 64 bit numbers: the remainder has the sign of n
int64_t __moddi3 (int64_t n, int64_t d) {
    uint64_t rest;
    __udivmoddi4(n < 0 ? -(uint64_t)n : (uint64_t)n, d < 0 ? -(uint64_t)d : (uint64_t)d, &rest);
    return n < 0 ? -(int64_t)rest : (int64_t)rest;
}
