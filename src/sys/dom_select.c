/*
    dom_select.c - finding elements in the tree with CSS selectors (see dom.h)

    A selector is read into a small table first (a list of chains, each a few compounds joined by the combinators
    space, >, + and ~: "ul > li.on a[href]"), then each element is checked against it from the right: it must
    match the last compound, and what the combinator before that says must match the one before. What a compound can
    say is a tag, #id, .class, [attribute tests] and a few : words (see dom.h). A selector that isn't understood
    matches nothing, so a script that uses one we don't have is not told it matched.
*/

#include "dom.h"
#include "dom_internal.h"
#include "../lib/aer_string.h"
#include "../lib/aer_stdlib.h"
#include "../lib/aer_ctype.h"

#define PARTS_MAX     6      // compounds in a chain
#define CHAINS_MAX    6      // chains in a list
#define CLASSES_MAX   3
#define TESTS_MAX     3
#define NOTS_MAX      6

// what a : word asks of an element
enum { P_FIRST = 1, P_LAST = 2, P_ONLY = 4, P_EMPTY = 8, P_CHECKED = 16, P_DISABLED = 32, P_ENABLED = 64, P_ROOT = 128,
       P_LINK = 256, P_NEVER = 512 };

typedef struct {
    char name[28];
    char op;                 // 0: only that it is there, or one of = ~ ^ $ * |
    char value[56];
} test_t;

typedef struct {
    char tag[28];            // "" for any
    char id[48];
    char classes[CLASSES_MAX][28];
    int class_count;
    test_t tests[TESTS_MAX];
    int test_count;
    unsigned pseudo;
    bool has_nth;            // :nth-child(an+b)
    int nth_a;
    int nth_b;
    int not_index;           // :not(...) is another compound, kept in the list's pool: its number, or -1
    char combinator;         // how it is joined to the one before it: space, >, + or ~ (0 for the first)
} compound_t;

typedef struct {
    compound_t parts[PARTS_MAX];
    int count;
} chain_t;

typedef struct {
    chain_t chains[CHAINS_MAX];
    int count;
    compound_t pool[NOTS_MAX];
    int pool_count;
    bool bad;                // it isn't a selector we understand
} selector_t;

// ---- reading a selector ---------------------------------------------------------------------------

// Is the character one a name is made of?
static bool name_char (char c) {
    return isalnum((unsigned char)c) || c == '-' || c == '_' || (unsigned char)c >= 0x80;
}

// Copy a name from the text (and move past it) into out, in small letters if asked
static void read_name (const char** p, char* out, size_t size, bool lower) {
    size_t length = 0;
    while (name_char(**p)) {
        if (length + 1 < size) {
            out[length++] = lower ? (char)tolower((unsigned char)**p) : **p;
        }
        (*p)++;
    }
    out[length] = '\0';
}

// Read the number after nth-child: odd, even, a number or an+b
static bool read_nth (const char* text, int* a, int* b) {
    while (*text == ' ') {
        text++;
    }
    if (strncmp(text, "odd", 3) == 0) {
        *a = 2;
        *b = 1;
        return true;
    }
    if (strncmp(text, "even", 4) == 0) {
        *a = 2;
        *b = 0;
        return true;
    }
    int sign = 1;
    int first = 0;
    bool have = false;
    if (*text == '-' || *text == '+') {
        sign = *text == '-' ? -1 : 1;
        text++;
    }
    while (isdigit((unsigned char)*text)) {
        first = first * 10 + (*text++ - '0');
        have = true;
    }
    if (*text == 'n' || *text == 'N') {
        *a = (have ? first : 1) * sign;
        text++;
        while (*text == ' ') {
            text++;
        }
        int second_sign = 1;
        if (*text == '+' || *text == '-') {
            second_sign = *text == '-' ? -1 : 1;
            text++;
        }
        while (*text == ' ') {
            text++;
        }
        int second = 0;
        while (isdigit((unsigned char)*text)) {
            second = second * 10 + (*text++ - '0');
        }
        *b = second * second_sign;
        return true;
    }
    if (have) {
        *a = 0;
        *b = first * sign;
        return true;
    }
    return false;
}

static bool read_compound (const char** p, compound_t* c, selector_t* sel);

