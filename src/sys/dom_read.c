/*
    dom_read.c - the page (words, links, pictures, forms) read from the DOM tree (see dom.h)

    This is browsgui.aer's read_html() and do_tag() (and its form code) written in C, walking a tree where
    that reads the HTML tag by tag. The rules are the same, so the atoms come out the same: what each tag
    does to the page (a heading is big and bold with blank lines round it, <li> starts a bulleted or
    numbered line...), what is left out (scripts, style sheets, anything hidden), the way words keep or lose
    the space before them, and how a form's boxes are numbered. Where the two differ it is because a tree knows
    more than a string of tags: an element left open is ended when its parent ends, not never.
    The variables of the reader (bold, head, link...) are browsgui.aer's P_ ones.
*/

#include "dom.h"
#include "dom_internal.h"
#include "../lib/aer_string.h"
#include "../lib/aer_stdlib.h"
#include "../lib/aer_stdio.h"
#include "../lib/aer_ctype.h"

#define MAX_IMAGES 60       // the pictures a page may have (the same limit as browsgui.aer's)
#define LISTS_MAX 48        // how many lists may be open inside each other (more are left unnumbered)

// where the reading has got to
typedef struct {
    dom_page_t* page;
    const dom_options_t* options;
    darena_t* arena;                 // what the strings are in
    bool failed;                     // out of memory
    const char* base;                // the <base href>, or ""
    bool leads;                      // the page has UTF-8 letters

    int bold, head, link, indent, quote, code;
    int form, button, area, select;  // the form, and the button, text area or select being read: -1 if none
    int select_options;              // how many choices the select being read has so far
    int node;                        // the element being read (its number), which what is made is for
    bool space, in_title, pre, link_visited;
    int lists[LISTS_MAX];            // for each list it is inside: the number the next item has (<ol>), or -1 (<ul>)
    int list_count;

    int atom_capacity, link_capacity, image_capacity, form_capacity, field_capacity, option_capacity;
    dom_atom_t spare;                // given when there is no room, so nothing needs to check

    dsb_t title;
    dsb_t scratch_a, scratch_b, scratch_c;    // for working on a piece of text
    dsb_t tidied;                             // what tidy() makes
    dsb_t button_text, area_text, option_text; // the words of the button, text area and choice being read
} reader_t;

// ---- somewhere to put things ---------------------------------------------------------------------

// A new item at the end of one of the page's lists (zeroed), or NULL if there is no memory
static void* next_item (reader_t* r, void** array, int* count, int* capacity, size_t size) {
    if (*count >= *capacity) {
        int bigger = *capacity == 0 ? 64 : *capacity * 2;
        void* moved = realloc(*array, (size_t)bigger * size);
        if (moved == NULL) {
            r->failed = true;
            return NULL;
        }
        *array = moved;
        *capacity = bigger;
    }
    char* item = (char*)*array + (size_t)(*count) * size;
    memset(item, 0, size);
    (*count)++;
    return item;
}

// Add an atom to the page and give it back, to be filled in
static dom_atom_t* new_atom (reader_t* r, dom_atom_kind_t kind) {
    dom_atom_t* atom = next_item(r, (void**)&r->page->atoms, &r->page->atom_count, &r->atom_capacity, sizeof(dom_atom_t));
    if (atom == NULL) {
        atom = &r->spare;
    }
    memset(atom, 0, sizeof(*atom));
    atom->kind = (uint8_t)kind;
    atom->node = r->node;
    return atom;
}

// An atom that is only its kind (a line break, a gap...)
static void add_plain (reader_t* r, dom_atom_kind_t kind) {
    new_atom(r, kind);
}

// An atom with a number (how far in, which picture...)
static void add_number (reader_t* r, dom_atom_kind_t kind, int n) {
    new_atom(r, kind)->n = n;
}

// A word of the page: the space before it, how big, bold or not, its colour, and the link it is in (0 for none)
static void add_word (reader_t* r, const char* text, size_t length, bool space, int size, bool bold, int colour, int link) {
    dom_atom_t* atom = new_atom(r, A_WORD);
    atom->text = darena_dup(r->arena, text, length);
    atom->space = space;
    atom->size = (uint8_t)size;
    atom->bold = bold;
    atom->colour = colour;
    atom->link = link;
}

// ---- small helpers -------------------------------------------------------------------------------

