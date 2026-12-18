/*
    bi_dom.c
    AerLang's built-ins for reading a web page's HTML in C (sys/dom.h): domload(html) builds the page's tree,
    domread(...) reads from it what a browser shows (the words and what is between them, the links, the
    pictures, the forms and their boxes), and domfree() gives it back. It is browsgui.aer's read_html() as
    machine code: the same atoms (the browsers' layout() lays them out), much faster on big pages.

    How a built-in works, and how to add one, is at the top of builtins.h.
*/

#include "builtins.h"
#include "../sys/dom.h"
#include "../sys/jsdom.h"
#include "../lib/aer_string.h"
#include "../lib/aer_stdlib.h"

// A string value for a C string
static value_t text_value (const char* text) {
    return aer_string(text, (uint32_t)slen(text));
}

// An atom as the list the browsers' layout() takes: ["w", word, space, size, bold, colour, link], ["br"]... With
// nodes, a word, picture or box has the number of its element on the end, for what a click on it should be told
static value_t atom_value (const dom_atom_t* atom, bool nodes) {
    static const char* const PLAIN[] = { "br", NULL, NULL, "gap", "rule", "nl", "bul", NULL, NULL, "tab" };
    value_t list = aer_list(7);
    switch (atom->kind) {
    case A_WORD:
        aer_list_push(list.as.obj, text_value("w"));
        aer_list_push(list.as.obj, text_value(atom->text));
        aer_list_push(list.as.obj, aer_bool(atom->space));
        aer_list_push(list.as.obj, aer_int(atom->size));
        aer_list_push(list.as.obj, aer_bool(atom->bold));
        aer_list_push(list.as.obj, aer_int(atom->colour));
        aer_list_push(list.as.obj, aer_int(atom->link));
        if (nodes) {
            aer_list_push(list.as.obj, aer_int(atom->node));
        }
        break;
    case A_PAD:
        aer_list_push(list.as.obj, text_value("pad"));
        aer_list_push(list.as.obj, aer_int(atom->n));
        break;
    case A_PRE:
        aer_list_push(list.as.obj, text_value("pre"));
        aer_list_push(list.as.obj, aer_bool(atom->flag));
        break;
    case A_IMG:
        aer_list_push(list.as.obj, text_value("img"));
        aer_list_push(list.as.obj, aer_int(atom->n));
        aer_list_push(list.as.obj, aer_int(atom->link));
        if (nodes) {
            aer_list_push(list.as.obj, aer_int(atom->node));
        }
        break;
    case A_ALIGN:
        aer_list_push(list.as.obj, text_value("align"));
        aer_list_push(list.as.obj, aer_bool(atom->flag));
        break;
    case A_INDENT:
        aer_list_push(list.as.obj, text_value("indent"));
        aer_list_push(list.as.obj, aer_int(atom->n));
        break;
    case A_ANCHOR:
        aer_list_push(list.as.obj, text_value("anchor"));
        aer_list_push(list.as.obj, text_value(atom->text));
        break;
    case A_FIELD:
        aer_list_push(list.as.obj, text_value("field"));
        aer_list_push(list.as.obj, aer_int(atom->n));
        if (nodes) {
            aer_list_push(list.as.obj, aer_int(atom->node));
        }
        break;
    default:
        aer_list_push(list.as.obj, text_value(PLAIN[atom->kind]));
        break;
    }
    return list;
}

// A box or button as browsgui.aer's fields have them: [form, kind, name, value, label, ticked?, columns, choices,
// choice], each choice [what is sent, its words]. With nodes, the number of its element is on the end
static value_t field_value (const dom_page_t* page, const dom_field_t* field, bool nodes) {
    value_t list = aer_list(10);
    aer_list_push(list.as.obj, aer_int(field->form));
    aer_list_push(list.as.obj, text_value(field->kind));
    aer_list_push(list.as.obj, text_value(field->name));
    aer_list_push(list.as.obj, text_value(field->value));
    aer_list_push(list.as.obj, text_value(field->label));
    aer_list_push(list.as.obj, aer_bool(field->on));
    aer_list_push(list.as.obj, aer_int(field->cols));
    value_t options = aer_list((uint32_t)field->option_count);
    for (int i = 0; i < field->option_count; i++) {
        const dom_option_t* option = &page->options[field->first_option + i];
        value_t choice = aer_list(2);
        aer_list_push(choice.as.obj, option->value == NULL ? aer_nil() : text_value(option->value));
        aer_list_push(choice.as.obj, text_value(option->label));
        aer_list_push(options.as.obj, choice);
    }
    aer_list_push(list.as.obj, options);
    aer_list_push(list.as.obj, aer_int(field->picked));
    if (nodes) {
        aer_list_push(list.as.obj, aer_int(field->node));
    }
    return list;
}

// domload(html) or domload(text, true): read a page's HTML into a tree (the one before is forgotten). With true
// the text is not HTML: it is shown as it is, with its lines kept. Gives back how many nodes (elements and pieces
// of text) the tree has
value_t bi_domload (int argc, value_t* argv, int line) {
    aer_object_t* html = str_arg(argv, 0, line, "domload");
    jsdom_close();                      // (the page's scripts, if any, were for the tree there was)
    if (argc > 1 && aer_truthy(argv[1])) {
        dom_parse_text(html->data.chars, html->length);
    } else {
        dom_parse(html->data.chars, html->length);
    }
    return aer_int(dom_node_count());
}

