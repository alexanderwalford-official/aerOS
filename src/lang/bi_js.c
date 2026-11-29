/*
    bi_js.c
    AerLang's built-in for JavaScript: jsrun(source), which runs a piece of JavaScript (sys/js.h:
    the engine is mujs, ES5, held to a memory and an instruction limit) and gives back what it came to.

    How a built-in works, and how to add one, is at the top of builtins.h.
*/

#include "builtins.h"
#include "../sys/js.h"
#include "../lib/aer_string.h"

// the longest answer jsrun gives back (what an error says, or the last expression as text)
#define ANSWER_MAX 4096

// jsrun(source): run JavaScript and give back what its last expression came to, as text (3 for "1 + 2"), or what went wrong
// ("ReferenceError: x is not defined"). It has no files and no network, and it is stopped if it
// uses too much memory or runs too long. console.log prints. Each run is a new engine
value_t bi_jsrun (int argc, value_t* argv, int line) {
    (void)argc;
    const char* source = str_arg(argv, 0, line, "jsrun")->data.chars;
    char* answer = aer_alloc(ANSWER_MAX);
    jse_eval(source, answer, ANSWER_MAX);
    value_t result = aer_string(answer, (uint32_t)slen(answer));
    aer_free(answer);
    return result;
}
