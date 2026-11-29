/*
    jsdom.c - JavaScript for a web page (see jsdom.h)

    The page's engine is mujs (see sys/js.c) with the document written in JavaScript: sys/dom_api.js, linked into the
    kernel as data, makes document, window, events, timers, fetch and the rest out of a few plain functions here that
    read and change the tree (sys/dom.h). They are all on one object, __d, that only that file uses, and a node is a
    number (its id; 0 is "no node"). So the C is small, and what a page's scripts see is written where it can be read.

    What a page asks of the browser (go to an address, send a form, a line for the console) is put in a queue that
    the browser takes from after each thing it runs (jsdom_take_request).
*/

#include "jsdom.h"
#include "js.h"
#include "dom.h"
#include "http.h"
#include "net.h"
#include "sys_clck.h"
#include "../lib/aer_string.h"
#include "../lib/aer_stdlib.h"
#include "../lib/aer_stdio.h"
#include "../lib/mujs/mujs.h"

// the JavaScript of the document, linked in by the Makefile
extern const char _binary_sys_dom_api_js_start[], _binary_sys_dom_api_js_end[];

#define REQUESTS_MAX 64          // what a page may have asked, not yet taken (the rest are dropped)

static js_State* J;
static jse_memory_t memory;
static jsdom_request_t requests[REQUESTS_MAX];
static int request_count;

// ---- what the page asks for ----------------------------------------------------------------------

// Put a request in the queue (copies the words)
static void ask (const char* kind, const char* first, const char* second) {
    if (request_count >= REQUESTS_MAX) {
        return;
    }
    jsdom_request_t* request = &requests[request_count];
    scpy(request->kind, kind, sizeof(request->kind));
    size_t first_length = slen(first);
    size_t second_length = slen(second);
    request->first = malloc(first_length + 1);
    request->second = malloc(second_length + 1);
    if (request->first == NULL || request->second == NULL) {
        free(request->first);
        free(request->second);
        return;
    }
    memcpy(request->first, first, first_length + 1);
    memcpy(request->second, second, second_length + 1);
    request_count++;
}

// The next request, if there is one
bool jsdom_take_request (jsdom_request_t* out) {
    if (request_count == 0) {
        return false;
    }
    *out = requests[0];
    request_count--;
    memmove(&requests[0], &requests[1], sizeof(jsdom_request_t) * (size_t)request_count);
    return true;
}

// Forget the requests that are left
static void drop_requests (void) {
    for (int i = 0; i < request_count; i++) {
        free(requests[i].first);
        free(requests[i].second);
    }
    request_count = 0;
}

// ---- the functions on __d ------------------------------------------------------------------------

// The node a function was given (its number is argument i)
static dom_node_t* node_arg (js_State* state, int i) {
    return dom_node_by_id(js_tointeger(state, i));
}

// Say a node, as its number (0 for none)
static void push_node (js_State* state, const dom_node_t* node) {
    js_pushnumber(state, node != NULL ? node->id : 0);
}

// parent(node): the node's parent (0 if it hasn't one)
static void d_parent (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_node(state, n != NULL ? n->parent : NULL);
}

// first(node): its first child
static void d_first (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_node(state, n != NULL ? n->first : NULL);
}

// last(node): its last child
static void d_last (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_node(state, n != NULL ? n->last : NULL);
}

// next(node): the sibling after it
static void d_next (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_node(state, n != NULL ? n->next : NULL);
}

// prev(node): the sibling before it
static void d_prev (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_node(state, n != NULL ? n->prev : NULL);
}

// type(node): 1 for an element, 3 for text, 9 for the document, 0 for nothing
static void d_type (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    if (n == NULL) {
        js_pushnumber(state, 0);
    } else if (n->kind == DOM_TEXT) {
        js_pushnumber(state, 3);
    } else {
        js_pushnumber(state, n->name[0] == '#' ? 9 : 1);
    }
}

// tag(node): an element's name in small letters
static void d_tag (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    js_pushstring(state, n != NULL && n->kind == DOM_ELEMENT ? n->name : "");
}