// domread(address, visited, colours): read the page from the tree. address is where it came from (its links
// are worked out from that), visited the list of addresses already opened (their links are another colour),
// and colours the numbers for [text, link, visited link, heading, code, quote]. Gives back
// [title, base address, atoms, links, pictures, forms, fields]: the same lists browsgui.aer's read_html makes.
// With a fourth argument of true each word, picture and box (and field) also has the number of its element on the end, and a
// list of the numbers of the links' elements comes after the others. nil if there is no tree
value_t bi_domread (int argc, value_t* argv, int line) {
    (void)argc;
    aer_object_t* address = str_arg(argv, 0, line, "domread");
    aer_object_t* visited = list_arg(argv, 1, line, "domread");
    aer_object_t* colours = list_arg(argv, 2, line, "domread");
    bool nodes = argc > 3 && aer_truthy(argv[3]);
    if (colours->length < 6) {
        aer_error(line, "domread's colours are a list of 6 numbers: text, link, visited link, heading, code and quote");
    }
    for (int i = 0; i < 6; i++) {
        if (colours->data.items[i].type != V_INT) {
            aer_error(line, "domread's colours are a list of 6 numbers: text, link, visited link, heading, code and quote");
        }
    }
    if (dom_root() == NULL) {
        return aer_nil();
    }

    const char** seen = malloc(sizeof(const char*) * (visited->length + 1));
    int seen_count = 0;
    for (uint32_t i = 0; seen != NULL && i < visited->length; i++) {
        if (visited->data.items[i].type == V_STR) {
            seen[seen_count++] = visited->data.items[i].as.obj->data.chars;
        }
    }
    dom_options_t options = {
        .address = address->data.chars,
        .visited = seen,
        .visited_count = seen_count,
        .text_colour = colours->data.items[0].as.i,
        .link_colour = colours->data.items[1].as.i,
        .visited_colour = colours->data.items[2].as.i,
        .heading_colour = colours->data.items[3].as.i,
        .code_colour = colours->data.items[4].as.i,
        .quote_colour = colours->data.items[5].as.i
    };
    dom_page_t page;
    dom_read(&options, &page);
    free(seen);

    value_t answer = aer_list(8);
    aer_list_push(answer.as.obj, text_value(page.title));
    aer_list_push(answer.as.obj, text_value(page.base));
    value_t atoms = aer_list((uint32_t)page.atom_count);
    for (int i = 0; i < page.atom_count; i++) {
        aer_list_push(atoms.as.obj, atom_value(&page.atoms[i], nodes));
    }
    aer_list_push(answer.as.obj, atoms);
    value_t links = aer_list((uint32_t)page.link_count);
    for (int i = 0; i < page.link_count; i++) {
        aer_list_push(links.as.obj, text_value(page.links[i].address));
    }
    aer_list_push(answer.as.obj, links);
    value_t images = aer_list((uint32_t)page.image_count);
    for (int i = 0; i < page.image_count; i++) {
        // [address, alt text, its bytes (not fetched yet), width, height]
        value_t image = aer_list(5);
        aer_list_push(image.as.obj, text_value(page.images[i].source));
        aer_list_push(image.as.obj, text_value(page.images[i].alt));
        aer_list_push(image.as.obj, aer_nil());
        aer_list_push(image.as.obj, aer_int(0));
        aer_list_push(image.as.obj, aer_int(0));
        aer_list_push(images.as.obj, image);
    }
    aer_list_push(answer.as.obj, images);
    value_t forms = aer_list((uint32_t)page.form_count);
    for (int i = 0; i < page.form_count; i++) {
        value_t form = aer_list(3);
        aer_list_push(form.as.obj, text_value(page.forms[i].action));
        aer_list_push(form.as.obj, text_value(page.forms[i].method));
        if (nodes) {
            aer_list_push(form.as.obj, aer_int(page.forms[i].node));
        }
        aer_list_push(forms.as.obj, form);
    }
    aer_list_push(answer.as.obj, forms);
    value_t fields = aer_list((uint32_t)page.field_count);
    for (int i = 0; i < page.field_count; i++) {
        aer_list_push(fields.as.obj, field_value(&page, &page.fields[i], nodes));
    }
    aer_list_push(answer.as.obj, fields);
    if (nodes) {
        value_t link_nodes = aer_list((uint32_t)page.link_count);
        for (int i = 0; i < page.link_count; i++) {
            aer_list_push(link_nodes.as.obj, aer_int(page.links[i].node));
        }
        aer_list_push(answer.as.obj, link_nodes);
    }
    dom_page_free(&page);
    return answer;
}

// domversion(): a number that is one more each time the page's tree is changed (by a script), to see if it has been since the page was read
value_t bi_domversion (int argc, value_t* argv, int line) {
    (void)argc;
    (void)argv;
    (void)line;
    return aer_int(dom_version());
}

// domhtml(node): the HTML of a node of the tree (1 is the whole page), as it is now, to look at what scripts made of the page
value_t bi_domhtml (int argc, value_t* argv, int line) {
    (void)argc;
    dom_node_t* node = dom_node_by_id(int_arg(argv, 0, line, "domhtml"));
    if (node == NULL) {
        return aer_nil();
    }
    char* html = dom_to_html(node, true);
    value_t answer = text_value(html != NULL ? html : "");
    free(html);
    return answer;
}

// domfree(): forget the page's tree and give its memory back
value_t bi_domfree (int argc, value_t* argv, int line) {
    (void)argc;
    (void)argv;
    (void)line;
    jsdom_close();
    dom_free();
    return aer_nil();
}
