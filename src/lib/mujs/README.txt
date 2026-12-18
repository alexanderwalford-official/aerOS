mujs 1.3.11 (https://mujs.com, Artifex Software, ISC licence: see LICENSE), as used by AerOS's JavaScript
(sys/js.c).

All of its C files and headers except main.c (a command line), pp.c (a pretty printer) and one.c (all the others
in one), unchanged. Its C library is lib/shim's and AerOS's own (lib/aer_*.c, lib/aer_math.c for the maths, sys/js.c
for the clock and the memory), and the Makefile makes its limits fit the kernel's stack: JS_STACKSIZE, JS_ENVLIMIT
and JS_ASTLIMIT (see the Makefile). To update it, copy the same files over.