// A setting of the element, or "" if it hasn't got it
static const char* setting (const dom_node_t* element, const char* name) {
    const char* value = dom_attr(element, name);
    return value == NULL ? "" : value;
}

// Is the text a whole number (spaces round it are fine, a sign too)? If so it is put in n
static bool whole_number (const char* text, int* n) {
    while (isspace((unsigned char)*text)) {
        text++;
    }
    bool negative = false;
    if (*text == '-' || *text == '+') {
        negative = *text == '-';
        text++;
    }
    if (!isdigit((unsigned char)*text)) {
        return false;
    }
    int value = 0;
    while (isdigit((unsigned char)*text)) {
        if (value < 100000) {
            value = value * 10 + (*text - '0');
        }
        text++;
    }
    while (isspace((unsigned char)*text)) {
        text++;
    }
    if (*text != '\0') {
        return false;
    }
    *n = negative ? -value : value;
    return true;
}

// Is what is in the text (in any case) the same as the word, which is in small letters?
static bool contains_word (const char* text, const char* word) {
    size_t length = slen(word);
    for (size_t i = 0; text[i] != '\0'; i++) {
        if (strncasecmp(text + i, word, length) == 0) {
            return true;
        }
    }
    return false;
}

// The text with every run of spaces made one, and none at either end (what a label is cleaned up to)
static void normalise (dsb_t* out, const char* text, size_t length) {
    bool pending = false;
    for (size_t i = 0; i < length; i++) {
        if (isspace((unsigned char)text[i])) {
            pending = true;
            continue;
        }
        if (pending && out->length > 0) {
            dsb_char(out, ' ');
        }
        pending = false;
        dsb_char(out, text[i]);
    }
}

// The text, cleaned up as above, in the page's memory
static const char* tidy (reader_t* r, const char* text, size_t length) {
    dsb_clear(&r->tidied);
    normalise(&r->tidied, text, length);
    return darena_dup(r->arena, dsb_text(&r->tidied), r->tidied.length);
}

// ---- addresses (browsgui.aer's site, folder, resolve_link and unwrap) -------------------------------

// How long the start of an address is, up to the site's name: "http://frogfind.com/read.php" is "http://frogfind.com"
static size_t site_length (const char* url) {
    const char* scheme = strstr(url, "://");
    if (scheme == NULL) {
        return slen(url);
    }
    const char* slash = strchr(scheme + 3, '/');
    return slash == NULL ? slen(url) : (size_t)(slash - url);
}

// Put the folder of a page's address in out: "http://site.com/docs/a.html" is "http://site.com/docs/"
static void folder_of (dsb_t* out, const char* url) {
    size_t end = strcspn(url, "?");
    size_t site = site_length(url);
    if (site > end) {
        site = end;
    }
    size_t last = site;
    bool found = false;
    for (size_t k = site; k < end; k++) {
        if (url[k] == '/') {
            last = k + 1;
            found = true;
        }
    }
    dsb_add(out, url, found ? last : site);
    if (!found) {
        dsb_char(out, '/');
    }
}

// Does the address start with a scheme and ://, like https://?
static bool has_scheme (const char* url) {
    size_t i = 0;
    while (isalnum((unsigned char)url[i]) || url[i] == '+' || url[i] == '-' || url[i] == '.') {
        i++;
    }
    return i > 0 && url[i] == ':' && url[i + 1] == '/' && url[i + 2] == '/';
}

// A link turned into a whole address, using the address of the page it is on, and put in out. Left empty for
// links that can't be followed (email, JavaScript), and for "#" alone. A link to a place on the same page is "#" and its name
static void resolve_link (reader_t* r, dsb_t* out, const char* href) {
    const char* doc = r->base[0] != '\0' ? r->base : r->options->address;
    if (href[0] == '#') {
        if (href[1] != '\0') {
            dsb_add(out, href, slen(href));
        }
        return;
    }
    size_t length = strcspn(href, "#");
    if (length == 0) {
        return;
    }
    char* clean = malloc(length + 1);
    if (clean == NULL) {
        r->failed = true;
        return;
    }
    memcpy(clean, href, length);
    clean[length] = '\0';
    if (doc[0] == '\0' && !has_scheme(clean)) {
        free(clean);
        return;
    }
    if (strncasecmp(clean, "mailto:", 7) == 0 || strncasecmp(clean, "javascript:", 11) == 0 || strncasecmp(clean, "data:", 5) == 0) {
        free(clean);
        return;
    }
    if (has_scheme(clean)) {
        dsb_add(out, clean, length);
    } else if (clean[0] == '/' && clean[1] == '/') {
        const char* colon = strchr(doc, ':');
        dsb_add(out, doc, colon == NULL ? 0 : (size_t)(colon - doc) + 1);
        dsb_add(out, clean, length);
    } else if (clean[0] == '/') {
        dsb_add(out, doc, site_length(doc));
        dsb_add(out, clean, length);
    } else if (clean[0] == '?') {
        dsb_add(out, doc, strcspn(doc, "?"));
        dsb_add(out, clean, length);
    } else {
        folder_of(out, doc);
        dsb_add(out, clean, length);
    }
    free(clean);
}

