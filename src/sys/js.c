/*
    js.c - running JavaScript (see js.h)

    mujs, the engine (lib/mujs), is a library of C that expects a C library around it: memory, a
    clock, files and printing. This file is that. It does three things:

        the memory it is given      jse_alloc: malloc, but counting, so a script can't have more than
                                    JSE_MEMORY_MAX bytes
        the C library it expects    time, gmtime, mktime, gettimeofday (from AerOS's clock: UTC, there are
                                    no time zones), errno, and files that are never there
        running a script            jse_eval: a new engine, the script, its answer as text, the engine freed
*/

#include "js.h"
#include "sys_clck.h"
#include <time.h>
#include <sys/time.h>
#include <stdio.h>
#include <errno.h>
#include "../lib/aer_string.h"
#include "../lib/aer_stdlib.h"
#include "../lib/aer_stdio.h"
#include "../lib/aer_math.h"
#include "../lib/mujs/mujs.h"

// ---- the clock: what mujs's Date asks the C library for --------------------------------------

int errno;

// How many days a date is after 1 January 1970 (the usual calendar sum, which counts the year from
// March, so the leap day comes last and every month follows one pattern)
static long days_since_1970 (long year, long month, long day) {
    if (month <= 2) {
        year--;
    }
    long era = (year >= 0 ? year : year - 399) / 400;
    long year_of_era = year - era * 400;
    long month_from_march = month > 2 ? month - 3 : month + 9;
    long day_of_year = (153 * month_from_march + 2) / 5 + day - 1;
    long day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return era * 146097 + day_of_era - 719468;
}

// The time in seconds since 1 January 1970, UTC, from the CMOS clock (sys/sys_clck.h)
time_t time (time_t* where) {
    rtc_time_t now;
    rtc_read(&now);
    time_t seconds = days_since_1970(now.year, now.month, now.day) * 86400L +
                     (time_t)now.hour * 3600 + (time_t)now.minute * 60 + now.second;
    if (where != NULL) {
        *where = seconds;
    }
    return seconds;
}

