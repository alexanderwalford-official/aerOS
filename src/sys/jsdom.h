/*
    jsdom.h - JavaScript for a web page: the page's tree (sys/dom.h) as the document its scripts work on

    sys/js.h runs a script by itself. This is a page's engine: one that stays, with the page's document, window,
    events and timers, and runs the page's scripts one after the other in it, so a script sees what the one before
    it did. The engine is mujs; the document is written in JavaScript (sys/dom_api.js, built in, and run when the
    engine starts) on top of a few C functions that read and change the tree (jsdom.c).

        jsdom_open("http://site/page.html", 1000, 700)    an engine for the page now loaded with domload()
        jsdom_exec(script, "page.html", node, ...)         run a script (an error is said, and the next one still runs)
        jsdom_fire(node, "click", NULL)                    an event, as if the person did it: true if no script stopped it
        jsdom_tick()                                       run the timers that are due
        jsdom_take_request(&request)                       what the page asked of the browser (to go to an address...)

    The page's scripts have no files and no way to AerLang. They can fetch pages (fetch, XMLHttpRequest) from sites the
    firewall allows, and what they change is the page's tree: the browser reads the page from it again (domread) when
    dom_version() has changed. Every run is held to the memory and instruction limits of js.h. As js.h says, AerOS has no
    memory protection, so only a page's scripts that a person has switched on should run.
*/
#ifndef JSDOM_H
#define JSDOM_H

#include <stdbool.h>
#include <stddef.h>

// Start the engine for the page in the tree (closing any before it). address is where the page came from; width and
// height the size of the window it is shown in. False if there is no tree or no memory
bool jsdom_open (const char* address, int width, int height);

// Stop the engine and give its memory back
void jsdom_close (void);

// Is there an engine?
bool jsdom_is_open (void);

// Run a script. name is what to call it in messages, script the number of the <script> element it is in (0 if none: the
// document's currentScript). True if it ran to its end; if not, error says what went wrong (the page goes on)
bool jsdom_exec (const char* source, const char* name, int script, char* error, size_t size);

// Work out an expression in the page (its answer as text, like sys/js.h's jse_eval does for a script on its own: an expression gives its
// value, and a mistake gives the error's words). True if it worked
bool jsdom_eval (const char* expression, char* out, size_t size);

// The page's scripts have all run: it is "interactive" and then "complete", with DOMContentLoaded and load done
void jsdom_ready (void);

// Do an event to a node (and so to the ones it is in, as a click on a word in a link is also on the link): its type
// ("click", "submit", "keydown"...) and, if there are any, its settings as a JSON object ({"key":"a"}). False if a script
// said not to do what the event would have done (preventDefault)
bool jsdom_fire (int node, const char* type, const char* settings);

// Run the timers (setTimeout, setInterval) that are due, then give back how many milliseconds it is to the next, or -1 if there are none
int jsdom_tick (void);

// What a page has asked of the browser, one at a time: "navigate" (an address to go to), "submit" (a form's node number), "blocked" (a site and
// port its script needed that the firewall blocked) and "log" (a line for the console, its level and the words). The
// strings are malloc'd: free them
typedef struct {
    char kind[12];
    char* first;
    char* second;
} jsdom_request_t;
bool jsdom_take_request (jsdom_request_t* request);

// Tell the page a form's box has been changed by the person: its value and whether it is ticked (value NULL for no change)
void jsdom_sync_field (int node, const char* value, int ticked);

#endif /* JSDOM_H */