// The value of a hex digit, or -1
static int hex_value (char c) {
    if (isdigit((unsigned char)c)) {
        return c - '0';
    }
    if (isxdigit((unsigned char)c)) {
        return tolower((unsigned char)c) - 'a' + 10;
    }
    return -1;
}

// DuckDuckGo's result links go through duckduckgo.com/l/?uddg=<the real address>&...: the real address, which is what
// to follow (and what the firewall has to allow). The text of the link in out is replaced with it
static void unwrap (dsb_t* out) {
    const char* url = dsb_text(out);
    if (strstr(url, "duckduckgo.com/l/?") == NULL) {
        return;
    }
    const char* key = strstr(url, "uddg=");
    if (key == NULL) {
        return;
    }
    key += 5;
    size_t length = strcspn(key, "&");
    // (a + is a space, and % and two hex digits is the character with that number)
    char* real = malloc(length + 1);
    if (real == NULL) {
        return;
    }
    size_t to = 0;
    for (size_t i = 0; i < length; i++) {
        if (key[i] == '+') {
            real[to++] = ' ';
        } else if (key[i] == '%' && i + 2 < length && hex_value(key[i + 1]) >= 0 && hex_value(key[i + 2]) >= 0) {
            real[to++] = (char)(hex_value(key[i + 1]) * 16 + hex_value(key[i + 2]));
            i += 2;
        } else {
            real[to++] = key[i];
        }
    }
    real[to] = '\0';
    if (strstr(real, "://") != NULL) {
        dsb_clear(out);
        dsb_add(out, real, to);
    }
    free(real);
}

// Has this address been opened already?
static bool has_visited (reader_t* r, const char* url) {
    for (int i = 0; i < r->options->visited_count; i++) {
        if (scmp(r->options->visited[i], url) == 0) {
            return true;
        }
    }
    return false;
}

// A link's setting as a whole address in the page's memory, or "" if it can't be followed
static const char* resolve (reader_t* r, const char* href) {
    dsb_clear(&r->scratch_c);
    resolve_link(r, &r->scratch_c, href);
    unwrap(&r->scratch_c);
    return darena_dup(r->arena, dsb_text(&r->scratch_c), r->scratch_c.length);
}

// ---- words -----------------------------------------------------------------------------------------

// The size of letters for the words now: 2 (twice as big) in a main heading
static int word_size (reader_t* r) {
    return r->head == 1 ? 2 : 1;
}

// The colour for the words now: a link's (another once it was opened), a heading's, code's...
static int word_colour (reader_t* r) {
    const dom_options_t* o = r->options;
    if (r->link > 0) {
        return r->link_visited ? o->visited_colour : o->link_colour;
    }
    if (r->head > 0) {
        return o->heading_colour;
    }
    if (r->code > 0) {
        return o->code_colour;
    }
    if (r->quote > 0) {
        return o->quote_colour;
    }
    return o->text_colour;
}

