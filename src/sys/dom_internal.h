/*
    dom_internal.h - what dom.c (the tree and the text rules) shares with dom_read.c (the page read from
    the tree). Only those two files use it: the rest of AerOS uses dom.h.
*/
#ifndef DOM_INTERNAL_H
#define DOM_INTERNAL_H

#include "dom.h"

// ---- the tags that do something (any other tag is TAG_OTHER) ----------------------------------

typedef enum {
    TAG_OTHER = 0,
    TAG_A, TAG_ARTICLE, TAG_B, TAG_BASE, TAG_BLOCKQUOTE, TAG_BODY, TAG_BR, TAG_BUTTON, TAG_CAPTION, TAG_CENTER,
    TAG_CODE, TAG_DD, TAG_DIALOG, TAG_DIV, TAG_DL, TAG_DT, TAG_FIGCAPTION, TAG_FIGURE, TAG_FOOTER, TAG_FORM,
    TAG_H1, TAG_H2, TAG_H3, TAG_H4, TAG_H5, TAG_H6, TAG_HEAD, TAG_HEADER, TAG_HR, TAG_HTML, TAG_IMG, TAG_INPUT,
    TAG_KBD, TAG_LI, TAG_MAIN, TAG_NAV, TAG_NOSCRIPT, TAG_OL, TAG_OPTGROUP, TAG_OPTION, TAG_P, TAG_PRE,
    TAG_SAMP, TAG_SCRIPT, TAG_SECTION, TAG_SELECT, TAG_SPAN, TAG_STRONG, TAG_STYLE, TAG_SVG, TAG_TABLE,
    TAG_TBODY, TAG_TD, TAG_TEMPLATE, TAG_TEXTAREA, TAG_TFOOT, TAG_TH, TAG_THEAD, TAG_TITLE, TAG_TR, TAG_TT,
    TAG_UL,
    // the ones that are only there to be recognised (they have no end tag, or end other tags)
    TAG_VOID,                 // a tag with no end tag and nothing inside it: meta, link, area, col, source, wbr...
    TAG_BLOCK                 // address, aside, details, dir, fieldset, hgroup, menu: ends a <p>, does nothing else
} dom_tag_t;

// ---- somewhere to put memory: a growing heap of chunks, all freed together ---------------------

typedef struct darena_chunk {
    struct darena_chunk* next;
    size_t used;
    size_t size;
} darena_chunk_t;

typedef struct {
    darena_chunk_t* first;
    size_t total;
    bool failed;              // it ran out (of the limit, or of memory)
} darena_t;

void* darena_get (darena_t* arena, size_t size);                         // zeroed, or NULL if it ran out
const char* darena_dup (darena_t* arena, const char* text, size_t length);   // a copy as a 0 ended string ("" if it ran out)
void darena_free (darena_t* arena);

// ---- text that grows ---------------------------------------------------------------------------

typedef struct {
    char* text;
    size_t length;
    size_t capacity;
    bool failed;
} dsb_t;

void dsb_clear (dsb_t* buffer);                              // empty it (keeping its memory)
void dsb_add (dsb_t* buffer, const char* text, size_t length);
void dsb_char (dsb_t* buffer, char c);
const char* dsb_text (dsb_t* buffer);                        // what is in it, 0 ended (never NULL)
void dsb_free (dsb_t* buffer);

// ---- the rules for a page's words (the same ones browsgui.aer's squash, decode and plain_letters have) ---

// the &...; codes in the text swapped for what they stand for (letters the font has: &eacute; is e)
void dom_decode (dsb_t* out, const char* text, size_t length);

// every run of spaces, tabs and line breaks turned into one space, as HTML does. A space at the start or end
// is kept (as one): "with <b>bold</b> text" still has its spaces
void dom_squash (dsb_t* out, const char* text, size_t length);

// the UTF-8 letters in text (curly quotes, dashes, accents...) turned into what the screen's font has: a plain
// letter for an accented one, a short form for the rest, and a ? (a run of them as one) for what has none
void dom_letters (dsb_t* out, const char* text, size_t length);

// a tag's number, from its name in small letters
dom_tag_t dom_tag_of (const char* name);

// does this tag have no end tag, and nothing inside it (<br>, <img>, <input>...)?
bool dom_tag_is_void (dom_tag_t tag);

// for dom_edit.c: make a node of the tree (it is not in any place yet), and say the tree was changed
dom_node_t* dom_new_node (dom_kind_t kind);
darena_t* dom_tree_arena (void);
void dom_changed (void);
void dom_note_letters (const char* text, size_t length);   // text has UTF-8 letters in it, if it does: the page does

// about the page the tree was made from
bool dom_has_letters (void);    // it has UTF-8 letters, so its words go through dom_letters
bool dom_is_plain (void);       // it has no tags: it is text, with its lines kept

#endif /* DOM_INTERNAL_H */