// Say a malloc'd string (and free it)
static void push_owned (js_State* state, char* text) {
    js_pushstring(state, text != NULL ? text : "");
    free(text);
}

// text(node): a text node's characters
static void d_text (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_owned(state, n != NULL && n->kind == DOM_TEXT ? dom_text_of(n) : NULL);
}

// settext(node, characters): the characters of a text node
static void d_settext (js_State* state) {
    dom_set_text(node_arg(state, 1), js_tostring(state, 2));
    js_pushundefined(state);
}

// attr(node, name): the setting, or null
static void d_attr (js_State* state) {
    const char* value = dom_attr(node_arg(state, 1), js_tostring(state, 2));
    if (value == NULL) {
        js_pushnull(state);
    } else {
        js_pushstring(state, value);
    }
}

// setattr(node, name, value): give an element a setting, or change it
static void d_setattr (js_State* state) {
    dom_set_attr(node_arg(state, 1), js_tostring(state, 2), js_tostring(state, 3));
    js_pushundefined(state);
}

// rmattr(node, name): take a setting away
static void d_rmattr (js_State* state) {
    dom_remove_attr(node_arg(state, 1), js_tostring(state, 2));
    js_pushundefined(state);
}

// attrs(node): the names of its settings
static void d_attrs (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    js_newarray(state);
    int count = 0;
    for (const dom_attr_t* a = n != NULL && n->kind == DOM_ELEMENT ? n->attrs : NULL; a != NULL; a = a->next) {
        js_pushstring(state, a->name);
        js_setindex(state, -2, count++);
    }
}

// create(name): a new element, in no place yet (its number)
static void d_create (js_State* state) {
    push_node(state, dom_create_element(js_tostring(state, 1)));
}

// createtext(characters): new text, in no place yet (its number)
static void d_createtext (js_State* state) {
    push_node(state, dom_create_plain_text(js_tostring(state, 1)));
}

// insert(parent, child, before): true if it could be done (before 0: last)
static void d_insert (js_State* state) {
    js_pushboolean(state, dom_insert_before(node_arg(state, 1), node_arg(state, 2), node_arg(state, 3)));
}

// remove(node): take a node out of its parent
static void d_remove (js_State* state) {
    dom_remove(node_arg(state, 1));
    js_pushundefined(state);
}

// clone(node, deep): a copy of a node, and what is in it if deep (its number)
static void d_clone (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_node(state, n != NULL ? dom_clone(n, js_toboolean(state, 2)) : NULL);
}

// inner(node): the HTML of what is in a node
static void d_inner (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_owned(state, n != NULL ? dom_to_html(n, false) : NULL);
}

// outer(node): the HTML of the node itself
static void d_outer (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_owned(state, n != NULL ? dom_to_html(n, true) : NULL);
}

// setinner(node, html): what is in a node becomes this HTML
static void d_setinner (js_State* state) {
    const char* html = js_tostring(state, 2);
    js_pushboolean(state, dom_parse_into(node_arg(state, 1), html, slen(html)));
}

// textcontent(node): the characters of the text under a node
static void d_textcontent (js_State* state) {
    const dom_node_t* n = node_arg(state, 1);
    push_owned(state, n != NULL ? dom_text_content(n) : NULL);
}

// settextcontent(node, characters): what is in a node becomes this text
static void d_settextcontent (js_State* state) {
    js_pushboolean(state, dom_set_text_content(node_arg(state, 1), js_tostring(state, 2)));
}

// what a search puts its answers in
typedef struct {
    js_State* state;
    bool all;
    int count;
    int first;
} found_t;

// Called for each element a search finds: say it, and go on if all are wanted
static bool on_found (dom_node_t* element, void* context) {
    found_t* found = context;
    if (found->all) {
        js_pushnumber(found->state, element->id);
        js_setindex(found->state, -2, found->count);
    } else {
        found->first = element->id;
    }
    found->count++;
    return found->all;
}

