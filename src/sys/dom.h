/*
    dom.h - a web page's HTML as a tree (the DOM), and the page read from that tree

    Two steps, kept apart on purpose:

        dom_parse(html, length)     builds the tree: elements (a name, settings, children) and text, with
                                    the usual implied end tags (<li> ends the <li> before it, <p> is ended by a
                                    <div>), void tags (<br>, <img>...) and the raw text of <script> and <style>.
                                    There is one tree at a time: parsing again replaces it
        dom_read(options, page)     walks the tree and reads from it what a browser shows: words and the
                                    things between them (the atoms that browsgui.aer's layout() lays out),
                                    the links, pictures, forms and the boxes in them. This is browsgui.aer's
                                    read_html() written in C (same atoms, same rules), so the two agree and
                                    this is much faster. dom_page_free(page) gives the page back

    The tree is also what scripts will change (the JavaScript engine, sys/js.c, gets the DOM to work on): a
    script changes the tree, and reading it again gives the page as it is now.

    Nothing here touches the network or the screen. Memory comes from the kernel heap, at most
    DOM_MEMORY_MAX for the tree and the same again for a page read from it: a page too big for that is cut
    off where it ran out (dom_parse says so by returning false).
*/
#ifndef DOM_H
#define DOM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DOM_MEMORY_MAX (16 * 1024 * 1024)   // the most memory the tree (or a page read from it) may use
#define DOM_DEPTH_MAX  256                  // how deep elements nest: deeper ones are put in beside their parent

// ---- the tree --------------------------------------------------------------------------------

typedef enum { DOM_ELEMENT, DOM_TEXT } dom_kind_t;

// one setting of an element: href="/two.html" is name "href", value "/two.html" (names in small letters,
// &...; codes in values already swapped for their characters)
typedef struct dom_attr {
    const char* name;
    const char* value;
    struct dom_attr* next;
} dom_attr_t;

// a node of the tree: an element, or some text. The root is an element called "#document"
typedef struct dom_node {
    dom_kind_t kind;
    uint8_t tag;              // an element: which tag (a number only dom.c knows, 0 for the ones it has no use for)
    bool closed;              // an element: its end tag was there (else something after it ended it, or the page did)
    const char* name;         // an element: its name in small letters ("div"). A text node: NULL
    const char* text;         // a text node: the characters, as they are in the page (&...; codes not swapped)
    dom_attr_t* attrs;        // an element's settings, in the order they came
    struct dom_node* parent;
    struct dom_node* first;   // children
    struct dom_node* last;
    struct dom_node* next;    // brothers and sisters
    struct dom_node* prev;
} dom_node_t;

// Build the tree for this HTML (bytes: it needn't end in a 0). False if the page was too big and was cut off
bool dom_parse (const char* html, size_t length);

// Make the tree for plain text instead: one piece of text, whose lines and spaces are kept as they are (what a page
// that is only text is, and the source of a page, shown as text). False if it ran out of memory
bool dom_parse_text (const char* text, size_t length);

// the root of the tree, or NULL if no page is loaded
dom_node_t* dom_root (void);

// how many nodes the tree has
int dom_node_count (void);

// an element's setting by name (small letters), or NULL if it hasn't got it
const char* dom_attr (const dom_node_t* element, const char* name);

// forget the tree and give its memory back
void dom_free (void);

// ---- the page read from the tree -------------------------------------------------------------

// what an atom is (browsgui.aer's layout() draws each in turn). Which parts of dom_atom_t each uses:
//     A_WORD    text, space (was there a space before it), size (1 or 2), bold, colour, link (number, or 0)
//     A_PAD     n (spaces a line of <pre> starts with)       A_PRE   flag (starts or ends a <pre>)
//     A_IMG     n (the picture's number), link               A_ALIGN flag (starts or ends centred text)
//     A_INDENT  n (how far in)    A_ANCHOR  text (a place a link can go to)    A_FIELD  n (the field's number)
//     A_BR, A_GAP, A_RULE, A_NL, A_BULLET, A_TAB: nothing (a line break, a blank line, a line across, a new
//     line, a bullet and a tab)
typedef enum {
    A_BR, A_PAD, A_WORD, A_GAP, A_RULE, A_NL, A_BULLET, A_PRE, A_IMG, A_TAB, A_ALIGN, A_INDENT, A_ANCHOR, A_FIELD
} dom_atom_kind_t;

typedef struct {
    uint8_t kind;             // a dom_atom_kind_t
    bool space;
    bool bold;
    bool flag;
    uint8_t size;
    int n;
    int colour;
    int link;
    const char* text;
} dom_atom_t;

typedef struct { const char* source; const char* alt; } dom_image_t;        // a picture: its address, and what it says
typedef struct { const char* action; const char* method; } dom_form_t;       // a form: where it goes, and how (small letters)
typedef struct { const char* value; const char* label; } dom_option_t;       // a choice in a select: what is sent (NULL: its label), its words

// a box or button on the page. kind is "text", "password", "area", "checkbox", "radio", "submit",
// "button", "select" or "hidden". form is the number of the form it is in, or -1. A select's choices are
// options[first_option] on, option_count of them, and picked is the one chosen
typedef struct {
    int form;
    const char* kind;
    const char* name;
    const char* value;
    const char* label;
    bool on;
    int cols;
    int first_option;
    int option_count;
    int picked;
} dom_field_t;

typedef struct {
    const char* title;
    const char* base;         // the page's <base href>, or ""
    dom_atom_t* atoms;        int atom_count;
    const char** links;       int link_count;      // link number n is links[n - 1]
    dom_image_t* images;      int image_count;
    dom_form_t* forms;        int form_count;
    dom_field_t* fields;      int field_count;
    dom_option_t* options;    int option_count;
    void* memory;             // (what the strings above are in)
} dom_page_t;

// what dom_read needs to know about where the page is and how to colour it
typedef struct {
    const char* address;                 // where the page came from ("" for none): links are worked out from it
    const char* const* visited;          // the addresses opened already, whose links are another colour
    int visited_count;
    int text_colour, link_colour, visited_colour, heading_colour, code_colour, quote_colour;
} dom_options_t;

// Read the page from the tree into page. False if there is no tree or it ran out of memory (page is then
// what was read, and still has to be given back)
bool dom_read (const dom_options_t* options, dom_page_t* page);

// give a page's memory back
void dom_page_free (dom_page_t* page);

#endif /* DOM_H */
