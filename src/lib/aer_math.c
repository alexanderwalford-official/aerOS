/*
    aer_math.c - maths on decimal numbers (see aer_math.h)

    The x87 FPU works on a stack of eight registers, st(0) at the top. In GCC's inline assembly
    "t" means st(0) and "u" means st(1), so

        __asm__ ("fsqrt" : "=t"(result) : "0"(x));

    puts x in st(0), runs fsqrt (which replaces st(0) with its square root), and takes st(0) back
    out as the result.
*/

#include "aer_math.h"
#include "aer_string.h"
#include "aer_ctype.h"
#include <stdint.h>

// The square root of x, with the FPU's fsqrt (sqrt of a negative number gives nan)
double sqrt (double x) {
    // The FPU works in 64 bit numbers and a double is 53: an answer rounded to 64 bits and then to 53 is
    // sometimes one step off the one rounded once (sqrt(2) is). So for this one instruction the FPU is
    // told to round to 53 bits ("precision control", bits 8 and 9 of its control word, 10 is 53 bits)
    unsigned short saved;
    unsigned short narrowed;
    __asm__ volatile ("fnstcw %0" : "=m"(saved));
    narrowed = (unsigned short)((saved & ~0x0300) | 0x0200);
    __asm__ volatile ("fldcw %0" : : "m"(narrowed));
    double result;
    // "0"(x) means "put x where output 0 goes", which is st(0), so fsqrt works on it in place
    __asm__ ("fsqrt" : "=t"(result) : "0"(x));
    __asm__ volatile ("fldcw %0" : : "m"(saved));
    return result;
}

// The sine of x (an angle in radians), with the FPU's fsin
double sin (double x) {
    double result;
    // fsin only handles angles below 2^63 in size; far beyond anything a program draws with
    __asm__ ("fsin" : "=t"(result) : "0"(x));
    return result;
}

// The cosine of x (an angle in radians), with the FPU's fcos
double cos (double x) {
    double result;
    __asm__ ("fcos" : "=t"(result) : "0"(x));
    return result;
}

// The angle of the point (x, y) from the x axis, from -PI to PI, with the FPU's fpatan
double atan2 (double y, double x) {
    // fpatan works out atan(st(1) / st(0)), using the signs of both to get the right quarter,
    // and pops the stack: so x goes in st(0), y in st(1), and the answer is left in st(0)
    double result;
    // the "st(1)" clobber tells GCC that st(1) is used up (popped) by the instruction, so it
    // must not expect y to still be there afterwards
    __asm__ ("fpatan" : "=t"(result) : "0"(x), "u"(y) : "st(1)");
    return result;
}

// Is x nan ("not a number")?
bool is_nan (double x) {
    return x != x; // the one value that isn't equal to itself
}

// Is x infinite (inf or -inf)?
bool is_infinite (double x) {
    return !is_nan(x) && is_nan(x - x); // inf - inf is nan; anything finite - itself is 0
}

// x without its sign
double fabs (double x) {
    return x < 0 ? -x : x;
}

// The whole number at or below x: floor(2.7) is 2, floor(-2.7) is -3
double floor (double x) {
    // beyond 2^53 every double is a whole number already (and nan / inf stay as they are)
    if (is_nan(x) || fabs(x) >= 9007199254740992.0) {
        return x;
    }
    double whole = (double)(int64_t)x;   // towards zero: 2.7 -> 2, -2.7 -> -2
    return whole > x ? whole - 1 : whole; // so for negatives, one less: -2.7 -> -3
}

// The remainder of x / y, with the sign of x like C's: fmod(7, 3) is 1, fmod(-7, 3) is -1
double fmod (double x, double y) {
    // there is no sensible remainder for these, so the answer is nan (0.0 / 0.0 makes one)
    if (y == 0 || is_nan(x) || is_nan(y) || is_infinite(x)) {
        return 0.0 / 0.0;
    }
    // take away as many whole ys as fit, rounding the count towards zero so the remainder
    // keeps the sign of x. For very big x / y this loses precision, but AerLang doesn't need
    // more than that
    double quotient = x / y;
    double whole = quotient < 0 ? -floor(-quotient) : floor(quotient); // towards zero
    return x - whole * y;
}

// ---- more maths, for the JavaScript engine -----------------------------------------------------
//
// Exponents and logarithms come from the FPU too: it only has 2^x and log2(x), so the others are made
// from those. They work in the FPU's own 80 bit numbers until the very end, which is why they are
// done in one piece of assembly rather than as a series of C calls (a double in between would lose digits).

// Does x have its sign bit set? True for -0.0 too, and for a negative nan or -inf
bool sign_bit (double x) {
    return x < 0 || (x == 0 && 1.0 / x < 0);
}

// The whole number at or above x: ceil(2.1) is 3, ceil(-2.1) is -2
double ceil (double x) {
    return -floor(-x);
}

