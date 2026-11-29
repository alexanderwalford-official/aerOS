/*
    dom.c - a web page's HTML as a tree (see dom.h), and the rules for a page's text

    The tree is built in one pass over the HTML with a stack of the elements still open. A start tag is
    put in the element on top; an end tag closes the nearest open element of its name (and everything
    opened inside it that was left open); some start tags end open elements first, as in a browser (a <li>
    ends the <li> before it, a <div> ends a <p>). Nothing is ever refused: a page that is a mess is a
    tree of whatever could be made of it.

    Everything the tree is made of is in one arena, freed together by dom_free().
*/

#include "dom.h"
#include "dom_internal.h"
#include "../lib/aer_string.h"
#include "../lib/aer_stdlib.h"
#include "../lib/aer_ctype.h"

// ---- memory ------------------------------------------------------------------------------------

#define CHUNK_SIZE 32768

// A zeroed piece of the arena, or NULL if it has run out (of its limit, or of memory)
void* darena_get (darena_t* arena, size_t size) {
    size = (size + 7) & ~(size_t)7;
    darena_chunk_t* chunk = arena->first;
    if (chunk == NULL || chunk->used + size > chunk->size) {
        size_t chunk_size = size > CHUNK_SIZE ? size : CHUNK_SIZE;
        if (arena->total + chunk_size > DOM_MEMORY_MAX) {
            arena->failed = true;
            return NULL;
        }
        chunk = malloc(sizeof(darena_chunk_t) + chunk_size);
        if (chunk == NULL) {
            arena->failed = true;
            return NULL;
        }
        chunk->next = arena->first;
        chunk->used = 0;
        chunk->size = chunk_size;
        arena->first = chunk;
        arena->total += chunk_size;
    }
    char* piece = (char*)(chunk + 1) + chunk->used;
    chunk->used += size;
    memset(piece, 0, size);
    return piece;
}