// query(root, selector, all): the elements under root that match: a list of their numbers, or only the first (0 if none)
static void d_query (js_State* state) {
    found_t found = { state, js_toboolean(state, 3), 0, 0 };
    if (found.all) {
        js_newarray(state);
    }
    dom_query(node_arg(state, 1), js_tostring(state, 2), on_found, &found);
    if (!found.all) {
        js_pushnumber(state, found.first);
    }
}

// matches(node, selector): does the element match the selector?
static void d_matches (js_State* state) {
    js_pushboolean(state, dom_matches(node_arg(state, 1), js_tostring(state, 2)));
}

// now(): milliseconds since AerOS started
static void d_now (js_State* state) {
    js_pushnumber(state, (double)clkuptms());
}

// log(level, words): a line for the console
static void d_log (js_State* state) {
    ask("log", js_tostring(state, 1), js_tostring(state, 2));
    js_pushundefined(state);
}

// request(kind, a, b): something for the browser to do: "navigate" an address, or "submit" a form
static void d_request (js_State* state) {
    ask(js_tostring(state, 1), js_tostring(state, 2), js_tostring(state, 3));
    js_pushundefined(state);
}

// get(address): fetch a page, as [answer, status, body, type, words]. answer is 0 if one came (whatever the status), or
// the number of what went wrong (a site the firewall blocks is asked for in a "blocked" request)
static void d_get (js_State* state) {
    http_response_t response;
    memset(&response, 0, sizeof(response));
    int result = http_get(js_tostring(state, 1), &response);
    if (result == NET_ERR_BLOCKED) {
        char port[8];
        sfmt(port, sizeof(port), "%u", (unsigned int)response.port);
        ask("blocked", response.host, port);
    }
    js_newarray(state);
    js_pushnumber(state, result == NET_OK ? 0 : result);
    js_setindex(state, -2, 0);
    js_pushnumber(state, response.status);
    js_setindex(state, -2, 1);
    js_pushlstring(state, response.body != NULL ? response.body : "", response.body != NULL ? (int)response.length : 0);
    js_setindex(state, -2, 2);
    js_pushstring(state, response.content_type);
    js_setindex(state, -2, 3);
    js_pushstring(state, result == NET_OK ? response.reason : http_strerror(result));
    js_setindex(state, -2, 4);
    http_free(&response);
}

// byid(name): the element whose id this is, or 0
static void d_byid (js_State* state) {
    const char* wanted = js_tostring(state, 1);
    const dom_node_t* node = dom_root();
    int answer = 0;
    while (node != NULL && answer == 0) {
        if (node->kind == DOM_ELEMENT) {
            const char* id = dom_attr(node, "id");
            if (id != NULL && scmp(id, wanted) == 0) {
                answer = node->id;
                break;
            }
            if (node->first != NULL) {
                node = node->first;
                continue;
            }
        }
        while (node != NULL && node->next == NULL) {
            node = node->parent;
        }
        if (node != NULL) {
            node = node->next;
        }
    }
    js_pushnumber(state, answer);
}

// ---- starting and running -------------------------------------------------------------------------

// A script may only run so many instructions: counted again from here, each time something is run
static void arm (void) {
    js_setlimit(J, JSE_STEPS_MAX, 0);
}

// A message about a mistake in a script, from what is on top of the engine's stack: kept in out
static void say_error (char* out, size_t size) {
    scpy(out, js_tostring(J, -1), size);
}

// Run what the page does after anything runs: its promises that are ready
static void after (void) {
    js_getglobal(J, "__after");
    if (!js_iscallable(J, -1)) {
        js_pop(J, 1);
        return;
    }
    js_pushundefined(J);
    arm();
    if (js_pcall(J, 0) != 0) {
        ask("log", "error", js_tostring(J, -1));
    }
    js_pop(J, 1);
}

// Put a function on the __d object (on top of the stack)
static void add (const char* name, js_CFunction function, int arguments) {
    js_newcfunction(J, function, name, arguments);
    js_setproperty(J, -2, name);
}