// The tangent of x (an angle in radians), with the FPU's fptan, which also leaves a 1.0 behind to throw away
double tan (double x) {
    double result;
    __asm__ ("fptan\n\tfstp %%st(0)" : "=t"(result) : "0"(x));
    return result;
}

// The angle (from -PI/2 to PI/2) whose tangent is x: atan2 of x over 1
double atan (double x) {
    return atan2(x, 1.0);
}

// The angle whose sine is x (nan if x is beyond -1 to 1), from the right angle triangle with sides x and sqrt(1 - x * x)
double asin (double x) {
    if (is_nan(x) || x > 1 || x < -1) {
        return 0.0 / 0.0;
    }
    return atan2(x, sqrt((1 - x) * (1 + x)));
}

// The angle whose cosine is x (nan if x is beyond -1 to 1)
double acos (double x) {
    if (is_nan(x) || x > 1 || x < -1) {
        return 0.0 / 0.0;
    }
    return atan2(sqrt((1 - x) * (1 + x)), x);
}

// The natural logarithm of x: ln(2) times log2(x), which is what fyl2x gives (nan below 0, -inf at 0)
double log (double x) {
    if (is_nan(x) || x < 0) {
        return 0.0 / 0.0;
    }
    if (x == 0) {
        return -1.0 / 0.0;
    }
    double result;
    // fldln2 puts ln(2) on top, fxch puts x back on top with ln(2) under it, and fyl2x does st(1) * log2(st(0))
    __asm__ ("fldln2\n\tfxch\n\tfyl2x" : "=t"(result) : "0"(x) : "st(1)");
    return result;
}

// e to the power x. 2^(x * log2(e)): the whole part of that is made by fscale (a change of the
// exponent) and the rest by f2xm1 (2^f - 1, for f between -0.5 and 0.5)
double exp (double x) {
    if (is_nan(x)) {
        return x;
    }
    if (x > 710) {
        return 1.0 / 0.0;
    }
    if (x < -746) {
        return 0.0;
    }
    double result;
    __asm__ ("fldl2e\n\tfmulp\n\t"          // st0 = x * log2(e)
             "fld %%st(0)\n\tfrndint\n\t"   // st0 = its nearest whole number, st1 = all of it
             "fxch\n\tfsub %%st(1), %%st\n\t"   // st0 = what is left over, st1 = the whole part
             "f2xm1\n\tfld1\n\tfaddp\n\t"   // st0 = 2^(what is left over)
             "fscale\n\tfstp %%st(1)"       // times 2^(the whole part), and the whole part dropped
             : "=t"(result) : "0"(x) : "st(1)");
    return result;
}

// x to the power y, like C's pow: 2^(y * log2(x)) in one go (fyl2x), for x above 0; for a negative x only a
// whole y has an answer, and the sign follows whether it is odd; and the cases of 0, inf and nan are worked out first
double pow (double x, double y) {
    if (y == 0) {
        return 1.0;
    }
    if (is_nan(x) || is_nan(y)) {
        return 0.0 / 0.0;
    }
    if (x == 0) {
        return y > 0 ? 0.0 : 1.0 / 0.0;
    }
    if (is_infinite(y)) {
        double size = fabs(x);
        if (size == 1) {
            return 0.0 / 0.0;
        }
        return (size > 1) == (y > 0) ? 1.0 / 0.0 : 0.0;
    }
    if (is_infinite(x)) {
        if (y > 0) {
            return 1.0 / 0.0;
        }
        return 0.0;
    }
    if (x < 0) {
        if (y != floor(y)) {
            return 0.0 / 0.0;
        }
        double size = pow(-x, y);
        bool odd = fmod(y, 2.0) != 0;
        return odd ? -size : size;
    }
    double result;
    __asm__ ("fyl2x\n\t"                    // st0 = y * log2(x)
             "fld %%st(0)\n\tfrndint\n\t"
             "fxch\n\tfsub %%st(1), %%st\n\t"
             "f2xm1\n\tfld1\n\tfaddp\n\t"
             "fscale\n\tfstp %%st(1)"
             : "=t"(result) : "0"(x), "u"(y) : "st(1)");
    return result;
}

// ---- turning numbers into text, and back -------------------------------------------------------

// Add a whole number (no sign, below 2^53) to out at *at. The digits are peeled off with double
// arithmetic, which is exact for whole numbers this size: 64 bit integer division would need a
// helper from libgcc on a 32 bit processor, which the kernel doesn't link
static void add_digits (double value, char* out, size_t size, size_t* at) {
    // the digits come out last first (units, then tens...), so collect them here and copy them
    // out backwards. A do loop so that 0 still gives one digit, "0"
    char digits[24];
    int count = 0;
    do {
        double tens = floor(value / 10);
        digits[count++] = (char)('0' + (int)(value - tens * 10));
        value = tens;
    } while (value > 0 && count < (int)sizeof(digits));
    // copy them out, leaving room in out for the closing '\0' (format_real adds it)
    while (count > 0 && *at + 1 < size) {
        out[(*at)++] = digits[--count];
    }
}