// Text inside <pre> (or a plain text page): its lines are kept, and the spaces they start with
static void add_pre (reader_t* r, const char* raw, size_t length) {
    const char* text = raw;
    size_t n = length;
    if (r->leads) {
        dsb_clear(&r->scratch_a);
        dom_letters(&r->scratch_a, raw, length);
        text = dsb_text(&r->scratch_a);
        n = r->scratch_a.length;
    }
    // (the carriage returns Windows puts before each line break are dropped)
    dsb_clear(&r->scratch_b);
    for (size_t i = 0; i < n; i++) {
        if (text[i] != '\r') {
            dsb_char(&r->scratch_b, text[i]);
        }
    }
    dsb_clear(&r->scratch_c);
    dom_decode(&r->scratch_c, dsb_text(&r->scratch_b), r->scratch_b.length);
    const char* all = dsb_text(&r->scratch_c);
    size_t all_length = r->scratch_c.length;

    size_t line_start = 0;
    bool first = true;
    for (;;) {
        size_t line_end = line_start;
        while (line_end < all_length && all[line_end] != '\n') {
            line_end++;
        }
        if (!first) {
            add_plain(r, A_BR);
        }
        first = false;
        size_t at = line_start;
        while (at < line_end && (all[at] == ' ' || all[at] == '\t')) {
            at++;
        }
        if (at > line_start) {
            add_number(r, A_PAD, (int)(at - line_start));
        }
        r->space = false;
        while (at < line_end) {
            while (at < line_end && isspace((unsigned char)all[at])) {
                at++;
            }
            size_t word_start = at;
            while (at < line_end && !isspace((unsigned char)all[at])) {
                at++;
            }
            if (at > word_start) {
                add_word(r, all + word_start, at - word_start, r->space, 1, false, word_colour(r), r->link);
                r->space = true;
            }
        }
        if (line_end >= all_length) {
            break;
        }
        line_start = line_end + 1;
    }
}

// Some of the page's words. Each becomes a word atom; the space before it is kept, so "<b>bold</b>text" stays
// joined. What is inside a title, select, text area or button belongs to it instead
static void add_words (reader_t* r, const char* raw, size_t length) {
    if (r->pre && !r->in_title) {
        add_pre(r, raw, length);
        return;
    }
    const char* text = raw;
    size_t n = length;
    if (r->leads) {
        dsb_clear(&r->scratch_a);
        dom_letters(&r->scratch_a, raw, length);
        text = dsb_text(&r->scratch_a);
        n = r->scratch_a.length;
    }
    dsb_clear(&r->scratch_b);
    dom_squash(&r->scratch_b, text, n);
    dsb_clear(&r->scratch_c);
    dom_decode(&r->scratch_c, dsb_text(&r->scratch_b), r->scratch_b.length);
    text = dsb_text(&r->scratch_c);
    n = r->scratch_c.length;

    if (r->in_title) {
        dsb_add(&r->title, text, n);
        return;
    }
    if (r->select >= 0) {
        if (r->select_options > 0) {
            dsb_add(&r->option_text, text, n);
        }
        return;
    }
    if (r->area >= 0) {
        dsb_add(&r->area_text, text, n);
        return;
    }
    if (r->button >= 0) {
        dsb_add(&r->button_text, text, n);
        return;
    }
    if (n == 0) {
        return;
    }
    if (text[0] == ' ') {
        r->space = true;
    }
    int size = word_size(r);
    bool bold = r->bold > 0 || r->head > 0;
    int colour = word_colour(r);
    size_t at = 0;
    while (at < n) {
        while (at < n && isspace((unsigned char)text[at])) {
            at++;
        }
        size_t word_start = at;
        while (at < n && !isspace((unsigned char)text[at])) {
            at++;
        }
        if (at > word_start) {
            add_word(r, text + word_start, at - word_start, r->space, size, bold, colour, r->link);
            r->space = true;
        }
    }
    r->space = text[n - 1] == ' ';
}

// ---- forms -----------------------------------------------------------------------------------------

// A field of the form being read (or of none: -1), and its number
static int new_field (reader_t* r, const char* kind, const char* name, const char* value, const char* label, int cols) {
    dom_page_t* page = r->page;
    dom_field_t* field = next_item(r, (void**)&page->fields, &page->field_count, &r->field_capacity, sizeof(dom_field_t));
    if (field == NULL) {
        return -1;
    }
    field->form = r->form;
    field->kind = kind;
    field->name = name;
    field->value = value;
    field->label = label;
    field->cols = cols;
    field->first_option = page->option_count;
    field->node = r->node;
    return page->field_count - 1;
}

// Put a field on the page
static void add_field_atom (reader_t* r, int number) {
    if (number >= 0) {
        add_number(r, A_FIELD, number);
    }
}