// A copy of the text as a string that ends in 0 ("" if there was no room)
const char* darena_dup (darena_t* arena, const char* text, size_t length) {
    char* copy = darena_get(arena, length + 1);
    if (copy == NULL) {
        return "";
    }
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

// Give all of the arena's memory back
void darena_free (darena_t* arena) {
    darena_chunk_t* chunk = arena->first;
    while (chunk != NULL) {
        darena_chunk_t* next = chunk->next;
        free(chunk);
        chunk = next;
    }
    arena->first = NULL;
    arena->total = 0;
    arena->failed = false;
}

// ---- text that grows ---------------------------------------------------------------------------

// Make room for more characters (and the 0 at the end). False if there is none
static bool dsb_reserve (dsb_t* buffer, size_t extra) {
    if (buffer->failed) {
        return false;
    }
    size_t needed = buffer->length + extra + 1;
    if (needed <= buffer->capacity) {
        return true;
    }
    size_t capacity = buffer->capacity == 0 ? 256 : buffer->capacity;
    while (capacity < needed) {
        capacity *= 2;
    }
    char* bigger = realloc(buffer->text, capacity);
    if (bigger == NULL) {
        buffer->failed = true;
        return false;
    }
    buffer->text = bigger;
    buffer->capacity = capacity;
    return true;
}

// Empty the text (its memory is kept for the next)
void dsb_clear (dsb_t* buffer) {
    buffer->length = 0;
    if (buffer->text != NULL) {
        buffer->text[0] = '\0';
    }
}

// Put more characters on the end
void dsb_add (dsb_t* buffer, const char* text, size_t length) {
    if (!dsb_reserve(buffer, length)) {
        return;
    }
    memcpy(buffer->text + buffer->length, text, length);
    buffer->length += length;
    buffer->text[buffer->length] = '\0';
}

// Put one character on the end
void dsb_char (dsb_t* buffer, char c) {
    dsb_add(buffer, &c, 1);
}

// What the text is, as a string that ends in 0
const char* dsb_text (dsb_t* buffer) {
    return buffer->text == NULL ? "" : buffer->text;
}

// Give its memory back
void dsb_free (dsb_t* buffer) {
    free(buffer->text);
    buffer->text = NULL;
    buffer->length = 0;
    buffer->capacity = 0;
    buffer->failed = false;
}

// ---- the rules for a page's words ---------------------------------------------------------------

// What the &...; codes stand for. The font has no accents or curly quotes, so those are their plain
// forms (the same list as browsgui.aer's ENTITIES)
static const struct { const char* name; const char* text; } ENTITIES[] = {
    {"nbsp", " "}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"lsquo", "'"}, {"rsquo", "'"},
    {"ldquo", "\""}, {"rdquo", "\""}, {"ndash", "-"}, {"mdash", "-"}, {"hellip", "..."}, {"bull", "*"},
    {"middot", "*"}, {"raquo", ">>"}, {"laquo", "<<"}, {"rarr", "->"}, {"larr", "<-"}, {"copy", "(c)"},
    {"reg", "(R)"}, {"trade", "(TM)"}, {"AElig", "AE"}, {"Aacute", "A"}, {"Acirc", "A"}, {"Agrave", "A"},
    {"Aring", "A"}, {"Atilde", "A"}, {"Auml", "A"}, {"Ccedil", "C"}, {"ETH", "D"}, {"Eacute", "E"},
    {"Ecirc", "E"}, {"Egrave", "E"}, {"Euml", "E"}, {"Iacute", "I"}, {"Icirc", "I"}, {"Igrave", "I"},
    {"Iuml", "I"}, {"Ntilde", "N"}, {"OElig", "OE"}, {"Oacute", "O"}, {"Ocirc", "O"}, {"Ograve", "O"},
    {"Oslash", "O"}, {"Otilde", "O"}, {"Ouml", "O"}, {"THORN", "P"}, {"Uacute", "U"}, {"Ucirc", "U"},
    {"Ugrave", "U"}, {"Uuml", "U"}, {"Yacute", "Y"}, {"Yuml", "Y"}, {"aacute", "a"}, {"acirc", "a"},
    {"aelig", "ae"}, {"agrave", "a"}, {"aring", "a"}, {"atilde", "a"}, {"auml", "a"}, {"bdquo", "\""},
    {"ccedil", "c"}, {"cent", "c"}, {"check", "v"}, {"deg", "deg"}, {"divide", "/"}, {"eacute", "e"},
    {"ecirc", "e"}, {"egrave", "e"}, {"emsp", " "}, {"ensp", " "}, {"eth", "d"}, {"euml", "e"},
    {"euro", "EUR"}, {"frac12", "1/2"}, {"frac14", "1/4"}, {"frac34", "3/4"}, {"hearts", "<3"},
    {"iacute", "i"}, {"icirc", "i"}, {"iexcl", "!"}, {"igrave", "i"}, {"iquest", "?"}, {"iuml", "i"},
    {"lsaquo", "<"}, {"micro", "u"}, {"minus", "-"}, {"ntilde", "n"}, {"oacute", "o"}, {"ocirc", "o"},
    {"oelig", "oe"}, {"ograve", "o"}, {"oslash", "o"}, {"otilde", "o"}, {"ouml", "o"}, {"para", "P"},
    {"plusmn", "+/-"}, {"pound", "GBP"}, {"rsaquo", ">"}, {"sbquo", ","}, {"sect", "S"}, {"shy", ""},
    {"star", "*"}, {"sup2", "2"}, {"sup3", "3"}, {"szlig", "ss"}, {"thinsp", " "}, {"thorn", "p"},
    {"times", "x"}, {"uacute", "u"}, {"ucirc", "u"}, {"ugrave", "u"}, {"uuml", "u"}, {"yacute", "y"},
    {"yen", "JPY"}, {"yuml", "y"}, {"zwj", ""}, {"zwnj", ""}, {"amp", "&"}
};

// The Latin letters with accents, as the plain letter(s): characters 192 to 255
static const char* const LATIN[64] = {
    "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
    "D", "N", "O", "O", "O", "O", "O", "x", "O", "U", "U", "U", "U", "Y", "P", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", "/", "o", "u", "u", "u", "u", "y", "p", "y"
};

// Put what a number code (&#8217; or &#x2019;) stands for in out: a plain letter stays, the curly quotes and
// dashes become the plain ones, and anything else a "?"
static void number_code (dsb_t* out, unsigned long n) {
    if (n == 9 || n == 10 || n == 13 || n == 160) {
        dsb_char(out, ' ');
    } else if (n >= 32 && n < 127) {
        dsb_char(out, (char)n);
    } else if (n == 8216 || n == 8217) {
        dsb_char(out, '\'');
    } else if (n == 8220 || n == 8221) {
        dsb_char(out, '"');
    } else if (n == 8211 || n == 8212) {
        dsb_char(out, '-');
    } else if (n == 8230) {
        dsb_add(out, "...", 3);
    } else if (n >= 192 && n <= 255) {
        dsb_add(out, LATIN[n - 192], slen(LATIN[n - 192]));
    } else {
        dsb_char(out, '?');
    }
}