// Read what is inside [ ]: name, or name=value and the like
static bool read_test (const char** p, compound_t* c) {
    (*p)++;                                   // the [
    if (c->test_count >= TESTS_MAX) {
        return false;
    }
    test_t* test = &c->tests[c->test_count++];
    while (**p == ' ') {
        (*p)++;
    }
    read_name(p, test->name, sizeof(test->name), true);
    while (**p == ' ') {
        (*p)++;
    }
    test->op = 0;
    if (**p == '=' ) {
        test->op = '=';
        (*p)++;
    } else if (strchr("~^$*|", **p) != NULL && (*p)[1] == '=') {
        test->op = **p;
        *p += 2;
    }
    if (test->op != 0) {
        while (**p == ' ') {
            (*p)++;
        }
        size_t length = 0;
        if (**p == '"' || **p == '\'') {
            char quote = *(*p)++;
            while (**p != '\0' && **p != quote) {
                if (length + 1 < sizeof(test->value)) {
                    test->value[length++] = **p;
                }
                (*p)++;
            }
            if (**p == quote) {
                (*p)++;
            }
        } else {
            while (**p != '\0' && **p != ']' && **p != ' ') {
                if (length + 1 < sizeof(test->value)) {
                    test->value[length++] = **p;
                }
                (*p)++;
            }
        }
        test->value[length] = '\0';
    }
    while (**p == ' ' || **p == 'i') {        // (a flag to ignore case: not supported, but not a mistake)
        (*p)++;
    }
    if (**p != ']') {
        return false;
    }
    (*p)++;
    return test->name[0] != '\0';
}

// Read a : word
static bool read_pseudo (const char** p, compound_t* c, selector_t* sel) {
    (*p)++;                                   // the :
    if (**p == ':') {
        (*p)++;                               // (the :: of pseudo-elements: nothing matches those)
        c->pseudo |= P_NEVER;
    }
    char word[24];
    read_name(p, word, sizeof(word), true);
    if (scmp(word, "first-child") == 0) {
        c->pseudo |= P_FIRST;
    } else if (scmp(word, "last-child") == 0) {
        c->pseudo |= P_LAST;
    } else if (scmp(word, "only-child") == 0) {
        c->pseudo |= P_ONLY;
    } else if (scmp(word, "empty") == 0) {
        c->pseudo |= P_EMPTY;
    } else if (scmp(word, "checked") == 0) {
        c->pseudo |= P_CHECKED;
    } else if (scmp(word, "disabled") == 0) {
        c->pseudo |= P_DISABLED;
    } else if (scmp(word, "enabled") == 0) {
        c->pseudo |= P_ENABLED;
    } else if (scmp(word, "root") == 0) {
        c->pseudo |= P_ROOT;
    } else if (scmp(word, "link") == 0 || scmp(word, "any-link") == 0) {
        c->pseudo |= P_LINK;
    } else if (scmp(word, "nth-child") == 0 || scmp(word, "not") == 0) {
        if (**p != '(') {
            return false;
        }
        (*p)++;
        if (scmp(word, "not") == 0) {
            if (sel->pool_count >= NOTS_MAX) {
                return false;
            }
            compound_t* inner = &sel->pool[sel->pool_count];
            c->not_index = sel->pool_count++;
            memset(inner, 0, sizeof(*inner));
            inner->not_index = -1;
            while (**p == ' ') {
                (*p)++;
            }
            if (!read_compound(p, inner, sel)) {
                return false;
            }
        } else {
            char argument[24];
            size_t length = 0;
            while (**p != '\0' && **p != ')' && length + 1 < sizeof(argument)) {
                argument[length++] = *(*p)++;
            }
            argument[length] = '\0';
            if (!read_nth(argument, &c->nth_a, &c->nth_b)) {
                return false;
            }
            c->has_nth = true;
        }
        while (**p == ' ') {
            (*p)++;
        }
        if (**p != ')') {
            return false;
        }
        (*p)++;
    } else {
        // (hover, focus, active, visited...: an element is never in those here)
        c->pseudo |= P_NEVER;
    }
    return true;
}

// Read one compound: a tag and what follows it with no space between
static bool read_compound (const char** p, compound_t* c, selector_t* sel) {
    bool any = false;
    c->not_index = -1;
    if (**p == '*') {
        (*p)++;
        any = true;
    } else if (name_char(**p)) {
        read_name(p, c->tag, sizeof(c->tag), true);
        any = true;
    }
    for (;;) {
        if (**p == '#') {
            (*p)++;
            read_name(p, c->id, sizeof(c->id), false);
            any = true;
        } else if (**p == '.') {
            (*p)++;
            if (c->class_count >= CLASSES_MAX) {
                return false;
            }
            read_name(p, c->classes[c->class_count++], sizeof(c->classes[0]), false);
            any = true;
        } else if (**p == '[') {
            if (!read_test(p, c)) {
                return false;
            }
            any = true;
        } else if (**p == ':') {
            if (!read_pseudo(p, c, sel)) {
                return false;
            }
            any = true;
        } else {
            break;
        }
    }
    return any;
}