// Stop the engine
void jsdom_close (void) {
    if (J != NULL) {
        js_freestate(J);
        J = NULL;
    }
    drop_requests();
}

// Is there an engine?
bool jsdom_is_open (void) {
    return J != NULL;
}

// The engine couldn't start: stop it, and say why (the words are on the engine's stack, so they are kept first)
static void fail_start (const char* words) {
    char kept[300];
    scpy(kept, words, sizeof(kept));
    jsdom_close();
    ask("log", "error", kept);
}

// Start the engine for the page
bool jsdom_open (const char* address, int width, int height) {
    jsdom_close();
    if (dom_root() == NULL) {
        return false;
    }
    memory.used = 0;
    J = js_newstate(jse_alloc, &memory, 0);
    if (J == NULL) {
        return false;
    }
    arm();
    js_newobject(J);
    add("parent", d_parent, 1);
    add("first", d_first, 1);
    add("last", d_last, 1);
    add("next", d_next, 1);
    add("prev", d_prev, 1);
    add("type", d_type, 1);
    add("tag", d_tag, 1);
    add("text", d_text, 1);
    add("settext", d_settext, 2);
    add("attr", d_attr, 2);
    add("setattr", d_setattr, 3);
    add("rmattr", d_rmattr, 2);
    add("attrs", d_attrs, 1);
    add("create", d_create, 1);
    add("createtext", d_createtext, 1);
    add("insert", d_insert, 3);
    add("remove", d_remove, 1);
    add("clone", d_clone, 2);
    add("inner", d_inner, 1);
    add("outer", d_outer, 1);
    add("setinner", d_setinner, 2);
    add("textcontent", d_textcontent, 1);
    add("settextcontent", d_settextcontent, 2);
    add("query", d_query, 3);
    add("matches", d_matches, 2);
    add("byid", d_byid, 1);
    add("now", d_now, 0);
    add("log", d_log, 2);
    add("request", d_request, 3);
    add("get", d_get, 1);
    js_setglobal(J, "__d");

    // the document's own JavaScript (a copy that ends in 0, as the engine wants)
    size_t length = (size_t)(_binary_sys_dom_api_js_end - _binary_sys_dom_api_js_start);
    char* api = malloc(length + 1);
    if (api == NULL) {
        jsdom_close();
        return false;
    }
    memcpy(api, _binary_sys_dom_api_js_start, length);
    api[length] = '\0';
    int loaded = js_ploadstring(J, "dom_api.js", api);
    free(api);
    if (loaded == 0) {
        js_pushglobal(J);
        loaded = js_pcall(J, 0);
    }
    if (loaded != 0) {
        fail_start(js_tostring(J, -1));
        return false;
    }
    js_pop(J, 1);

    // and start it for this page
    js_getglobal(J, "__init");
    js_pushundefined(J);
    js_pushstring(J, address);
    js_pushnumber(J, width);
    js_pushnumber(J, height);
    arm();
    if (js_pcall(J, 3) != 0) {
        fail_start(js_tostring(J, -1));
        return false;
    }
    js_pop(J, 1);
    return true;
}

// Run a script
bool jsdom_exec (const char* source, const char* name, int script, char* error, size_t size) {
    error[0] = '\0';
    if (J == NULL) {
        scpy(error, "no page's scripts are running", size);
        return false;
    }
    arm();
    js_pushnumber(J, script);
    js_setglobal(J, "__cur");
    if (js_ploadstring(J, name, source) != 0) {
        say_error(error, size);
        js_pop(J, 1);
        return false;
    }
    js_pushglobal(J);
    bool ran = js_pcall(J, 0) == 0;
    if (!ran) {
        say_error(error, size);
    }
    js_pop(J, 1);
    after();
    return ran;
}