// The &...; codes in the text swapped for what they stand for. One that isn't known is left as it is
void dom_decode (dsb_t* out, const char* text, size_t length) {
    size_t i = 0;
    while (i < length) {
        char c = text[i];
        if (c != '&') {
            dsb_char(out, c);
            i++;
            continue;
        }
        // a code is & and up to 8 characters and a ;
        size_t end = i + 1;
        while (end < length && end - i <= 9 && text[end] != ';' && text[end] != '&' && !isspace((unsigned char)text[end])) {
            end++;
        }
        if (end >= length || text[end] != ';' || end == i + 1) {
            dsb_char(out, c);
            i++;
            continue;
        }
        const char* name = text + i + 1;
        size_t name_length = end - i - 1;
        bool done = false;
        if (name[0] == '#' && name_length >= 2) {
            // a number: decimal, or hex after an x
            unsigned long n = 0;
            bool good = true;
            size_t k = 1;
            int base = 10;
            if (name[1] == 'x' || name[1] == 'X') {
                base = 16;
                k = 2;
            }
            if (k >= name_length || name_length - k > 6) {
                good = false;
            }
            for (; good && k < name_length; k++) {
                int digit = isdigit((unsigned char)name[k]) ? name[k] - '0' : (isxdigit((unsigned char)name[k]) ? tolower((unsigned char)name[k]) - 'a' + 10 : 99);
                if (digit >= base) {
                    good = false;
                } else {
                    n = n * (unsigned long)base + (unsigned long)digit;
                }
            }
            if (good) {
                number_code(out, n);
                done = true;
            }
        } else {
            for (size_t e = 0; e < sizeof(ENTITIES) / sizeof(ENTITIES[0]); e++) {
                if (slen(ENTITIES[e].name) == name_length && strncmp(ENTITIES[e].name, name, name_length) == 0) {
                    dsb_add(out, ENTITIES[e].text, slen(ENTITIES[e].text));
                    done = true;
                    break;
                }
            }
        }
        if (done) {
            i = end + 1;
        } else {
            dsb_char(out, c);
            i++;
        }
    }
}

// Every run of spaces, tabs and line breaks becomes one space. A space at the start or end is kept as one
void dom_squash (dsb_t* out, const char* text, size_t length) {
    bool any = false;           // was there a character that isn't a space
    bool pending = false;       // is a space waiting to be put in
    bool leading = false;
    for (size_t i = 0; i < length; i++) {
        if (isspace((unsigned char)text[i])) {
            if (!any) {
                leading = true;
            }
            pending = true;
            continue;
        }
        if (pending && any) {
            dsb_char(out, ' ');
        } else if (leading) {
            dsb_char(out, ' ');
        }
        pending = false;
        leading = false;
        any = true;
        dsb_char(out, text[i]);
    }
    if (!any) {
        if (length > 0) {
            dsb_char(out, ' ');
        }
    } else if (pending) {
        dsb_char(out, ' ');
    }
}

// The UTF-8 sequences the font has a plain form of
static const struct { const char* from; const char* to; } LETTERS[] = {
    {"\xE2\x80\x98", "'"}, {"\xE2\x80\x99", "'"}, {"\xE2\x80\x9C", "\""}, {"\xE2\x80\x9D", "\""},
    {"\xE2\x80\x93", "-"}, {"\xE2\x80\x94", "-"}, {"\xE2\x80\xA6", "..."}, {"\xE2\x80\xA2", "*"},
    {"\xE2\x86\x92", "->"}, {"\xE2\x82\xAC", "EUR"}, {"\xE2\x84\xA2", "(TM)"}, {"\xE2\x80\x89", " "},
    {"\xE2\x80\xAF", " "}, {"\xE2\x88\x92", "-"},
    {"\xC2\xA0", " "}, {"\xC2\xA9", "(c)"}, {"\xC2\xAE", "(R)"}, {"\xC2\xB7", "*"}, {"\xC2\xBB", ">>"},
    {"\xC2\xAB", "<<"}, {"\xC2\xB0", "deg"}
};

// The UTF-8 letters in the text turned into what the font has, and a ? for each of the rest (a letter is its
// first byte, C2 to F4, and up to 3 that follow it, 80 to BF). A run of ?s is one
void dom_letters (dsb_t* out, const char* text, size_t length) {
    size_t i = 0;
    while (i < length) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0xC2 || c > 0xF4) {
            dsb_char(out, (char)c);
            i++;
            continue;
        }
        bool done = false;
        if (c == 0xC3 && i + 1 < length && (unsigned char)text[i + 1] >= 0x80 && (unsigned char)text[i + 1] <= 0xBF) {
            const char* plain = LATIN[(unsigned char)text[i + 1] - 0x80];
            dsb_add(out, plain, slen(plain));
            i += 2;
            done = true;
        }
        for (size_t k = 0; !done && k < sizeof(LETTERS) / sizeof(LETTERS[0]); k++) {
            size_t from_length = slen(LETTERS[k].from);
            if (i + from_length <= length && memcmp(text + i, LETTERS[k].from, from_length) == 0) {
                dsb_add(out, LETTERS[k].to, slen(LETTERS[k].to));
                i += from_length;
                done = true;
            }
        }
        if (!done) {
            dsb_char(out, '?');
            i++;
            for (int more = 0; more < 3 && i < length && (unsigned char)text[i] >= 0x80 && (unsigned char)text[i] < 0xC0; more++) {
                i++;
            }
        }
    }
    // (a run of ?s, from letters in another alphabet, is one)
    if (out->length > 1 && strstr(out->text, "??") != NULL) {
        size_t to = 0;
        for (size_t from = 0; from < out->length; from++) {
            if (out->text[from] == '?' && to > 0 && out->text[to - 1] == '?') {
                continue;
            }
            out->text[to++] = out->text[from];
        }
        out->length = to;
        out->text[to] = '\0';
    }
}

