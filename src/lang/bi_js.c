/*
    bi_js.c
    AerLang's built-ins for JavaScript:

        jsrun(source)       run a piece of JavaScript by itself (sys/js.h: the engine is mujs, ES5, held to a memory
                            and an instruction limit) and give back what it came to

    and the ones for the scripts of a web page (sys/jsdom.h), which share one engine that stays open, and work on the
    page's tree (domload, in bi_dom.c):

        jsopen(address)             start the engine for the page in the tree
        jsscripts()                 the page's <script>s, to run in order
        jsexec(source, name, node)  run one of them (or any script): "" if it ran, or what went wrong
        jsready()                   they have all run: DOMContentLoaded and load
        jsfire(node, type)          do an event (a click...) to a node: true unless a script stopped what it would do
        jstick()                    run the timers that are due
        jspending()                 what the scripts asked for: addresses to go to, forms to send, console lines
        jssync(node, value, ticked) the person typed in a box or ticked it: the page's tree has it
        jseval(expression)          what an expression comes to in the page, as text (to look at what scripts did)
        jsclose()                   stop

    How a built-in works, and how to add one, is at the top of builtins.h.
*/

#include "builtins.h"
#include "../sys/js.h"
#include "../sys/jsdom.h"
#include "../sys/dom.h"
#include "../lib/aer_string.h"
#include "../lib/aer_stdlib.h"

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

// A string value
static value_t text_value (const char* text) {
    return aer_string(text, (uint32_t)slen(text));
}

// jsopen(address, width, height): start the engine for the page now in the tree (domload), which came from address. Scripts
// can then change the tree. width and height are the window's size (1000 and 700 if not given). True if it started
value_t bi_jsopen (int argc, value_t* argv, int line) {
    const char* address = str_arg(argv, 0, line, "jsopen")->data.chars;
    int width = argc > 1 ? int_arg(argv, 1, line, "jsopen") : 1000;
    int height = argc > 2 ? int_arg(argv, 2, line, "jsopen") : 700;
    return aer_bool(jsdom_open(address, width, height));
}

// what jsscripts gathers
typedef struct {
    value_t list;
} scripts_t;

// Is this the kind of script that is JavaScript we can run (not a module, or data a page keeps in a script element)?
static bool is_javascript (const dom_node_t* script) {
    const char* type = dom_attr(script, "type");
    if (type == NULL || type[0] == '\0') {
        return true;
    }
    static const char* const KINDS[] = { "text/javascript", "application/javascript", "text/ecmascript", "application/ecmascript",
                                         "text/jscript", "application/x-javascript", "text/x-javascript", "text/livescript" };
    for (size_t i = 0; i < sizeof(KINDS) / sizeof(KINDS[0]); i++) {
        if (strcasecmp(type, KINDS[i]) == 0) {
            return true;
        }
    }
    return false;
}

// Called for each <script> of the page: put it in the list, if it is JavaScript
static bool on_script (dom_node_t* element, void* context) {
    scripts_t* scripts = context;
    if (!is_javascript(element)) {
        return true;
    }
    const char* src = dom_attr(element, "src");
    value_t entry = aer_list(5);
    aer_list_push(entry.as.obj, aer_int(element->id));
    aer_list_push(entry.as.obj, src != NULL && src[0] != '\0' ? text_value(src) : aer_nil());
    char* text = src != NULL && src[0] != '\0' ? NULL : dom_text_content(element);
    aer_list_push(entry.as.obj, text_value(text != NULL ? text : ""));
    free(text);
    aer_list_push(entry.as.obj, aer_bool(dom_attr(element, "defer") != NULL));
    aer_list_push(entry.as.obj, aer_bool(dom_attr(element, "async") != NULL));
    aer_list_push(scripts->list.as.obj, entry);
    return true;
}

// jsscripts(): the page's <script> elements that are JavaScript, in the order of the page, each as [node, address (nil if
// the script is written in the page), its text (if it is), defer?, async?]. The addresses are as the page gave them
value_t bi_jsscripts (int argc, value_t* argv, int line) {
    (void)argc;
    (void)argv;
    (void)line;
    scripts_t scripts = { aer_list(8) };
    dom_query(dom_root(), "script", on_script, &scripts);
    return scripts.list;
}