// An <input>: its kind is its type, "text" if it doesn't say
static void add_input (reader_t* r, const dom_node_t* node) {
    char kind[16];
    const char* type = setting(node, "type");
    size_t k = 0;
    for (; type[k] != '\0' && k < sizeof(kind) - 1; k++) {
        kind[k] = (char)tolower((unsigned char)type[k]);
    }
    kind[k] = '\0';
    if (kind[0] == '\0') {
        scpy(kind, "text", sizeof(kind));
    }
    const char* name = darena_dup(r->arena, setting(node, "name"), slen(setting(node, "name")));
    const char* value = darena_dup(r->arena, setting(node, "value"), slen(setting(node, "value")));
    if (scmp(kind, "hidden") == 0) {
        // not drawn, but sent with the rest
        new_field(r, "hidden", name, value, "", 0);
    } else if (scmp(kind, "checkbox") == 0 || scmp(kind, "radio") == 0) {
        if (value[0] == '\0') {
            value = "on";
        }
        int number = new_field(r, scmp(kind, "radio") == 0 ? "radio" : "checkbox", name, value, "", 0);
        if (number >= 0) {
            r->page->fields[number].on = dom_attr(node, "checked") != NULL;
        }
        // (a box outside a form sends nothing: pages use them for menus that need JavaScript, so it isn't drawn)
        if (r->form >= 0) {
            add_field_atom(r, number);
        }
    } else if (scmp(kind, "submit") == 0 || scmp(kind, "button") == 0 || scmp(kind, "image") == 0 || scmp(kind, "reset") == 0) {
        const char* label = value;
        if (label[0] == '\0') {
            label = darena_dup(r->arena, setting(node, "alt"), slen(setting(node, "alt")));
        }
        if (label[0] == '\0' && scmp(kind, "submit") == 0) {
            label = "Submit";
        }
        bool submit = !(scmp(kind, "button") == 0 || scmp(kind, "reset") == 0);
        int number = new_field(r, submit ? "submit" : "button", name, value, label, 0);
        // (a button that does nothing without JavaScript, or sends no form, isn't drawn)
        if (submit && r->form >= 0) {
            add_field_atom(r, number);
        }
    } else if (scmp(kind, "text") == 0 || scmp(kind, "search") == 0 || scmp(kind, "email") == 0 || scmp(kind, "url") == 0 ||
               scmp(kind, "tel") == 0 || scmp(kind, "number") == 0 || scmp(kind, "password") == 0) {
        int cols = 0;
        if (!whole_number(setting(node, "size"), &cols) || cols < 1) {
            cols = 20;
        }
        if (cols > 80) {
            cols = 80;
        }
        const char* placeholder = darena_dup(r->arena, setting(node, "placeholder"), slen(setting(node, "placeholder")));
        add_field_atom(r, new_field(r, scmp(kind, "password") == 0 ? "password" : "text", name, value, placeholder, cols));
    }
}

// Finish the words of the choice being read in a select: they are its label
static void finish_option (reader_t* r) {
    dom_page_t* page = r->page;
    if (r->select >= 0 && r->select_options > 0 && page->option_count > 0) {
        page->options[page->option_count - 1].label = tidy(r, dsb_text(&r->option_text), r->option_text.length);
    }
    dsb_clear(&r->option_text);
}