// ---- the tags ----------------------------------------------------------------------------------

static const struct { const char* name; dom_tag_t tag; } TAGS[] = {
    {"a", TAG_A}, {"article", TAG_ARTICLE}, {"b", TAG_B}, {"base", TAG_BASE}, {"blockquote", TAG_BLOCKQUOTE},
    {"body", TAG_BODY}, {"br", TAG_BR}, {"button", TAG_BUTTON}, {"caption", TAG_CAPTION}, {"center", TAG_CENTER},
    {"code", TAG_CODE}, {"dd", TAG_DD}, {"dialog", TAG_DIALOG}, {"div", TAG_DIV}, {"dl", TAG_DL}, {"dt", TAG_DT},
    {"figcaption", TAG_FIGCAPTION}, {"figure", TAG_FIGURE}, {"footer", TAG_FOOTER}, {"form", TAG_FORM},
    {"h1", TAG_H1}, {"h2", TAG_H2}, {"h3", TAG_H3}, {"h4", TAG_H4}, {"h5", TAG_H5}, {"h6", TAG_H6},
    {"head", TAG_HEAD}, {"header", TAG_HEADER}, {"hr", TAG_HR}, {"html", TAG_HTML}, {"img", TAG_IMG},
    {"input", TAG_INPUT}, {"kbd", TAG_KBD}, {"li", TAG_LI}, {"main", TAG_MAIN}, {"nav", TAG_NAV},
    {"noscript", TAG_NOSCRIPT}, {"ol", TAG_OL}, {"optgroup", TAG_OPTGROUP}, {"option", TAG_OPTION}, {"p", TAG_P},
    {"pre", TAG_PRE}, {"samp", TAG_SAMP}, {"script", TAG_SCRIPT}, {"section", TAG_SECTION},
    {"select", TAG_SELECT}, {"span", TAG_SPAN}, {"strong", TAG_STRONG}, {"style", TAG_STYLE}, {"svg", TAG_SVG},
    {"table", TAG_TABLE}, {"tbody", TAG_TBODY}, {"td", TAG_TD}, {"template", TAG_TEMPLATE},
    {"textarea", TAG_TEXTAREA}, {"tfoot", TAG_TFOOT}, {"th", TAG_TH}, {"thead", TAG_THEAD}, {"title", TAG_TITLE},
    {"tr", TAG_TR}, {"tt", TAG_TT}, {"ul", TAG_UL},
    {"area", TAG_VOID}, {"col", TAG_VOID}, {"embed", TAG_VOID}, {"link", TAG_VOID}, {"meta", TAG_VOID},
    {"param", TAG_VOID}, {"source", TAG_VOID}, {"track", TAG_VOID}, {"wbr", TAG_VOID}, {"keygen", TAG_VOID},
    {"address", TAG_BLOCK}, {"aside", TAG_BLOCK}, {"details", TAG_BLOCK}, {"dir", TAG_BLOCK},
    {"fieldset", TAG_BLOCK}, {"hgroup", TAG_BLOCK}, {"menu", TAG_BLOCK}
};

// A tag's number from its name in small letters (TAG_OTHER if it isn't one that does anything)
dom_tag_t dom_tag_of (const char* name) {
    for (size_t i = 0; i < sizeof(TAGS) / sizeof(TAGS[0]); i++) {
        if (scmp(TAGS[i].name, name) == 0) {
            return TAGS[i].tag;
        }
    }
    return TAG_OTHER;
}

// Is this a tag with no end tag and nothing inside it?
bool dom_tag_is_void (dom_tag_t tag) {
    return tag == TAG_BR || tag == TAG_HR || tag == TAG_IMG || tag == TAG_INPUT || tag == TAG_BASE || tag == TAG_VOID;
}