// Add text to out at *at, stopping early rather than running past the end of out (one byte is
// always kept free for the closing '\0')
static void add_text (const char* text, char* out, size_t size, size_t* at) {
    while (*text != '\0' && *at + 1 < size) {
        out[(*at)++] = *text++;
    }
}

// Write x into out as text, the way AerLang prints a decimal number ("2.0", "1.5e+20")
size_t format_real (double x, char* out, size_t size) {
    size_t at = 0;
    // nan and inf have no digits to show, so they get their names instead
    if (is_nan(x)) {
        add_text("nan", out, size, &at);
    } else if (is_infinite(x)) {
        add_text(x < 0 ? "-inf" : "inf", out, size, &at);
    } else {
        if (x < 0) {
            add_text("-", out, size, &at);
            x = -x;
        }
        // very big or very small: as d.dddddd e+n, so the six figures shown are the ones that count
        int exponent = 0;
        bool scientific = x >= 1e15 || (x != 0 && x < 1e-5);
        if (scientific) {
            // slide the decimal point until there is exactly one digit before it (1 <= x < 10),
            // counting how many places it moved: that count is the exponent
            while (x >= 10) {
                x /= 10;
                exponent++;
            }
            while (x < 1) {
                x *= 10;
                exponent--;
            }
            // rounding to six decimals can make 9.9999999 into 10.0 (0.000001 is really
            // 0.000000999999... in binary): then it is 1.0 with the exponent one higher
            if (floor(x * 1e6 + 0.5) >= 1e7) {
                x /= 10;
                exponent++;
            }
        }
        // the whole part, and the six decimals as a number of millionths (rounded: 0.9999999
        // becomes 1.0, carrying into the whole part)
        double whole = floor(x);
        uint32_t fraction = (uint32_t)((x - whole) * 1e6 + 0.5);
        if (fraction >= 1000000) {
            fraction -= 1000000;
            whole += 1;
        }
        add_digits(whole, out, size, &at);
        add_text(".", out, size, &at);
        // the decimals, without the 0s on the end (but always at least one: "2.0"). The
        // millionths are first written as exactly six digits, filled in from the right, so that
        // 5 millionths becomes "000005" and not "5"
        char decimals[8];
        for (int i = 5; i >= 0; i--) {
            decimals[i] = (char)('0' + fraction % 10);
            fraction /= 10;
        }
        int keep = 6;
        while (keep > 1 && decimals[keep - 1] == '0') {
            keep--;
        }
        decimals[keep] = '\0';
        add_text(decimals, out, size, &at);
        // and the exponent, if there is one, always with its sign: "e+20", "e-7"
        if (scientific) {
            add_text(exponent < 0 ? "e-" : "e+", out, size, &at);
            add_digits((double)(exponent < 0 ? -exponent : exponent), out, size, &at);
        }
    }
    out[at] = '\0';
    return at;
}

// Read a decimal number from the start of text into *out, setting *end to just after it
bool parse_real (const char* text, double* out, const char** end) {
    const char* p = text;
    // an optional sign first
    bool negative = *p == '-';
    if (*p == '-' || *p == '+') {
        p++;
    }
    // a number has to start with a digit, or a "." with a digit after it (".5"): a "-" or "."
    // on its own isn't a number, so nothing is used up
    if (!isdigit((unsigned char)*p) && !(*p == '.' && isdigit((unsigned char)p[1]))) {
        *end = text;
        return false;
    }
    // the whole part, one digit at a time
    double value = 0;
    while (isdigit((unsigned char)*p)) {
        value = value * 10 + (*p++ - '0');
    }
    // the decimals: each digit is worth a tenth of the one before it
    if (*p == '.') {
        p++;
        double place = 0.1;
        while (isdigit((unsigned char)*p)) {
            value += (*p++ - '0') * place;
            place /= 10;
        }
    }
    // an exponent: e or E, a sign, digits (if what follows isn't digits, it isn't one)
    if ((*p == 'e' || *p == 'E') && (isdigit((unsigned char)p[1]) ||
        ((p[1] == '-' || p[1] == '+') && isdigit((unsigned char)p[2])))) {
        p++;
        bool down = *p == '-';
        if (*p == '-' || *p == '+') {
            p++;
        }
        int exponent = 0;
        // a double can't go past about e308 anyway, so stop counting at 1000: that keeps the
        // int from overflowing on "1e99999999999", and the loop below short
        while (isdigit((unsigned char)*p)) {
            if (exponent < 1000) {
                exponent = exponent * 10 + (*p - '0');
            }
            p++;
        }
        // move the decimal point one place at a time (too big ends up as inf, too small as 0)
        for (int i = 0; i < exponent; i++) {
            value = down ? value / 10 : value * 10;
        }
    }
    *out = negative ? -value : value;
    *end = p;
    return true;
}