// <form>, <button>, <textarea>, <select> and <option>: what each starts or finishes. The words inside a
// button, text area or select belong to it (add_words puts them there)
static void read_form_tag (reader_t* r, const dom_node_t* node, dom_tag_t tag, bool closing) {
    dom_page_t* page = r->page;
    if (tag == TAG_FORM) {
        add_plain(r, A_GAP);
        if (closing) {
            r->form = -1;
        } else {
            dom_form_t* form = next_item(r, (void**)&page->forms, &page->form_count, &r->form_capacity, sizeof(dom_form_t));
            if (form != NULL) {
                form->action = darena_dup(r->arena, setting(node, "action"), slen(setting(node, "action")));
                char method[12];
                const char* given = setting(node, "method");
                size_t k = 0;
                for (; given[k] != '\0' && k < sizeof(method) - 1; k++) {
                    method[k] = (char)tolower((unsigned char)given[k]);
                }
                method[k] = '\0';
                form->method = darena_dup(r->arena, method, k);
                form->node = r->node;
                r->form = page->form_count - 1;
            }
        }
    } else if (tag == TAG_BUTTON) {
        if (closing) {
            if (r->button >= 0) {
                dom_field_t* field = &page->fields[r->button];
                field->label = tidy(r, dsb_text(&r->button_text), r->button_text.length);
                // (only a button that sends a form, and says what it does, is drawn: the others need JavaScript)
                if (scmp(field->kind, "submit") == 0 && field->form >= 0 && field->label[0] != '\0') {
                    add_field_atom(r, r->button);
                }
                r->button = -1;
            }
        } else {
            const char* type = setting(node, "type");
            const char* kind = strcasecmp(type, "button") == 0 ? "button" : "submit";
            r->button = new_field(r, kind, darena_dup(r->arena, setting(node, "name"), slen(setting(node, "name"))),
                                  darena_dup(r->arena, setting(node, "value"), slen(setting(node, "value"))), "", 0);
            dsb_clear(&r->button_text);
        }
    } else if (tag == TAG_TEXTAREA) {
        if (closing) {
            if (r->area >= 0) {
                page->fields[r->area].value = tidy(r, dsb_text(&r->area_text), r->area_text.length);
                add_field_atom(r, r->area);
                r->area = -1;
            }
        } else {
            int cols = 0;
            if (!whole_number(setting(node, "cols"), &cols) || cols < 1) {
                cols = 30;
            }
            if (cols > 80) {
                cols = 80;
            }
            r->area = new_field(r, "area", darena_dup(r->arena, setting(node, "name"), slen(setting(node, "name"))), "", "", cols);
            dsb_clear(&r->area_text);
        }
    } else if (tag == TAG_SELECT) {
        if (closing) {
            if (r->select >= 0) {
                finish_option(r);
                dom_field_t* field = &page->fields[r->select];
                // each choice's words are its label, and what is sent if it has no value of its own
                for (int i = 0; i < field->option_count; i++) {
                    dom_option_t* option = &page->options[field->first_option + i];
                    if (option->value == NULL) {
                        option->value = option->label;
                    }
                }
                add_field_atom(r, r->select);
                r->select = -1;
            }
        } else {
            r->select = new_field(r, "select", darena_dup(r->arena, setting(node, "name"), slen(setting(node, "name"))), "", "", 0);
            r->select_options = 0;
            dsb_clear(&r->option_text);
        }
    } else if (tag == TAG_OPTION) {
        if (!closing && r->select >= 0) {
            finish_option(r);
            dom_option_t* option = next_item(r, (void**)&page->options, &page->option_count, &r->option_capacity, sizeof(dom_option_t));
            if (option != NULL) {
                const char* given = dom_attr(node, "value");
                option->value = given == NULL ? NULL : darena_dup(r->arena, given, slen(given));
                option->label = "";
                dom_field_t* field = &page->fields[r->select];
                field->option_count++;
                if (dom_attr(node, "selected") != NULL) {
                    field->picked = field->option_count - 1;
                }
                r->select_options++;
            }
        }
    }
}

// ---- what each tag does -----------------------------------------------------------------------------

// Is this tag one that isn't shown, with everything inside it: it says hidden, or display: none?
static bool is_hidden (const dom_node_t* node) {
    if (dom_attr(node, "hidden") != NULL) {
        return true;
    }
    const char* style = dom_attr(node, "style");
    return style != NULL && (contains_word(style, "display:none") || contains_word(style, "display: none"));
}

// Is this tag one that is left out, with everything inside it (scripts, style sheets, pictures drawn in code...)?
static bool is_skipped (dom_tag_t tag) {
    return tag == TAG_SCRIPT || tag == TAG_STYLE || tag == TAG_SVG || tag == TAG_TEMPLATE || tag == TAG_NOSCRIPT || tag == TAG_DIALOG;
}