// Does this tag's start end a <p> that is open? (As in a browser: a <div> or a list can't be inside one)
static bool ends_paragraph (dom_tag_t tag) {
    switch (tag) {
    case TAG_P: case TAG_ARTICLE: case TAG_BLOCKQUOTE: case TAG_CENTER: case TAG_DIALOG: case TAG_DIV:
    case TAG_DL: case TAG_DT: case TAG_DD: case TAG_FIGCAPTION: case TAG_FIGURE: case TAG_FOOTER:
    case TAG_FORM: case TAG_H1: case TAG_H2: case TAG_H3: case TAG_H4: case TAG_H5: case TAG_H6:
    case TAG_HEADER: case TAG_HR: case TAG_LI: case TAG_MAIN: case TAG_NAV: case TAG_OL: case TAG_PRE:
    case TAG_SECTION: case TAG_TABLE: case TAG_UL: case TAG_BLOCK:
        return true;
    default:
        return false;
    }
}

// ---- the tree ----------------------------------------------------------------------------------

static struct {
    darena_t arena;
    dom_node_t* root;
    int nodes;
    bool leads;               // the page has UTF-8 letters (a byte from C2 to F4), which the words are turned into plain ones
    bool plain;               // the page has no tags at all: it is plain text
    dom_node_t** by_id;       // every node, by its number (a node taken out of the tree is still here, until the tree goes)
    int id_count;
    int id_capacity;
    int version;              // how many times the tree has changed
} tree;

// Does the page have UTF-8 letters in it?
bool dom_has_letters (void) {
    return tree.leads;
}

// Is the page plain text, with no tags?
bool dom_is_plain (void) {
    return tree.plain;
}

// Make a node (zeroed) in the tree's memory, or NULL if it has run out
static dom_node_t* new_node (dom_kind_t kind) {
    dom_node_t* node = darena_get(&tree.arena, sizeof(dom_node_t));
    if (node == NULL) {
        return NULL;
    }
    if (tree.id_count + 2 > tree.id_capacity) {
        int bigger = tree.id_capacity == 0 ? 256 : tree.id_capacity * 2;
        dom_node_t** moved = realloc(tree.by_id, (size_t)bigger * sizeof(dom_node_t*));
        if (moved == NULL) {
            tree.arena.failed = true;
            return NULL;
        }
        tree.by_id = moved;
        tree.id_capacity = bigger;
    }
    node->kind = kind;
    node->id = ++tree.id_count;
    tree.by_id[node->id] = node;
    tree.nodes++;
    return node;
}

// Make a node of the tree (it is not in any place yet)
dom_node_t* dom_new_node (dom_kind_t kind) {
    return new_node(kind);
}

// The tree's memory
darena_t* dom_tree_arena (void) {
    return &tree.arena;
}

// The tree has changed
void dom_changed (void) {
    tree.version++;
}

// The page has UTF-8 letters in it, if this text does
void dom_note_letters (const char* text, size_t length) {
    for (size_t k = 0; k < length && !tree.leads; k++) {
        tree.leads = (unsigned char)text[k] >= 0xC2 && (unsigned char)text[k] <= 0xF4;
    }
}

// The node with this number
dom_node_t* dom_node_by_id (int id) {
    if (id < 1 || id > tree.id_count) {
        return NULL;
    }
    return tree.by_id[id];
}

// How many times the tree has changed
int dom_version (void) {
    return tree.version;
}

// Put the node last in the parent
static void append (dom_node_t* parent, dom_node_t* node) {
    node->parent = parent;
    node->prev = parent->last;
    if (parent->last != NULL) {
        parent->last->next = node;
    } else {
        parent->first = node;
    }
    parent->last = node;
}

// The root of the tree (NULL if there is none)
dom_node_t* dom_root (void) {
    return tree.root;
}

// How many nodes there are
int dom_node_count (void) {
    return tree.nodes;
}

// An element's setting
const char* dom_attr (const dom_node_t* element, const char* name) {
    if (element == NULL || element->kind != DOM_ELEMENT) {
        return NULL;
    }
    for (const dom_attr_t* a = element->attrs; a != NULL; a = a->next) {
        if (scmp(a->name, name) == 0) {
            return a->value;
        }
    }
    return NULL;
}

// Forget the tree
void dom_free (void) {
    darena_free(&tree.arena);
    free(tree.by_id);
    tree.by_id = NULL;
    tree.id_count = 0;
    tree.id_capacity = 0;
    tree.root = NULL;
    tree.nodes = 0;
    tree.leads = false;
    tree.plain = false;
    tree.version++;
}

// ---- building it -------------------------------------------------------------------------------

// where the parse has got to
static struct {
    dom_node_t* stack[DOM_DEPTH_MAX];   // the elements open: stack[0] is the root
    int top;
    dsb_t scratch;                      // for the values of settings
    bool failed;
} build;

// Close the elements from stack[k] up (they are ended without an end tag)
static void pop_to (int k) {
    build.top = k - 1;
}