// Read a whole selector (a list of chains)
static void read_selector (const char* text, selector_t* sel) {
    memset(sel, 0, sizeof(*sel));
    const char* p = text;
    for (;;) {
        while (isspace((unsigned char)*p)) {
            p++;
        }
        if (sel->count >= CHAINS_MAX) {
            sel->bad = true;
            return;
        }
        chain_t* chain = &sel->chains[sel->count++];
        char combinator = 0;
        for (;;) {
            if (chain->count >= PARTS_MAX) {
                sel->bad = true;
                return;
            }
            compound_t* part = &chain->parts[chain->count++];
            part->combinator = combinator;
            if (!read_compound(&p, part, sel)) {
                sel->bad = true;
                return;
            }
            bool spaced = isspace((unsigned char)*p) != 0;
            while (isspace((unsigned char)*p)) {
                p++;
            }
            if (*p == '\0' || *p == ',') {
                break;
            }
            if (*p == '>' || *p == '+' || *p == '~') {
                combinator = *p++;
                while (isspace((unsigned char)*p)) {
                    p++;
                }
            } else if (spaced) {
                combinator = ' ';
            } else {
                sel->bad = true;
                return;
            }
        }
        if (*p == '\0') {
            return;
        }
        p++;                                  // the comma
    }
}

// ---- matching ---------------------------------------------------------------------------------------

// Is this an element of the page (not the root, which is only the page)?
static bool is_element (const dom_node_t* node) {
    return node != NULL && node->kind == DOM_ELEMENT && node->name[0] != '#';
}

// Does the element have this class?
static bool has_class (const dom_node_t* element, const char* wanted) {
    const char* list = dom_attr(element, "class");
    if (list == NULL) {
        return false;
    }
    size_t length = slen(wanted);
    while (*list != '\0') {
        while (isspace((unsigned char)*list)) {
            list++;
        }
        const char* start = list;
        while (*list != '\0' && !isspace((unsigned char)*list)) {
            list++;
        }
        if ((size_t)(list - start) == length && strncmp(start, wanted, length) == 0) {
            return true;
        }
    }
    return false;
}

// Does a setting pass a test?
static bool passes (const dom_node_t* element, const test_t* test) {
    const char* value = dom_attr(element, test->name);
    if (value == NULL) {
        return false;
    }
    size_t length = slen(value);
    size_t wanted = slen(test->value);
    switch (test->op) {
    case 0:
        return true;
    case '=':
        return scmp(value, test->value) == 0;
    case '^':
        return wanted > 0 && strncmp(value, test->value, wanted) == 0;
    case '$':
        return wanted > 0 && length >= wanted && scmp(value + length - wanted, test->value) == 0;
    case '*':
        return wanted > 0 && strstr(value, test->value) != NULL;
    case '|':
        return scmp(value, test->value) == 0 || (strncmp(value, test->value, wanted) == 0 && value[wanted] == '-');
    case '~': {
        const char* at = value;
        while (*at != '\0') {
            while (isspace((unsigned char)*at)) {
                at++;
            }
            const char* start = at;
            while (*at != '\0' && !isspace((unsigned char)*at)) {
                at++;
            }
            if ((size_t)(at - start) == wanted && wanted > 0 && strncmp(start, test->value, wanted) == 0) {
                return true;
            }
        }
        return false;
    }
    default:
        return false;
    }
}

// Which place among its parent's elements it has, counting from 1 (and how many there are)
static int place_of (const dom_node_t* element, int* total) {
    int place = 0;
    int count = 0;
    if (element->parent != NULL) {
        for (const dom_node_t* sibling = element->parent->first; sibling != NULL; sibling = sibling->next) {
            if (sibling->kind == DOM_ELEMENT) {
                count++;
                if (sibling == element) {
                    place = count;
                }
            }
        }
    }
    *total = count;
    return place;
}