// jsexec(source, name, node): run a script in the page: name is what to call it in messages, and node the number of its <script>
// element, if it has one. "" if it ran, or what went wrong (the page goes on either way)
value_t bi_jsexec (int argc, value_t* argv, int line) {
    const char* source = str_arg(argv, 0, line, "jsexec")->data.chars;
    const char* name = argc > 1 ? str_arg(argv, 1, line, "jsexec")->data.chars : "script";
    int node = argc > 2 ? int_arg(argv, 2, line, "jsexec") : 0;
    char error[512];
    jsdom_exec(source, name, node, error, sizeof(error));
    return text_value(error);
}

// jseval(expression): what an expression comes to in the page, as text, or the error (to look at what scripts did)
value_t bi_jseval (int argc, value_t* argv, int line) {
    (void)argc;
    const char* expression = str_arg(argv, 0, line, "jseval")->data.chars;
    char* answer = aer_alloc(ANSWER_MAX);
    jsdom_eval(expression, answer, ANSWER_MAX);
    value_t result = text_value(answer);
    aer_free(answer);
    return result;
}

// jsfire(node, type, settings): do an event ("click", "keydown", "submit"...) to the node with this number (0 for the window), and so
// to what it is in, as if the person did it. settings is more about it as a JSON object ({"key":"a"}). True unless a script
// said not to do what the event would have done
value_t bi_jsfire (int argc, value_t* argv, int line) {
    int node = int_arg(argv, 0, line, "jsfire");
    const char* type = str_arg(argv, 1, line, "jsfire")->data.chars;
    const char* settings = argc > 2 ? str_arg(argv, 2, line, "jsfire")->data.chars : NULL;
    return aer_bool(jsdom_fire(node, type, settings));
}

// jstick(): run the page's timers that are due. Gives back how many milliseconds it is to the next, or -1 if there are none
value_t bi_jstick (int argc, value_t* argv, int line) {
    (void)argc;
    (void)argv;
    (void)line;
    return aer_int(jsdom_tick());
}

// jsready(): the page's scripts have all run: the page is complete, and DOMContentLoaded and load are done
value_t bi_jsready (int argc, value_t* argv, int line) {
    (void)argc;
    (void)argv;
    (void)line;
    jsdom_ready();
    return aer_nil();
}

// jspending(): what the page's scripts have asked for since the last time, each as [kind, first, second]: ["navigate", address, ""]
// to go somewhere, ["submit", form node, ""] to send a form, ["history", "-1", ""] to go back, ["blocked", site, port] for a site they
// needed that the firewall blocks, and ["log", level, words] for the console ("log", "warn", "error" or "alert")
value_t bi_jspending (int argc, value_t* argv, int line) {
    (void)argc;
    (void)argv;
    (void)line;
    value_t list = aer_list(4);
    jsdom_request_t request;
    while (jsdom_take_request(&request)) {
        value_t entry = aer_list(3);
        aer_list_push(entry.as.obj, text_value(request.kind));
        aer_list_push(entry.as.obj, text_value(request.first));
        aer_list_push(entry.as.obj, text_value(request.second));
        aer_list_push(list.as.obj, entry);
        free(request.first);
        free(request.second);
    }
    return list;
}

// jssync(node, value, ticked): the person typed in a box (or chose in a menu) or ticked it: the page's tree has it, so scripts see it.
// value is nil for no change, ticked true, false, or nil for no change
value_t bi_jssync (int argc, value_t* argv, int line) {
    (void)argc;
    int node = int_arg(argv, 0, line, "jssync");
    const char* value = argv[1].type == V_NIL ? NULL : str_arg(argv, 1, line, "jssync")->data.chars;
    int ticked = argv[2].type == V_NIL ? -1 : (aer_truthy(argv[2]) ? 1 : 0);
    jsdom_sync_field(node, value, ticked);
    return aer_nil();
}

// jsclose(): stop the page's scripts
value_t bi_jsclose (int argc, value_t* argv, int line) {
    (void)argc;
    (void)argv;
    (void)line;
    jsdom_close();
    return aer_nil();
}