// Find the nearest open element that is one of the targets (a list of tags ending in TAG_OTHER) before one of
// the stops, and end it and what is inside it. True if there was one
static bool end_nearest (const dom_tag_t* targets, const dom_tag_t* stops) {
    for (int k = build.top; k >= 1; k--) {
        dom_tag_t tag = (dom_tag_t)build.stack[k]->tag;
        for (const dom_tag_t* t = targets; *t != TAG_OTHER; t++) {
            if (*t == tag) {
                pop_to(k);
                return true;
            }
        }
        for (const dom_tag_t* s = stops; *s != TAG_OTHER; s++) {
            if (*s == tag) {
                return false;
            }
        }
    }
    return false;
}

// where a search for an open <p> (or <a>) stops: what they can't reach out of
static const dom_tag_t SCOPE[] = {TAG_TABLE, TAG_TD, TAG_TH, TAG_CAPTION, TAG_BUTTON, TAG_HTML, TAG_OTHER};
static const dom_tag_t P_TARGET[] = {TAG_P, TAG_OTHER};
static const dom_tag_t A_TARGET[] = {TAG_A, TAG_OTHER};
static const dom_tag_t LI_TARGET[] = {TAG_LI, TAG_OTHER};
static const dom_tag_t LI_STOPS[] = {TAG_UL, TAG_OL, TAG_TABLE, TAG_OTHER};
static const dom_tag_t DD_TARGET[] = {TAG_DD, TAG_DT, TAG_OTHER};
static const dom_tag_t DD_STOPS[] = {TAG_DL, TAG_TABLE, TAG_OTHER};
static const dom_tag_t TR_TARGET[] = {TAG_TR, TAG_OTHER};
static const dom_tag_t TABLE_STOP[] = {TAG_TABLE, TAG_OTHER};
static const dom_tag_t CELL_TARGET[] = {TAG_TD, TAG_TH, TAG_OTHER};
static const dom_tag_t CELL_STOPS[] = {TAG_TR, TAG_TABLE, TAG_OTHER};
static const dom_tag_t ROWGROUP_TARGET[] = {TAG_THEAD, TAG_TBODY, TAG_TFOOT, TAG_OTHER};
static const dom_tag_t OPTION_TARGET[] = {TAG_OPTION, TAG_OTHER};
static const dom_tag_t OPTION_STOPS[] = {TAG_SELECT, TAG_OTHER};
static const dom_tag_t OPTGROUP_TARGET[] = {TAG_OPTION, TAG_OPTGROUP, TAG_OTHER};

// A start tag ends the elements it can't be inside of (as a browser does it)
static void end_for_start (dom_tag_t tag) {
    if (ends_paragraph(tag)) {
        end_nearest(P_TARGET, SCOPE);
    }
    switch (tag) {
    case TAG_LI:
        end_nearest(LI_TARGET, LI_STOPS);
        break;
    case TAG_DD: case TAG_DT:
        end_nearest(DD_TARGET, DD_STOPS);
        break;
    case TAG_TR:
        end_nearest(TR_TARGET, TABLE_STOP);
        break;
    case TAG_TD: case TAG_TH:
        end_nearest(CELL_TARGET, CELL_STOPS);
        break;
    case TAG_THEAD: case TAG_TBODY: case TAG_TFOOT:
        end_nearest(ROWGROUP_TARGET, TABLE_STOP);
        break;
    case TAG_OPTION:
        end_nearest(OPTION_TARGET, OPTION_STOPS);
        break;
    case TAG_OPTGROUP:
        end_nearest(OPTGROUP_TARGET, OPTION_STOPS);
        break;
    case TAG_A:
        end_nearest(A_TARGET, SCOPE);
        break;
    case TAG_H1: case TAG_H2: case TAG_H3: case TAG_H4: case TAG_H5: case TAG_H6: {
        // a heading can't be inside one
        dom_tag_t open = (dom_tag_t)build.stack[build.top]->tag;
        if (open >= TAG_H1 && open <= TAG_H6) {
            pop_to(build.top);
        }
        break;
    }
    default:
        break;
    }
}

// An end tag: it ends the nearest open element of that name, and what is open inside it. One with no
// element to end is ignored
static void end_element (const char* name, dom_tag_t tag) {
    bool in_table = tag == TAG_TABLE || tag == TAG_TBODY || tag == TAG_THEAD || tag == TAG_TFOOT ||
                    tag == TAG_TR || tag == TAG_TD || tag == TAG_TH || tag == TAG_CAPTION;
    for (int k = build.top; k >= 1; k--) {
        dom_node_t* open = build.stack[k];
        if (open->tag == tag && (tag != TAG_OTHER || scmp(open->name, name) == 0)) {
            open->closed = true;
            pop_to(k);
            return;
        }
        // (an end tag can't reach out of a table, or out of a cell unless it is for something in a table)
        if (open->tag == TAG_TABLE) {
            return;
        }
        if (!in_table && (open->tag == TAG_TD || open->tag == TAG_TH)) {
            return;
        }
    }
}