// A time as a date and time of day (UTC): the sum above the other way round. One result, kept, as the C library does
struct tm* gmtime (const time_t* when) {
    static struct tm parts;
    long seconds = (long)*when;
    long days = seconds / 86400;
    long rest = seconds % 86400;
    if (rest < 0) {
        rest += 86400;
        days--;
    }
    parts.tm_hour = (int)(rest / 3600);
    parts.tm_min = (int)(rest % 3600 / 60);
    parts.tm_sec = (int)(rest % 60);
    parts.tm_wday = (int)((days % 7 + 11) % 7);       // 1 January 1970 was a Thursday
    long shifted = days + 719468;
    long era = (shifted >= 0 ? shifted : shifted - 146096) / 146097;
    long day_of_era = shifted - era * 146097;
    long year_of_era = (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    long day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    long month_from_march = (5 * day_of_year + 2) / 153;
    parts.tm_mday = (int)(day_of_year - (153 * month_from_march + 2) / 5 + 1);
    parts.tm_mon = (int)(month_from_march < 10 ? month_from_march + 2 : month_from_march - 10);
    parts.tm_year = (int)(year_of_era + era * 400 + (parts.tm_mon < 2 ? 1 : 0) - 1900);
    parts.tm_yday = 0;
    parts.tm_isdst = 0;
    return &parts;
}

// Local time is UTC: AerOS has no time zones
struct tm* localtime (const time_t* when) {
    return gmtime(when);
}

// A date and time of day (UTC) as seconds since 1 January 1970: months past 12 and the like carry over
time_t mktime (struct tm* parts) {
    long year = 1900L + parts->tm_year + parts->tm_mon / 12;
    long month = parts->tm_mon % 12;
    if (month < 0) {
        month += 12;
        year--;
    }
    return days_since_1970(year, month + 1, 1) * 86400L + (long)(parts->tm_mday - 1) * 86400L +
           (long)parts->tm_hour * 3600 + (long)parts->tm_min * 60 + parts->tm_sec;
}

// The time of day to the millisecond: the seconds of the clock, and the thousandths from the timer
int gettimeofday (struct timeval* now, void* zone) {
    (void)zone;
    now->tv_sec = time(NULL);
    now->tv_usec = (long)(clkuptms() % 1000) * 1000;
    return 0;
}

// ---- files: there are none ------------------------------------------------------------------------

struct js_file {
    int unused;
};

static struct js_file no_file;
FILE* stderr = &no_file;

// mujs can load a script from a file; here nothing can be opened, so it never does
FILE* fopen (const char* path, const char* mode) {
    (void)path;
    (void)mode;
    return NULL;
}

// (nothing is ever open)
int fclose (FILE* file) {
    (void)file;
    return -1;
}

// (nothing is ever open)
int fseek (FILE* file, long offset, int origin) {
    (void)file;
    (void)offset;
    (void)origin;
    return -1;
}

// (nothing is ever open)
long ftell (FILE* file) {
    (void)file;
    return -1;
}

// (nothing is ever open)
size_t fread (void* buffer, size_t size, size_t count, FILE* file) {
    (void)buffer;
    (void)size;
    (void)count;
    (void)file;
    return 0;
}

// mujs's own messages to "stderr" (an error nobody caught) go to the console
int fputs (const char* text, FILE* file) {
    (void)file;
    return prtf("%s", text);
}

// (the same, a character at a time)
int fputc (int c, FILE* file) {
    (void)file;
    return putchar(c);
}

// mujs calls this if an error is thrown when nothing is there to catch it, which its own code makes sure
// can't happen: if it does, the engine is broken, and there is nothing to carry on with
void abort (void) {
    prtf("The JavaScript engine failed in a way it can't carry on from.\n");
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

// ---- numbers as text: what toFixed, toExponential and toPrecision need ------------------------------
//
// mujs prints a number with C's "%.*f", "%.*e" and "%.*g". AerOS's printing has no decimals, so these are
// done here, in the FPU's 80 bit numbers (a "long double": 64 digits' worth of bits, where a double has 53), so
// that a number scaled by a power of ten and rounded is right to the last digit for the sizes pages use

// 10 to the power n (n from 0 up), in 80 bit numbers
static long double power_of_ten (int n) {
    long double result = 1.0L;
    for (int i = 0; i < n; i++) {
        result *= 10.0L;
    }
    return result;
}

// The nearest whole number to x, halves to the even one: the FPU's own rounding (frndint)
static long double round_even (long double x) {
    __asm__ ("frndint" : "+t"(x));
    return x;
}

// The digits of a whole number, as text (no sign), at least `least` of them (with 0s in front). Returns how many
static int whole_digits (unsigned long long n, int least, char* out) {
    char reversed[24];
    int count = 0;
    do {
        reversed[count++] = (char)('0' + (int)(n % 10));
        n /= 10;
    } while (n != 0);
    int length = 0;
    for (int pad = count; pad < least; pad++) {
        out[length++] = '0';
    }
    while (count > 0) {
        out[length++] = reversed[--count];
    }
    out[length] = '\0';
    return length;
}

// A number with a fixed number of decimals: 12.5 with 2 is "12.50"
static void format_fixed (char* out, int places, double x) {
    bool negative = x < 0;
    long double scaled = round_even((negative ? -(long double)x : (long double)x) * power_of_ten(places));
    char digits[64];
    if (scaled < 1.8e19L) {
        whole_digits((unsigned long long)scaled, places + 1, digits);
    } else {
        // more than fits in 64 bits: the top as one number and the bottom 18 digits as another
        long double top = round_even(scaled / 1e18L - 0.5L);
        unsigned long long bottom = (unsigned long long)(scaled - top * 1e18L);
        int used = whole_digits((unsigned long long)top, 1, digits);
        whole_digits(bottom, 18, digits + used);
    }
    int length = (int)slen(digits);
    int at = 0;
    if (negative) {
        out[at++] = '-';
    }
    for (int i = 0; i < length; i++) {
        if (i == length - places && places > 0) {
            out[at++] = '.';
        }
        out[at++] = digits[i];
    }
    out[at] = '\0';
}

// A number as one digit, a point, `places` more digits and an exponent: 12345 with 2 is "1.23e+4"
static void format_exponent (char* out, int places, double x) {
    bool negative = x < 0;
    long double size = negative ? -(long double)x : (long double)x;
    int exponent = 0;
    if (size != 0) {
        // the power of ten it is just under, worked out from the logarithm, and put right if that was a digit out
        exponent = (int)floor(log((double)size) / 2.302585092994046);
        while (size < power_of_ten(exponent < 0 ? 0 : exponent) / (exponent < 0 ? power_of_ten(-exponent) : 1.0L)) {
            exponent--;
        }
        while (size >= power_of_ten(exponent < 0 ? 0 : exponent) * 10.0L / (exponent < 0 ? power_of_ten(-exponent) : 1.0L)) {
            exponent++;
        }
    }
    long double scaled = size;
    int shift = places - exponent;
    if (shift >= 0) {
        scaled *= power_of_ten(shift);
    } else {
        scaled /= power_of_ten(-shift);
    }
    scaled = round_even(scaled);
    // (rounded up to one more digit: 9.99 to 2 places is 10.0, which is 1.00 with the exponent one more)
    if (scaled >= power_of_ten(places + 1)) {
        scaled = round_even(scaled / 10.0L);
        exponent++;
    }
    char digits[32];
    whole_digits((unsigned long long)scaled, places + 1, digits);
    int at = 0;
    if (negative) {
        out[at++] = '-';
    }
    out[at++] = digits[0];
    if (places > 0) {
        out[at++] = '.';
        for (int i = 1; i <= places; i++) {
            out[at++] = digits[i];
        }
    }
    sfmt(out + at, 16, "e%c%d", exponent < 0 ? '-' : '+', exponent < 0 ? -exponent : exponent);
}

// A number in the shorter of the two ways, with this many digits in all, and no 0s at the end, like C's "%g"
static void format_general (char* out, int digits, double x) {
    if (digits < 1) {
        digits = 1;
    }
    if (x == 0) {
        scpy(out, "0", 8);
        return;
    }
    char shown[64];
    format_exponent(shown, digits - 1, x);
    char* e = strchr(shown, 'e');
    int exponent = atoi(e + 1);
    if (exponent < -4 || exponent >= digits) {
        // the exponent way, without the 0s in front of the e
        char* end = e;
        while (end > shown && end[-1] == '0') {
            end--;
        }
        if (end > shown && end[-1] == '.') {
            end--;
        }
        scpy(out, shown, (size_t)(end - shown) + 1);
        scat(out, e, 16);
        return;
    }
    format_fixed(out, digits - 1 - exponent, x);
    if (strchr(out, '.') != NULL) {
        size_t length = slen(out);
        while (out[length - 1] == '0') {
            out[--length] = '\0';
        }
        if (out[length - 1] == '.') {
            out[length - 1] = '\0';
        }
    }
}

// sprintf for mujs (see the shim's stdio.h): "%.*f", "%.*e" and "%.*g" with a number of digits and a number, which AerOS's
// own printing can't do, and anything else as AerOS's does
int jse_sprintf (char* buffer, const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    int length;
    if (format[0] == '%' && format[1] == '.' && format[2] == '*' && format[4] == '\0' &&
        (format[3] == 'f' || format[3] == 'e' || format[3] == 'g')) {
        int digits = va_arg(arguments, int);
        double number = va_arg(arguments, double);
        if (format[3] == 'f') {
            format_fixed(buffer, digits, number);
        } else if (format[3] == 'e') {
            format_exponent(buffer, digits, number);
        } else {
            format_general(buffer, digits, number);
        }
        length = (int)slen(buffer);
    } else if (scmp(format, "e%+d") == 0) {
        // the exponent after the e, always with its sign (AerOS's printing has no "+" flag)
        int exponent = va_arg(arguments, int);
        length = sfmt(buffer, 16, "e%c%d", exponent < 0 ? '-' : '+', exponent < 0 ? -exponent : exponent);
    } else {
        length = vsprintf(buffer, format, arguments);
    }
    va_end(arguments);
    return length;
}

// ---- memory: counted ----------------------------------------------------------------------------

// every piece of memory has this much before it: its size, kept, with room to keep the pieces 16 byte aligned
#define HEADER 16

typedef struct {
    size_t used;       // bytes in use, headers included
} jse_memory_t;

// mujs's way of asking for memory: ptr is what it has (NULL for nothing), size what it wants (0 to give it
// back), and the answer is the new place, or NULL if it can't be had (a script that wants more than JSE_MEMORY_MAX bytes)
static void* jse_alloc (void* context, void* ptr, int size) {
    jse_memory_t* memory = context;
    size_t old_size = 0;
    char* old_block = NULL;
    if (ptr != NULL) {
        old_block = (char*)ptr - HEADER;
        old_size = *(size_t*)old_block;
    }
    if (size <= 0) {
        if (old_block != NULL) {
            memory->used -= old_size + HEADER;
            free(old_block);
        }
        return NULL;
    }
    size_t grown = memory->used - (old_block != NULL ? old_size + HEADER : 0) + (size_t)size + HEADER;
    if (grown > JSE_MEMORY_MAX) {
        return NULL;
    }
    char* block = realloc(old_block, (size_t)size + HEADER);
    if (block == NULL) {
        return NULL;
    }
    memory->used = grown;
    *(size_t*)block = (size_t)size;
    return block + HEADER;
}

// ---- the script's world --------------------------------------------------------------------------

// console.log(...): print what it is given, separated by spaces, and a new line
static void console_log (js_State* J) {
    int count = js_gettop(J);
    for (int i = 1; i < count; i++) {
        prtf("%s%s", i > 1 ? " " : "", js_tostring(J, i));
    }
    prtf("\n");
    js_pushundefined(J);
}

// A new engine with what a script has: JavaScript itself, and console.log
static js_State* new_engine (jse_memory_t* memory) {
    js_State* J = js_newstate(jse_alloc, memory, 0);
    if (J == NULL) {
        return NULL;
    }
    // (a script may only run so many instructions: one that never ends is stopped with an error)
    js_setlimit(J, JSE_STEPS_MAX, 0);
    js_newobject(J);
    js_newcfunction(J, console_log, "log", 0);
    js_setproperty(J, -2, "log");
    js_setglobal(J, "console");
    return J;
}

// ---- what js.h offers -----------------------------------------------------------------------------

// run JavaScript, and say what it came to (see js.h)
bool jse_eval (const char* source, char* out, size_t size) {
    jse_memory_t memory = { 0 };
    js_State* J = new_engine(&memory);
    if (J == NULL) {
        scpy(out, "JavaScript couldn't start: not enough memory", size);
        return false;
    }
    // An expression gives an answer ("1 + 2" is 3): so it is first tried as the value of a function,
    // "return (1 + 2)". If that isn't JavaScript (it has statements, "var a = 1; a"), it is run as it is,
    // and the answer is undefined (a script that wants to answer wraps itself in a function: (function () { ... })())
    size_t length = slen(source);
    char* wrapped = malloc(length + 16);
    bool loaded = false;
    if (wrapped != NULL) {
        sfmt(wrapped, length + 16, "return (%s\n);", source);
        loaded = js_ploadstring(J, "[script]", wrapped) == 0;
        free(wrapped);
        if (!loaded) {
            js_pop(J, 1);   // the error: that is not how it was meant
        }
    }
    if (!loaded) {
        loaded = js_ploadstring(J, "[script]", source) == 0;
    }
    bool ran = false;
    if (loaded) {
        js_pushundefined(J);
        ran = js_pcall(J, 0) == 0;
    }
    scpy(out, js_tostring(J, -1), size);
    js_freestate(J);
    return ran;
}
