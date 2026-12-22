#include "schem_symbol.h"
#include "inspect.h"
#include "symbol_children.h"
#include "text.h"

/* Compare the definition of the sheets with the text of its library, which was
 * read again. The library can have a derived symbol, and the sheet has one flat
 * definition. This module does not write a definition: it finds each group of
 * one side on the other side. */

enum { MAX_LINKS = CP_KLIB_MAX_ALIAS_DEPTH + 1, GROUP_TOKENS = 1048576 };

/* A part of a text. */
typedef struct {
    const char *text;
    size_t start;
    size_t end;
} Range;

typedef struct {
    const char *library;
    Range links[MAX_LINKS];
    size_t depth;
    Range sheet;
} Pair;

static bool same_tokens(const Range *a, const Range *b)
{
    CpSexprReader left;
    CpSexprReader right;
    if (!cp_sexpr_reader_init(&left, &a->text[a->start], a->end - a->start,
                              (size_t)GROUP_TOKENS)
        || !cp_sexpr_reader_init(&right, &b->text[b->start], b->end - b->start,
                                 (size_t)GROUP_TOKENS)) {
        return false;
    }
    for (size_t step = 0U; step < (size_t)GROUP_TOKENS; ++step) {
        CpSexprToken x;
        CpSexprToken y;
        if (!cp_sexpr_reader_next(&left, &x)
            || !cp_sexpr_reader_next(&right, &y) || x.kind != y.kind) {
            return false;
        }
        if (x.kind == CP_SEXPR_TOKEN_EOF) {
            return true;
        }
        size_t i = 0U;
        while (i < x.len && i < y.len
               && left.text[x.start + i] == right.text[y.start + i]) {
            i++;
        }
        if (i != x.len || i != y.len) {
            return false;
        }
    }
    return false;
}

/* The next group that is not a property and not the name of the base. */
static CpKlibStatus next_body(CpSymbolChildren *c, CpSymbolChild *child)
{
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX && status == CP_KLIB_OK;
         ++i) {
        status = cp_children_next(c, child);
        if (status == CP_KLIB_OK && !cp_text_is(child->word, "property")
            && !cp_text_is(child->word, "extends")) {
            return CP_KLIB_OK;
        }
    }
    return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
}

/* The text of a nested name after its base: _1_1 of NAME_1_1. */
static const char *suffix(const char *name)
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

/* A nested symbol has the name of its owner, so only the rest is equal. */
static bool same_group(const Pair *p, const CpSymbolChild *own,
                       const CpSymbolChild *other)
{
    bool nested = cp_text_is(own->word, "symbol");
    const Range left = {p->sheet.text, nested ? own->name_end : own->start,
                        nested ? own->end - 1U : own->end};
    const Range right = {p->library, nested ? other->name_end : other->start,
                         nested ? other->end - 1U : other->end};
    return (bool)(cp_text_is(own->word, other->word)
                  && (!nested || cp_text_is(suffix(own->name),
                                            suffix(other->name)))
                  && same_tokens(&left, &right));
}

/* The graphics, pins and statements are those of the last base. */
static bool same_body(const Pair *p)
{
    CpSymbolChildren sheet;
    CpSymbolChildren base;
    const Range *last = &p->links[p->depth - 1U];
    if (!cp_children_open(&sheet, p->sheet.text, p->sheet.start, p->sheet.end)
        || !cp_children_open(&base, p->library, last->start, last->end)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX; ++i) {
        CpSymbolChild own;
        CpSymbolChild other;
        CpKlibStatus left = next_body(&sheet, &own);
        CpKlibStatus right = next_body(&base, &other);
        if (left != right || (left != CP_KLIB_OK && left != CP_KLIB_END)) {
            return false;
        }
        if (left == CP_KLIB_END) {
            return true;
        }
        if (!same_group(p, &own, &other)) {
            return false;
        }
    }
    return false;
}

/* Properties */