// Is this a tag whose contents are text, not more tags? (scripts and style sheets, the words of a text box, the title)
static bool holds_text_only (dom_tag_t tag) {
    return tag == TAG_SCRIPT || tag == TAG_STYLE || tag == TAG_TEXTAREA || tag == TAG_TITLE;
}

// Does the text at s start the end tag of this name (</script, any case, and then a > or a space)?
static bool at_end_tag (const char* s, size_t left, const char* name) {
    size_t length = slen(name);
    if (left < length + 3 || s[0] != '<' || s[1] != '/' || strncasecmp(s + 2, name, length) != 0) {
        return false;
    }
    char after = s[2 + length];
    return after == '>' || after == '/' || isspace((unsigned char)after);
}

// Put the text in the tree as a node of the open element
static void add_text (const char* text, size_t length) {
    if (length == 0 || build.failed) {
        return;
    }
    dom_node_t* node = new_node(DOM_TEXT);
    if (node == NULL) {
        build.failed = true;
        return;
    }
    node->text = darena_dup(&tree.arena, text, length);
    append(build.stack[build.top], node);
}

// Read a start tag: s[i] is the < and a letter follows. Makes the element and puts it in the tree. Returns where
// the tag ends (after its >), and says in raw whether its contents are text only
static size_t start_tag (const char* s, size_t n, size_t i, const char** raw) {
    size_t at = i + 1;
    size_t name_start = at;
    while (at < n && !isspace((unsigned char)s[at]) && s[at] != '/' && s[at] != '>') {
        at++;
    }
    char name[40];
    size_t name_length = at - name_start;
    if (name_length >= sizeof(name)) {
        name_length = sizeof(name) - 1;
    }
    for (size_t k = 0; k < name_length; k++) {
        name[k] = (char)tolower((unsigned char)s[name_start + k]);
    }
    name[name_length] = '\0';

    dom_node_t* element = new_node(DOM_ELEMENT);
    if (element == NULL) {
        build.failed = true;
        return n;
    }
    element->name = darena_dup(&tree.arena, name, name_length);
    element->tag = (uint8_t)dom_tag_of(name);

    // the settings: name, name=value, name="value" or name='value'
    dom_attr_t** link = &element->attrs;
    bool self_closing = false;
    int count = 0;
    while (at < n && s[at] != '>') {
        if (isspace((unsigned char)s[at]) || s[at] == '/') {
            self_closing = s[at] == '/';
            at++;
            continue;
        }
        self_closing = false;
        size_t attr_start = at;
        while (at < n && !isspace((unsigned char)s[at]) && s[at] != '=' && s[at] != '>' && s[at] != '/') {
            at++;
        }
        if (at == attr_start) {
            at++;
            continue;
        }
        size_t attr_length = at - attr_start;
        size_t value_start = 0;
        size_t value_length = 0;
        size_t look = at;
        while (look < n && isspace((unsigned char)s[look])) {
            look++;
        }
        if (look < n && s[look] == '=') {
            look++;
            while (look < n && isspace((unsigned char)s[look])) {
                look++;
            }
            if (look < n && (s[look] == '"' || s[look] == '\'')) {
                char quote = s[look++];
                value_start = look;
                while (look < n && s[look] != quote) {
                    look++;
                }
                value_length = look - value_start;
                if (look < n) {
                    look++;
                }
            } else {
                value_start = look;
                while (look < n && !isspace((unsigned char)s[look]) && s[look] != '>') {
                    look++;
                }
                value_length = look - value_start;
            }
            at = look;
        }
        if (count >= 40) {
            continue;
        }
        dom_attr_t* attr = darena_get(&tree.arena, sizeof(dom_attr_t));
        if (attr == NULL) {
            build.failed = true;
            break;
        }
        char* lowered = darena_get(&tree.arena, attr_length + 1);
        if (lowered == NULL) {
            build.failed = true;
            break;
        }
        for (size_t k = 0; k < attr_length; k++) {
            lowered[k] = (char)tolower((unsigned char)s[attr_start + k]);
        }
        attr->name = lowered;
        dsb_clear(&build.scratch);
        dom_decode(&build.scratch, s + value_start, value_length);
        attr->value = darena_dup(&tree.arena, dsb_text(&build.scratch), build.scratch.length);
        *link = attr;
        link = &attr->next;
        count++;
    }
    if (at < n) {
        at++;                                            // the >
    }

    dom_tag_t tag = (dom_tag_t)element->tag;
    end_for_start(tag);
    append(build.stack[build.top], element);
    if (!dom_tag_is_void(tag) && !self_closing && build.top < DOM_DEPTH_MAX - 1) {
        build.stack[++build.top] = element;
        if (holds_text_only(tag)) {
            *raw = element->name;
        }
    }
    return at;
}

