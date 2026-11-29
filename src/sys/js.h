/*
    js.h - running JavaScript (the engine is mujs, in lib/mujs)

    This is only the engine, to try JavaScript out and to build a browser's scripts on: it runs a
    piece of JavaScript and says what it came to. A web page's scripts need a page to change (the
    DOM), which comes later.

        jse_eval("[1, 2, 3].map(function (n) { return n * 2 }).join('-')", out, size)   ->  "2-4-6"

    mujs is ES5 (the JavaScript of about 2011: functions, objects, arrays, closures, regular
    expressions, JSON, Date, Math; no classes, arrow functions, let or const, Promises).

    WHAT IT CAN'T HURT. Every run is a new engine, forgotten afterwards, so nothing carries over. It
    has no files, no network and no way to AerLang: a script only has JavaScript itself (and console.log).
    And it is held in: a script may use JSE_MEMORY_MAX bytes, and JSE_STEPS_MAX instructions (a loop that never
    ends is stopped with an error), and can't nest functions deeper than a limit that fits the kernel's stack.

    WHAT IT CAN. AerOS has no memory protection, so a bug in the engine that a hostile script finds is a way to
    write over the kernel. These limits don't change that. Run only what you trust until scripts in web pages
    are something a person has switched on.
*/
#ifndef JS_H
#define JS_H

#include <stdbool.h>
#include <stddef.h>

#define JSE_MEMORY_MAX (24 * 1024 * 1024)    // the most memory a script may use
#define JSE_STEPS_MAX  6000000               // the most instructions it may run (a few seconds)

// Run JavaScript and put what the last expression came to (as text), or the error, in out (cut to size). True
// if it ran, false if it failed (a mistake in it, an error it threw, or a limit it reached). console.log prints
bool jse_eval (const char* source, char* out, size_t size);

// ---- for sys/jsdom.c, whose page engine stays open and uses the same memory rules ------------------------

// what an engine has used (bytes, headers included): kept by jse_alloc, which is mujs's way of asking for memory, and
// stops at JSE_MEMORY_MAX
typedef struct {
    size_t used;
} jse_memory_t;

void* jse_alloc (void* context, void* ptr, int size);

#endif /* JS_H */
