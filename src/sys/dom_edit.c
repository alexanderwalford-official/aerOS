/*
    dom_edit.c - changing the tree, and turning it back into text (see dom.h)

    This is what a script does to a page: make elements and text, put them in places, take them out, change their
    settings, and ask for the HTML or the words of a part. The tree's text is kept as the page said it (with the &...;
    codes it had), so text a script sets is written the same way (& becomes &amp;, < &lt;), and read back with the codes
    read. Nothing is ever given back to the tree's memory: a node taken out is kept until the whole tree goes.
*/

#include "dom.h"
#include "dom_internal.h"
#include "../lib/aer_string.h"
#include "../lib/aer_stdlib.h"
#include "../lib/aer_ctype.h"

// ---- small things ------------------------------------------------------------------------------------

// A copy of the text in the tree's memory
static const char* keep (const char* text, size_t length) {
    return darena_dup(dom_tree_arena(), text, length);
}

// Take a growing text's memory as a string of its own (an empty one if there is none)
static char* take (dsb_t* buffer) {
    if (buffer->text == NULL) {
        char* empty = malloc(1);
        if (empty != NULL) {
            empty[0] = '\0';
        }
        return empty;
    }
    return buffer->text;
}

// Put the text in out as it is written in a page: & as &amp;, < as &lt; and > as &gt;
static void escape_text (dsb_t* out, const char* text) {
    for (; *text != '\0'; text++) {
        if (*text == '&') {
            dsb_add(out, "&amp;", 5);
        } else if (*text == '<') {
            dsb_add(out, "&lt;", 4);
        } else if (*text == '>') {
            dsb_add(out, "&gt;", 4);
        } else {
            dsb_char(out, *text);
        }
    }
}

// Is this a script or a style sheet, whose text is not made of &...; codes?
static bool holds_raw_text (const dom_node_t* element) {
    return element != NULL && element->kind == DOM_ELEMENT && (element->tag == TAG_SCRIPT || element->tag == TAG_STYLE);
}

// ---- making nodes -----------------------------------------------------------------------------------

// A new element (the name in any case)
dom_node_t* dom_create_element (const char* name) {
    dom_node_t* node = dom_new_node(DOM_ELEMENT);
    if (node == NULL) {
        return NULL;
    }
    char lower[40];
    size_t length = 0;
    for (; name[length] != '\0' && length < sizeof(lower) - 1; length++) {
        lower[length] = (char)tolower((unsigned char)name[length]);
    }
    lower[length] = '\0';
    node->name = keep(lower, length);
    node->tag = (uint8_t)dom_tag_of(lower);
    dom_changed();
    return node;
}

// New text, written as a page would (&...; codes are read when it is)
dom_node_t* dom_create_text (const char* text) {
    dom_node_t* node = dom_new_node(DOM_TEXT);
    if (node == NULL) {
        return NULL;
    }
    node->text = keep(text, slen(text));
    dom_note_letters(text, slen(text));
    dom_changed();
    return node;
}

// New text of exactly these characters
dom_node_t* dom_create_plain_text (const char* characters) {
    dsb_t out = { 0 };
    escape_text(&out, characters);
    dom_node_t* node = dom_create_text(dsb_text(&out));
    dsb_free(&out);
    return node;
}

// ---- places ------------------------------------------------------------------------------------------

// Take the node out of its parent
static void detach (dom_node_t* node) {
    if (node->parent == NULL) {
        return;
    }
    if (node->prev != NULL) {
        node->prev->next = node->next;
    } else {
        node->parent->first = node->next;
    }
    if (node->next != NULL) {
        node->next->prev = node->prev;
    } else {
        node->parent->last = node->prev;
    }
    node->parent = NULL;
    node->prev = NULL;
    node->next = NULL;
}

// Take the node out of its parent
void dom_remove (dom_node_t* node) {
    if (node != NULL) {
        detach(node);
        dom_changed();
    }
}

// Is the node the other, or inside it?
static bool is_inside (const dom_node_t* node, const dom_node_t* other) {
    for (; node != NULL; node = node->parent) {
        if (node == other) {
            return true;
        }
    }
    return false;
}

// Put the child in the parent just before another child of it (NULL for last). False if it can't be: a node can't go
// inside itself, or inside what is inside it, and the other must be a child of the parent
bool dom_insert_before (dom_node_t* parent, dom_node_t* child, dom_node_t* before) {
    if (parent == NULL || child == NULL || parent->kind != DOM_ELEMENT || is_inside(parent, child)) {
        return false;
    }
    if (before != NULL && (before->parent != parent || before == child)) {
        return before == child;
    }
    detach(child);
    child->parent = parent;
    if (before == NULL) {
        child->prev = parent->last;
        if (parent->last != NULL) {
            parent->last->next = child;
        } else {
            parent->first = child;
        }
        parent->last = child;
    } else {
        child->next = before;
        child->prev = before->prev;
        if (before->prev != NULL) {
            before->prev->next = child;
        } else {
            parent->first = child;
        }
        before->prev = child;
    }
    dom_changed();
    return true;
}

// Put the child last in the parent
void dom_append (dom_node_t* parent, dom_node_t* child) {
    dom_insert_before(parent, child, NULL);
}

// ---- settings and text -------------------------------------------------------------------------------

