#include "symbol_children.h"
#include "text.h"

bool cp_children_open(CpSymbolChildren *c, const char *text, size_t start, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t end)
{
    char name[CP_LIB_ID_CAP];
    c->base = start;
    c->text = &text[start];
    return (bool)(cp_walk_open(&c->reader, c->text, end - start, "symbol")
                      == CP_KLIB_OK
                  && cp_walk_text(&c->reader, name, sizeof name) == CP_KLIB_OK);
}

/* Read the name and the value state of a property. A private property has one
 * more word. */
static CpKlibStatus read_name(CpSexprReader *r, CpSymbolChild *child)
{
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(r, &token);
    if (status == CP_KLIB_OK && cp_sexpr_token_is(r, &token, "private")) {
        status = cp_walk_next(r, &token);
    }
    if (status != CP_KLIB_OK
        || cp_sexpr_token_text(r, &token, child->name, sizeof child->name)
            != CP_SEXPR_OK) {
        return CP_KLIB_MALFORMED;
    }
    child->name_end = r->pos;
    if (!cp_text_is(child->word, "property")) {
        return CP_KLIB_OK;
    }
    status = cp_walk_next(r, &token);
    child->empty = (bool)(status == CP_KLIB_OK
                          && token.kind == CP_SEXPR_TOKEN_STRING
                          && token.len == 0U);
    return status;
}

CpKlibStatus cp_children_next(CpSymbolChildren *c, CpSymbolChild *child)
{
    CpSexprReader *r = &c->reader;
    size_t before = r->pos;
    cp_zero_bytes(child, sizeof *child);
    CpKlibStatus status = cp_walk_child(r, child->word);
    if (status != CP_KLIB_OK) {
        return status;
    }
    size_t start = before;
    while (start < r->pos && c->text[start] != '(') {
        if (c->text[start] != ' ' && c->text[start] != '\t'
            && c->text[start] != '\n' && c->text[start] != '\r') {
            return CP_KLIB_MALFORMED;
        }
        start++;
    }
    if (cp_text_is(child->word, "property")
        || cp_text_is(child->word, "symbol")) {
        status = read_name(r, child);
    }
    status = status == CP_KLIB_OK ? cp_walk_skip(r, 2U) : status;
    child->start = c->base + start;
    child->end = c->base + r->pos;
    child->name_end += c->base;
    return status;
}

const char *cp_children_unit_suffix(const char *name)
{
    size_t at = 0U;
    size_t last = 0U;
    size_t before = 0U;
    for (; name[at] != '\0'; ++at) {
        if (name[at] == '_') {
            before = last;
            last = at;
        }
    }
    return &name[before];
}