// Does the element fit the compound?
static bool fits (const dom_node_t* element, const compound_t* c, const selector_t* sel) {
    if (!is_element(element) || (c->pseudo & P_NEVER)) {
        return false;
    }
    if (c->tag[0] != '\0' && scmp(element->name, c->tag) != 0) {
        return false;
    }
    if (c->id[0] != '\0') {
        const char* id = dom_attr(element, "id");
        if (id == NULL || scmp(id, c->id) != 0) {
            return false;
        }
    }
    for (int i = 0; i < c->class_count; i++) {
        if (!has_class(element, c->classes[i])) {
            return false;
        }
    }
    for (int i = 0; i < c->test_count; i++) {
        if (!passes(element, &c->tests[i])) {
            return false;
        }
    }
    if (c->pseudo & (P_FIRST | P_LAST | P_ONLY) || c->has_nth) {
        int total;
        int place = place_of(element, &total);
        if ((c->pseudo & P_FIRST) && place != 1) {
            return false;
        }
        if ((c->pseudo & P_LAST) && place != total) {
            return false;
        }
        if ((c->pseudo & P_ONLY) && total != 1) {
            return false;
        }
        if (c->has_nth) {
            // an + b = place for some n of 0 or more
            bool good = false;
            if (c->nth_a == 0) {
                good = place == c->nth_b;
            } else {
                int rest = place - c->nth_b;
                good = rest % c->nth_a == 0 && rest / c->nth_a >= 0;
            }
            if (!good) {
                return false;
            }
        }
    }
    if ((c->pseudo & P_EMPTY) && element->first != NULL) {
        return false;
    }
    if ((c->pseudo & P_CHECKED) && dom_attr(element, "checked") == NULL && dom_attr(element, "selected") == NULL) {
        return false;
    }
    if ((c->pseudo & P_DISABLED) && dom_attr(element, "disabled") == NULL) {
        return false;
    }
    if ((c->pseudo & P_ENABLED) && dom_attr(element, "disabled") != NULL) {
        return false;
    }
    if ((c->pseudo & P_ROOT) && !(element->parent != NULL && element->parent->name[0] == '#')) {
        return false;
    }
    if ((c->pseudo & P_LINK) && !(scmp(element->name, "a") == 0 && dom_attr(element, "href") != NULL)) {
        return false;
    }
    if (c->not_index >= 0 && fits(element, &sel->pool[c->not_index], sel)) {
        return false;
    }
    return true;
}

// Does the element end the chain, with what is before it in the places the combinators say?
static bool chain_matches (const dom_node_t* element, const chain_t* chain, int index, const selector_t* sel) {
    if (!fits(element, &chain->parts[index], sel)) {
        return false;
    }
    if (index == 0) {
        return true;
    }
    switch (chain->parts[index].combinator) {
    case '>':
        return is_element(element->parent) && chain_matches(element->parent, chain, index - 1, sel);
    case ' ':
        for (const dom_node_t* above = element->parent; is_element(above); above = above->parent) {
            if (chain_matches(above, chain, index - 1, sel)) {
                return true;
            }
        }
        return false;
    case '+': {
        const dom_node_t* before = element->prev;
        while (before != NULL && before->kind != DOM_ELEMENT) {
            before = before->prev;
        }
        return before != NULL && chain_matches(before, chain, index - 1, sel);
    }
    case '~':
        for (const dom_node_t* before = element->prev; before != NULL; before = before->prev) {
            if (before->kind == DOM_ELEMENT && chain_matches(before, chain, index - 1, sel)) {
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

// Does the element match any chain of the list?
static bool selector_matches (const dom_node_t* element, const selector_t* sel) {
    for (int i = 0; i < sel->count; i++) {
        if (chain_matches(element, &sel->chains[i], sel->chains[i].count - 1, sel)) {
            return true;
        }
    }
    return false;
}

// ---- what dom.h offers ------------------------------------------------------------------------------

// Does the element match the selector?
bool dom_matches (const dom_node_t* element, const char* selector) {
    selector_t* sel = malloc(sizeof(selector_t));
    if (sel == NULL) {
        return false;
    }
    read_selector(selector, sel);
    bool matched = !sel->bad && selector_matches(element, sel);
    free(sel);
    return matched;
}

// Call found for each element under root that matches, in the order of the page
int dom_query (const dom_node_t* root, const char* selector, bool (*found) (dom_node_t* element, void* context), void* context) {
    selector_t* sel = malloc(sizeof(selector_t));
    if (sel == NULL) {
        return 0;
    }
    read_selector(selector, sel);
    int count = 0;
    if (!sel->bad && root != NULL) {
        dom_node_t* node = root->first;
        while (node != NULL) {
            if (node->kind == DOM_ELEMENT && selector_matches(node, sel)) {
                count++;
                if (!found(node, context)) {
                    break;
                }
            }
            // the next in the order of the page: down, else across, else up and across
            if (node->kind == DOM_ELEMENT && node->first != NULL) {
                node = node->first;
                continue;
            }
            while (node != NULL && node->next == NULL) {
                node = node->parent;
                if (node == root) {
                    node = NULL;
                }
            }
            if (node != NULL) {
                node = node->next;
            }
        }
    }
    free(sel);
    return count;
}