// Give an element a setting (the name in any case), or change it
void dom_set_attr (dom_node_t* element, const char* name, const char* value) {
    if (element == NULL || element->kind != DOM_ELEMENT) {
        return;
    }
    char lower[48];
    size_t length = 0;
    for (; name[length] != '\0' && length < sizeof(lower) - 1; length++) {
        lower[length] = (char)tolower((unsigned char)name[length]);
    }
    lower[length] = '\0';
    const char* copy = keep(value, slen(value));
    dom_attr_t** link = &element->attrs;
    while (*link != NULL) {
        if (scmp((*link)->name, lower) == 0) {
            (*link)->value = copy;
            dom_changed();
            return;
        }
        link = &(*link)->next;
    }
    dom_attr_t* attr = darena_get(dom_tree_arena(), sizeof(dom_attr_t));
    if (attr == NULL) {
        return;
    }
    attr->name = keep(lower, length);
    attr->value = copy;
    *link = attr;
    dom_changed();
}

// Take a setting away
void dom_remove_attr (dom_node_t* element, const char* name) {
    if (element == NULL || element->kind != DOM_ELEMENT) {
        return;
    }
    for (dom_attr_t** link = &element->attrs; *link != NULL; link = &(*link)->next) {
        if (strcasecmp((*link)->name, name) == 0) {
            *link = (*link)->next;
            dom_changed();
            return;
        }
    }
}

// The characters of a text node
void dom_set_text (dom_node_t* text_node, const char* characters) {
    if (text_node == NULL || text_node->kind != DOM_TEXT) {
        return;
    }
    if (holds_raw_text(text_node->parent)) {
        text_node->text = keep(characters, slen(characters));
    } else {
        dsb_t out = { 0 };
        escape_text(&out, characters);
        text_node->text = keep(dsb_text(&out), out.length);
        dsb_free(&out);
    }
    dom_note_letters(characters, slen(characters));
    dom_changed();
}

// Replace an element's children with one piece of text
bool dom_set_text_content (dom_node_t* element, const char* characters) {
    if (element == NULL || element->kind != DOM_ELEMENT) {
        return false;
    }
    while (element->first != NULL) {
        detach(element->first);
    }
    dom_changed();
    if (characters[0] == '\0') {
        return true;
    }
    dom_node_t* text;
    if (holds_raw_text(element)) {
        text = dom_create_text(characters);
    } else {
        text = dom_create_plain_text(characters);
    }
    if (text == NULL) {
        return false;
    }
    dom_append(element, text);
    return true;
}

// ---- copies ------------------------------------------------------------------------------------------

// A copy of a node (and what is inside it, if deep), in no place yet
dom_node_t* dom_clone (const dom_node_t* node, bool deep) {
    dom_node_t* copy = dom_new_node(node->kind);
    if (copy == NULL) {
        return NULL;
    }
    copy->tag = node->tag;
    copy->name = node->name;
    copy->text = node->text;
    dom_attr_t** link = &copy->attrs;
    for (const dom_attr_t* a = node->attrs; a != NULL; a = a->next) {
        dom_attr_t* attr = darena_get(dom_tree_arena(), sizeof(dom_attr_t));
        if (attr == NULL) {
            break;
        }
        attr->name = a->name;
        attr->value = a->value;
        *link = attr;
        link = &attr->next;
    }
    if (deep) {
        for (const dom_node_t* child = node->first; child != NULL; child = child->next) {
            dom_node_t* child_copy = dom_clone(child, true);
            if (child_copy != NULL) {
                dom_append(copy, child_copy);
            }
        }
    }
    dom_changed();
    return copy;
}

// ---- reading it back ---------------------------------------------------------------------------------

// Put a node's characters (the text under it) in out
static void collect_text (const dom_node_t* node, dsb_t* out) {
    if (node->kind == DOM_TEXT) {
        if (holds_raw_text(node->parent)) {
            dsb_add(out, node->text, slen(node->text));
        } else {
            dom_decode(out, node->text, slen(node->text));
        }
        return;
    }
    for (const dom_node_t* child = node->first; child != NULL; child = child->next) {
        collect_text(child, out);
    }
}

// A node's text as characters
char* dom_text_content (const dom_node_t* node) {
    dsb_t out = { 0 };
    collect_text(node, &out);
    return take(&out);
}

// A text node's characters
char* dom_text_of (const dom_node_t* text_node) {
    return dom_text_content(text_node);
}

// Put a node as HTML in out (itself too, if outer)
static void write_html (const dom_node_t* node, bool outer, dsb_t* out) {
    if (node->kind == DOM_TEXT) {
        dsb_add(out, node->text, slen(node->text));
        return;
    }
    bool is_root = node->parent == NULL && node->name != NULL && node->name[0] == '#';
    if (outer && !is_root) {
        dsb_char(out, '<');
        dsb_add(out, node->name, slen(node->name));
        for (const dom_attr_t* a = node->attrs; a != NULL; a = a->next) {
            dsb_char(out, ' ');
            dsb_add(out, a->name, slen(a->name));
            dsb_add(out, "=\"", 2);
            for (const char* c = a->value; *c != '\0'; c++) {
                if (*c == '&') {
                    dsb_add(out, "&amp;", 5);
                } else if (*c == '"') {
                    dsb_add(out, "&quot;", 6);
                } else {
                    dsb_char(out, *c);
                }
            }
            dsb_char(out, '"');
        }
        dsb_char(out, '>');
        if (dom_tag_is_void((dom_tag_t)node->tag)) {
            return;
        }
    }
    for (const dom_node_t* child = node->first; child != NULL; child = child->next) {
        write_html(child, true, out);
    }
    if (outer && !is_root) {
        dsb_add(out, "</", 2);
        dsb_add(out, node->name, slen(node->name));
        dsb_char(out, '>');
    }
}

// A node as HTML
char* dom_to_html (const dom_node_t* node, bool outer) {
    dsb_t out = { 0 };
    write_html(node, outer, &out);
    return take(&out);
}