// What a tag does to the page (browsgui.aer's do_tag). closing is true for the end of the element
static void do_tag (reader_t* r, const dom_node_t* node, dom_tag_t tag, bool closing) {
    switch (tag) {
    case TAG_A:
        if (closing) {
            r->link = 0;
        } else {
            const char* url = resolve(r, setting(node, "href"));
            if (url[0] != '\0') {
                dom_link_t* slot = next_item(r, (void**)&r->page->links, &r->page->link_count, &r->link_capacity, sizeof(dom_link_t));
                if (slot != NULL) {
                    slot->address = url;
                    slot->node = r->node;
                    r->link = r->page->link_count;
                    r->link_visited = has_visited(r, url);
                }
            }
        }
        break;
    case TAG_INPUT:
        if (!closing) {
            add_input(r, node);
        }
        break;
    case TAG_FORM: case TAG_BUTTON: case TAG_TEXTAREA: case TAG_SELECT: case TAG_OPTION:
        read_form_tag(r, node, tag, closing);
        break;
    case TAG_B: case TAG_STRONG: case TAG_TH:
        if (closing) {
            if (r->bold > 0) {
                r->bold--;
            }
        } else {
            r->bold++;
        }
        break;
    case TAG_H1: case TAG_H2: case TAG_H3: case TAG_H4: case TAG_H5: case TAG_H6:
        add_plain(r, A_GAP);
        if (closing) {
            if (r->head >= 1 && r->head <= 2) {
                add_plain(r, A_RULE);
            }
            r->head = 0;
        } else {
            r->head = tag - TAG_H1 + 1;
        }
        break;
    case TAG_LI:
        if (!closing) {
            add_plain(r, A_NL);
            int last = r->list_count - 1;
            if (last >= 0 && last < LISTS_MAX && r->lists[last] > 0) {
                // in a numbered list: the number is the first word of the line
                char number[16];
                int length = sfmt(number, sizeof(number), "%d.", r->lists[last]);
                add_word(r, number, (size_t)length, false, 1, false, r->options->text_colour, 0);
                r->lists[last]++;
                r->space = true;
            } else {
                add_plain(r, A_BULLET);
            }
        }
        break;
    case TAG_SPAN:
        // (a span is often a box of its own that styles put on a line of its own: a space keeps its words apart)
        r->space = true;
        break;
    case TAG_BASE: {
        const char* href = setting(node, "href");
        if (strstr(href, "://") != NULL) {
            r->base = darena_dup(r->arena, href, slen(href));
        }
        break;
    }
    case TAG_CODE: case TAG_TT: case TAG_KBD: case TAG_SAMP:
        if (closing) {
            if (r->code > 0) {
                r->code--;
            }
        } else {
            r->code++;
        }
        break;
    case TAG_PRE:
        add_plain(r, A_GAP);
        r->pre = !closing;
        new_atom(r, A_PRE)->flag = !closing;
        add_plain(r, A_GAP);
        break;
    case TAG_BR:
        add_plain(r, A_BR);
        break;
    case TAG_IMG: {
        const char* source = resolve(r, setting(node, "src"));
        dsb_clear(&r->scratch_a);
        dom_squash(&r->scratch_a, setting(node, "alt"), slen(setting(node, "alt")));
        const char* alt = tidy(r, dsb_text(&r->scratch_a), r->scratch_a.length);
        int width = 0;
        int height = 0;
        // one that says it is tiny is a tracking dot, not something to see
        bool tiny = (whole_number(setting(node, "width"), &width) && width < 4) ||
                    (whole_number(setting(node, "height"), &height) && height < 4);
        if (source[0] != '\0' && !tiny && r->page->image_count < MAX_IMAGES) {
            dom_image_t* image = next_item(r, (void**)&r->page->images, &r->page->image_count, &r->image_capacity, sizeof(dom_image_t));
            if (image != NULL) {
                image->source = source;
                image->alt = alt;
                dom_atom_t* atom = new_atom(r, A_IMG);
                atom->n = r->page->image_count - 1;
                atom->link = r->link;
            }
        }
        break;
    }
    case TAG_HR:
        add_plain(r, A_RULE);
        break;
    case TAG_TD:
        if (!closing) {
            add_plain(r, A_TAB);
        }
        break;
    case TAG_CENTER:
        add_plain(r, A_NL);
        new_atom(r, A_ALIGN)->flag = !closing;
        break;
    case TAG_UL: case TAG_OL: case TAG_BLOCKQUOTE:
        add_plain(r, A_GAP);
        if (closing) {
            if (r->indent > 0) {
                r->indent--;
            }
            if (tag == TAG_BLOCKQUOTE && r->quote > 0) {
                r->quote--;
            }
            if (tag != TAG_BLOCKQUOTE && r->list_count > 0) {
                r->list_count--;
            }
        } else {
            r->indent++;
            if (tag == TAG_BLOCKQUOTE) {
                r->quote++;
            }
            if (tag != TAG_BLOCKQUOTE) {
                if (r->list_count < LISTS_MAX) {
                    r->lists[r->list_count] = tag == TAG_OL ? 1 : -1;
                }
                r->list_count++;
            }
        }
        add_number(r, A_INDENT, r->indent);
        break;
    case TAG_P: case TAG_TABLE: case TAG_DL: case TAG_FIGURE:
        add_plain(r, A_GAP);
        break;
    case TAG_DIV: case TAG_TR: case TAG_DT: case TAG_DD: case TAG_SECTION: case TAG_ARTICLE: case TAG_HEADER:
    case TAG_FOOTER: case TAG_NAV: case TAG_MAIN: case TAG_FIGCAPTION:
        add_plain(r, A_NL);
        break;
    case TAG_TITLE:
        r->in_title = !closing;
        break;
    default:
        break;
    }
}