// Work out an expression
bool jsdom_eval (const char* expression, char* out, size_t size) {
    if (J == NULL) {
        scpy(out, "no page's scripts are running", size);
        return false;
    }
    arm();
    size_t length = slen(expression);
    char* wrapped = malloc(length + 16);
    if (wrapped == NULL) {
        scpy(out, "not enough memory", size);
        return false;
    }
    sfmt(wrapped, length + 16, "return (%s\n);", expression);
    bool loaded = js_ploadstring(J, "[expression]", wrapped) == 0;
    free(wrapped);
    if (!loaded) {
        js_pop(J, 1);
        loaded = js_ploadstring(J, "[expression]", expression) == 0;
    }
    bool ran = false;
    if (loaded) {
        js_pushglobal(J);
        ran = js_pcall(J, 0) == 0;
    }
    scpy(out, js_tostring(J, -1), size);
    js_pop(J, 1);
    after();
    return ran;
}

// The scripts have all run
void jsdom_ready (void) {
    if (J == NULL) {
        return;
    }
    js_getglobal(J, "__ready");
    js_pushundefined(J);
    arm();
    if (js_pcall(J, 0) != 0) {
        ask("log", "error", js_tostring(J, -1));
    }
    js_pop(J, 1);
    after();
}

// An event
bool jsdom_fire (int node, const char* type, const char* settings) {
    if (J == NULL) {
        return true;
    }
    js_getglobal(J, "__fire");
    js_pushundefined(J);
    js_pushnumber(J, node);
    js_pushstring(J, type);
    js_pushstring(J, settings != NULL ? settings : "");
    arm();
    bool not_stopped = true;
    if (js_pcall(J, 3) != 0) {
        ask("log", "error", js_tostring(J, -1));
    } else {
        not_stopped = js_toboolean(J, -1) != 0;
    }
    js_pop(J, 1);
    after();
    return not_stopped;
}

// The timers that are due
int jsdom_tick (void) {
    if (J == NULL) {
        return -1;
    }
    js_getglobal(J, "__tick");
    js_pushundefined(J);
    arm();
    int next = -1;
    if (js_pcall(J, 0) != 0) {
        ask("log", "error", js_tostring(J, -1));
    } else {
        next = (int)js_tonumber(J, -1);
    }
    js_pop(J, 1);
    after();
    return next;
}

// The words with each run of spaces made one, and none at either end (a choice's words, as the browser has them)
static void collapse_spaces (char* text) {
    if (text == NULL) {
        return;
    }
    size_t to = 0;
    bool pending = false;
    for (size_t from = 0; text[from] != '\0'; from++) {
        if (text[from] == ' ' || text[from] == '\t' || text[from] == '\n' || text[from] == '\r') {
            pending = true;
            continue;
        }
        if (pending && to > 0) {
            text[to++] = ' ';
        }
        pending = false;
        text[to++] = text[from];
    }
    text[to] = '\0';
}

// The person has changed a box: the tree has what they typed
void jsdom_sync_field (int node, const char* value, int ticked) {
    dom_node_t* element = dom_node_by_id(node);
    if (element == NULL || element->kind != DOM_ELEMENT) {
        return;
    }
    if (value != NULL) {
        if (scmp(element->name, "textarea") == 0) {
            dom_set_text_content(element, value);
        } else if (scmp(element->name, "select") == 0) {
            // (the choice with this value is the one chosen)
            for (dom_node_t* child = element->first; child != NULL; child = child->next) {
                if (child->kind == DOM_ELEMENT && scmp(child->name, "option") == 0) {
                    const char* own = dom_attr(child, "value");
                    char* words = own == NULL ? dom_text_content(child) : NULL;
                    collapse_spaces(words);
                    const char* sent = own != NULL ? own : (words != NULL ? words : "");
                    if (scmp(sent, value) == 0) {
                        dom_set_attr(child, "selected", "");
                    } else {
                        dom_remove_attr(child, "selected");
                    }
                    free(words);
                }
            }
        } else {
            dom_set_attr(element, "value", value);
        }
    }
    if (ticked >= 0) {
        if (ticked) {
            dom_set_attr(element, "checked", "");
        } else {
            dom_remove_attr(element, "checked");
        }
    }
}