static bool find_property(const Range *definition, const char *name,
                          CpSymbolChild *out)
{
    CpSymbolChildren c;
    CpKlibStatus status = cp_children_open(&c, definition->text,
        definition->start, definition->end) ? CP_KLIB_OK : CP_KLIB_MALFORMED;
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX && status == CP_KLIB_OK;
         ++i) {
        status = cp_children_next(&c, out);
        if (status == CP_KLIB_OK && cp_text_is(out->word, "property")
            && cp_text_is(out->name, name)) {
            return true;
        }
    }
    return false;
}

static bool standard_field(const char *name)
{
    static const char *const names[] = {"Reference", "Value", "Footprint",
        "Datasheet", "Description", "ki_keywords", "ki_fp_filters"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_text_is(name, names[i])) {
            return true;
        }
    }
    return false;
}

/* The property that applies: the one of the first link, or of a later link if
 * a standard field is empty. */
static bool property_applies(const Pair *p, const CpSymbolChild *own)
{
    CpSymbolChild found;
    CpSymbolChild item;
    bool any = false;
    cp_zero_bytes(&item, sizeof item);
    for (size_t i = 0U; i < p->depth; ++i) {
        if (!find_property(&p->links[i], own->name, &found)) {
            continue;
        }
        item = found;
        any = true;
        if (!found.empty || !standard_field(own->name)) {
            break;
        }
    }
    const Range left = {p->sheet.text, own->start, own->end};
    const Range right = {p->library, item.start, item.end};
    return (bool)(any && same_tokens(&left, &right));
}

/* Compare each property of one definition with the other side. */
static bool each_property(const Pair *p, const Range *from, bool sheet)
{
    CpSymbolChildren c;
    if (!cp_children_open(&c, from->text, from->start, from->end)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX; ++i) {
        CpSymbolChild child;
        CpSymbolChild other;
        CpKlibStatus status = cp_children_next(&c, &child);
        if (status != CP_KLIB_OK) {
            return (bool)(status == CP_KLIB_END);
        }
        if (cp_text_is(child.word, "property")
            && !(sheet ? property_applies(p, &child)
                       : find_property(&p->sheet, child.name, &other))) {
            return false;
        }
    }
    return false;
}

static bool same_properties(const Pair *p)
{
    if (!each_property(p, &p->sheet, true)) {
        return false;
    }
    for (size_t i = 0U; i < p->depth; ++i) {
        if (!each_property(p, &p->links[i], false)) {
            return false;
        }
    }
    return true;
}

/* Library */

/* Find the symbol in the library and keep the name of its base. */
static bool find_link(Pair *p, size_t length, char name[CP_LIB_ID_CAP],
                      CpKlibSymbol *symbol)
{
    CpKlibReader reader;
    CpKlibStatus status = cp_klib_reader_init(&reader, p->library, length);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_SYMBOLS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_klib_reader_next(&reader, symbol);
        if (status == CP_KLIB_OK && cp_text_is(symbol->name, name)) {
            p->links[p->depth] =
                (Range){p->library, symbol->start, symbol->end};
            p->depth++;
            return cp_copy(name, CP_LIB_ID_CAP, symbol->extends);
        }
    }
    return false;
}

static bool find_links(Pair *p, size_t length, const char *name,
                       CpKlibSymbol *symbol)
{
    char next[CP_LIB_ID_CAP];
    if (!cp_copy(next, sizeof next, name)) {
        return false;
    }
    while (next[0] != '\0') {
        if (p->depth >= (size_t)MAX_LINKS
            || !find_link(p, length, next, symbol)) {
            return false;
        }
    }
    return true;
}

bool cp_symbol_match_library(const CpSchematic *design, size_t index, // NOLINT(bugprone-easily-swappable-parameters)
                             size_t length, CpPartWork *work)
{
    if (design == NULL || work == NULL || index > design->part_count) {
        return false;
    }
    const CpSchemPart *part = &design->parts[index];
    Pair p;
    cp_zero_bytes(&p, sizeof p);
    p.library = work->text;
    p.sheet = (Range){design->definitions, part->embedded.start,
                      part->embedded.start + part->embedded.length};
    return (bool)(part->embedded.length > 0U
        && find_links(&p, length, part->symbol_name, &work->symbol)
        && same_body(&p) && same_properties(&p));
}