// An element starts: the places a link can go to, then what its tag does
static void open_element (reader_t* r, const dom_node_t* node, dom_tag_t tag) {
    r->node = node->id;
    const char* id = setting(node, "id");
    if (id[0] != '\0') {
        new_atom(r, A_ANCHOR)->text = darena_dup(r->arena, id, slen(id));
    }
    if (tag == TAG_MAIN) {
        new_atom(r, A_ANCHOR)->text = " main";
    }
    do_tag(r, node, tag, false);
}

// ---- reading the page -------------------------------------------------------------------------------

// Walk the tree: each element starts, its contents are read, and it ends
static void walk (reader_t* r, const dom_node_t* root) {
    const dom_node_t* n = root->first;
    while (n != NULL && !r->failed) {
        if (n->kind == DOM_TEXT) {
            r->node = n->parent != NULL ? n->parent->id : 0;
            add_words(r, n->text, slen(n->text));
        } else {
            dom_tag_t tag = (dom_tag_t)n->tag;
            // (what is hidden or left out is skipped with everything in it, and has no end)
            if (!is_skipped(tag) && !is_hidden(n)) {
                open_element(r, n, tag);
                if (n->first != NULL) {
                    n = n->first;
                    continue;
                }
                if (!dom_tag_is_void(tag)) {
                    r->node = n->id;
                    do_tag(r, n, tag, true);
                }
            }
        }
        // on to the next: up to a parent that has one, ending each parent on the way
        while (n != NULL && n->next == NULL) {
            n = n->parent;
            if (n == NULL || n == root) {
                n = NULL;
                break;
            }
            r->node = n->id;
            do_tag(r, n, (dom_tag_t)n->tag, true);
        }
        if (n != NULL) {
            n = n->next;
        }
    }
}

// Read the page from the tree
bool dom_read (const dom_options_t* options, dom_page_t* page) {
    memset(page, 0, sizeof(*page));
    page->title = "";
    page->base = "";
    const dom_node_t* root = dom_root();
    if (root == NULL) {
        return false;
    }
    darena_t* arena = malloc(sizeof(darena_t));
    if (arena == NULL) {
        return false;
    }
    memset(arena, 0, sizeof(*arena));
    page->memory = arena;

    reader_t* r = malloc(sizeof(reader_t));
    if (r == NULL) {
        return false;
    }
    memset(r, 0, sizeof(*r));
    r->page = page;
    r->options = options;
    r->arena = arena;
    r->base = "";
    r->leads = dom_has_letters();
    r->form = r->button = r->area = r->select = -1;

    if (dom_is_plain()) {
        // a plain text page has no tags: its lines are kept as they are
        if (root->first != NULL && root->first->kind == DOM_TEXT) {
            add_pre(r, root->first->text, slen(root->first->text));
        }
    } else {
        walk(r, root);
    }

    page->title = darena_dup(arena, dsb_text(&r->title), r->title.length);
    page->base = r->base;
    bool good = !r->failed && !arena->failed;
    dsb_free(&r->title);
    dsb_free(&r->scratch_a);
    dsb_free(&r->scratch_b);
    dsb_free(&r->scratch_c);
    dsb_free(&r->tidied);
    dsb_free(&r->button_text);
    dsb_free(&r->area_text);
    dsb_free(&r->option_text);
    free(r);
    return good;
}

// Give a page's memory back
void dom_page_free (dom_page_t* page) {
    free(page->atoms);
    free(page->links);
    free(page->images);
    free(page->forms);
    free(page->fields);
    free(page->options);
    if (page->memory != NULL) {
        darena_free(page->memory);
        free(page->memory);
    }
    memset(page, 0, sizeof(*page));
}