// Make the tree for a page of plain text (or HTML to be shown as text): one piece of text, with its lines kept
bool dom_parse_text (const char* text, size_t length) {
    dom_free();
    tree.root = new_node(DOM_ELEMENT);
    if (tree.root == NULL) {
        return false;
    }
    tree.root->name = "#document";
    tree.plain = true;
    for (size_t k = 0; k < length && !tree.leads; k++) {
        tree.leads = (unsigned char)text[k] >= 0xC2 && (unsigned char)text[k] <= 0xF4;
    }
    dom_node_t* node = new_node(DOM_TEXT);
    if (node == NULL) {
        return false;
    }
    node->text = darena_dup(&tree.arena, text, length);
    append(tree.root, node);
    return !tree.arena.failed;
}

// Read HTML into the tree as the children of an element (the root, for a page). Anything it had is left alone
static bool parse_into (dom_node_t* top, const char* html, size_t length) {
    memset(&build, 0, sizeof(build));
    build.stack[0] = top;

    const char* raw = NULL;          // the tag whose text is being read as it is (script...), or NULL
    size_t i = 0;
    while (i < length && !build.failed) {
        if (raw != NULL) {
            // everything up to the end tag of the element is its text
            size_t start = i;
            while (i < length && !at_end_tag(html + i, length - i, raw)) {
                i++;
            }
            add_text(html + start, i - start);
            raw = NULL;
            continue;
        }
        if (html[i] == '<' && i + 1 < length) {
            char next = html[i + 1];
            if (next == '!' && i + 3 < length && html[i + 2] == '-' && html[i + 3] == '-') {
                // a comment: up to -->
                size_t at = i + 4;
                while (at + 2 < length && !(html[at] == '-' && html[at + 1] == '-' && html[at + 2] == '>')) {
                    at++;
                }
                i = at + 2 < length ? at + 3 : length;
                continue;
            }
            if (next == '!' || next == '?' || (next == '/' && (i + 2 >= length || !isalpha((unsigned char)html[i + 2])))) {
                // <!DOCTYPE ...>, <?xml ...?>, and the like: skipped to the >
                while (i < length && html[i] != '>') {
                    i++;
                }
                i++;
                continue;
            }
            if (next == '/') {
                size_t at = i + 2;
                size_t name_start = at;
                while (at < length && !isspace((unsigned char)html[at]) && html[at] != '>' && html[at] != '/') {
                    at++;
                }
                char name[40];
                size_t name_length = at - name_start;
                if (name_length >= sizeof(name)) {
                    name_length = sizeof(name) - 1;
                }
                for (size_t k = 0; k < name_length; k++) {
                    name[k] = (char)tolower((unsigned char)html[name_start + k]);
                }
                name[name_length] = '\0';
                end_element(name, dom_tag_of(name));
                while (at < length && html[at] != '>') {
                    at++;
                }
                i = at + 1;
                continue;
            }
            if (isalpha((unsigned char)next)) {
                i = start_tag(html, length, i, &raw);
                continue;
            }
        }
        // text: up to the next tag (a < that isn't the start of one is only a <)
        size_t start = i;
        i++;
        while (i < length) {
            if (html[i] == '<' && i + 1 < length) {
                char next = html[i + 1];
                if (isalpha((unsigned char)next) || next == '/' || next == '!' || next == '?') {
                    break;
                }
            }
            i++;
        }
        add_text(html + start, i - start);
    }
    dsb_free(&build.scratch);
    return !build.failed && !tree.arena.failed;
}

// Build the tree for this HTML
bool dom_parse (const char* html, size_t length) {
    dom_free();
    tree.root = new_node(DOM_ELEMENT);
    if (tree.root == NULL) {
        return false;
    }
    tree.root->name = "#document";
    tree.plain = memchr(html, '<', length) == NULL;
    dom_note_letters(html, length);
    return parse_into(tree.root, html, length);
}

// Replace an element's children with the nodes of this HTML (as setting innerHTML does)
bool dom_parse_into (dom_node_t* element, const char* html, size_t length) {
    if (element == NULL || element->kind != DOM_ELEMENT) {
        return false;
    }
    // (what was in it is out of the tree now: kept, but nobody's child)
    for (dom_node_t* child = element->first; child != NULL;) {
        dom_node_t* next = child->next;
        child->parent = NULL;
        child->prev = NULL;
        child->next = NULL;
        child = next;
    }
    element->first = NULL;
    element->last = NULL;
    tree.plain = false;
    dom_note_letters(html, length);
    dom_changed();
    return parse_into(element, html, length);
}
