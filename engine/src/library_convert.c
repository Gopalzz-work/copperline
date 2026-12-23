#include "library_convert.h"
#include <stdint.h>
#include "part_record.h"
#include "symbol_children.h"
#include "text.h"

/* A definition in the text of its library. */
typedef struct {
    const char *text;
    size_t start;
    size_t end;
} Side;

static bool word_is(const CpSexprReader *r, const CpSexprToken *token,
                    const char *word)
{
    return (bool)(token->kind == CP_SEXPR_TOKEN_ATOM
                  && cp_sexpr_token_is(r, token, word));
}

/* Groups without a meaning of their own in a comparison of two formats. */
static bool format_group(const CpSexprReader *r, const CpSexprToken *token)
{
    return (bool)(word_is(r, token, "show_name")
                  || word_is(r, token, "do_not_autoplace")
                  || word_is(r, token, "id"));
}

enum { OWNER_DEPTH = 64 };

typedef struct {
    CpSexprReader reader;
    uint64_t hash;
    /* The hash after the first word of each open group. It names the group
     * that a hide belongs to. */
    uint64_t owner[OWNER_DEPTH];
    uint64_t hidden;
    unsigned effects; /* The depth of the open effects group, or 0. */
    unsigned skip;    /* The depth of the group to skip, or 0. */
    bool open;        /* An opening parenthesis is not in the hash yet. */
    bool hide_group;
    bool pin_text;    /* The next text is the name or the number of a pin. */
    bool deep;
} Canonical;

/* Before KiCad 10, "~" was the text of a pin without a name or a number. */
static bool no_pin_text(const Canonical *c, const CpSexprToken *token)
{
    return (bool)(c->pin_text && token->kind == CP_SEXPR_TOKEN_STRING
                  && token->len == 1U && c->reader.text[token->start] == '~');
}

static void add_token(Canonical *c, const CpSexprToken *token)
{
    const unsigned char kind = (unsigned char)token->kind;
    size_t length = no_pin_text(c, token) ? 0U : token->len;
    cp_hash_fnv1a_update(&c->hash, &kind, 1U);
    cp_hash_fnv1a_update(&c->hash,
        (const unsigned char *)&c->reader.text[token->start], length);
    /* Two neighbour tokens stay apart. */
    cp_hash_fnv1a_update(&c->hash, &kind, 1U);
}

static void flush_open(Canonical *c)
{
    static const unsigned char open = 0xFFU;
    if (c->open) {
        cp_hash_fnv1a_update(&c->hash, &open, 1U);
        c->open = false;
    }
}

/* A hide in effects belongs to the group around effects. */
static void add_hidden(Canonical *c, unsigned depth)
{
    unsigned owner = (depth > 0U && depth == c->effects) ? depth - 1U : depth;
    if (owner >= (unsigned)OWNER_DEPTH) {
        c->deep = true;
        return;
    }
    c->hidden += c->owner[owner] | 1ULL;
}

static void skip_token(Canonical *c, const CpSexprToken *token)
{
    if (c->hide_group && word_is(&c->reader, token, "yes")) {
        add_hidden(c, c->skip - 1U);
    }
    if (c->reader.depth < c->skip) {
        c->skip = 0U;
        c->hide_group = false;
    }
}

static void take_word(Canonical *c, const CpSexprToken *token)
{
    unsigned depth = c->reader.depth;
    bool hide = word_is(&c->reader, token, "hide");
    if (c->open && (hide || format_group(&c->reader, token))) {
        c->skip = depth;
        c->hide_group = hide;
        c->open = false;
        return;
    }
    bool first = c->open;
    flush_open(c);
    if (hide) {
        add_hidden(c, depth);
        return;
    }
    add_token(c, token);
    c->pin_text = (bool)(first && (word_is(&c->reader, token, "name")
                                   || word_is(&c->reader, token, "number")));
    if (first && depth < (unsigned)OWNER_DEPTH) {
        c->owner[depth] = c->hash;
    }
    if (first && word_is(&c->reader, token, "effects")) {
        c->effects = depth;
    }
}

static void take_token(Canonical *c, const CpSexprToken *token)
{
    if (c->skip > 0U) {
        skip_token(c, token);
        return;
    }
    if (token->kind == CP_SEXPR_TOKEN_OPEN) {
        flush_open(c);
        c->open = true;
        return;
    }
    if (token->kind == CP_SEXPR_TOKEN_CLOSE) {
        flush_open(c);
        add_token(c, token);
        if (c->reader.depth < c->effects) {
            c->effects = 0U;
        }
        return;
    }
    take_word(c, token);
}

/* The hash of a group without its format. The hidden state is a part of it
 * and belongs to its owner, at each place where a format writes it. */
static bool canonical_hash(const char *text, size_t start, size_t end, // NOLINT(bugprone-easily-swappable-parameters)
                           uint64_t *out)
{
    Canonical c;
    cp_zero_bytes(&c, sizeof c);
    c.hash = 14695981039346656037ULL;
    c.owner[0] = c.hash;
    if (!cp_sexpr_reader_init(&c.reader, &text[start], end - start,
                              (size_t)CP_KLIB_MAX_TOKENS)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS; ++i) {
        CpSexprToken token;
        if (!cp_sexpr_reader_next(&c.reader, &token)) {
            return false;
        }
        if (token.kind == CP_SEXPR_TOKEN_EOF) {
            /* The factor keeps the two sums apart. */
            *out = c.hash ^ (c.hidden * 1099511628211ULL);
            return (bool)!c.deep;
        }
        take_token(&c, &token);
    }
    return false;
}

static bool same_group(const Side *a, const CpSymbolChild *x, const Side *b,
                       const CpSymbolChild *y)
{
    uint64_t left = 0U;
    uint64_t right = 0U;
    return (bool)(canonical_hash(a->text, x->start, x->end, &left)
                  && canonical_hash(b->text, y->start, y->end, &right)
                  && left == right);
}

/* The property without its value: the rest of the group after the name. */
static bool same_field_layout(const Side *a, const CpSymbolChild *x,
                              const Side *b, const CpSymbolChild *y)
{
    const Side *const sides[2] = {a, b};
    const CpSymbolChild *const items[2] = {x, y};
    uint64_t hashes[2] = {0U, 0U};
    for (size_t i = 0U; i < 2U; ++i) {
        size_t at = items[i]->name_end;
        while (at < items[i]->end && sides[i]->text[at] != '(') {
            at++;
        }
        if (at >= items[i]->end
            || !canonical_hash(sides[i]->text, at, items[i]->end - 1U,
                               &hashes[i])) {
            return false;
        }
    }
    return (bool)(hashes[0] == hashes[1]);
}

static bool find_child(const Side *side, const CpSymbolChild *like, bool unit,
                       CpSymbolChild *out)
{
    CpSymbolChildren c;
    if (!cp_children_open(&c, side->text, side->start, side->end)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX
                        && cp_children_next(&c, out) == CP_KLIB_OK; ++i) {
        if (cp_text_is(out->word, like->word)
            && (unit ? cp_text_is(cp_children_unit_suffix(out->name),
                                  cp_children_unit_suffix(like->name))
                     : cp_text_is(out->name, like->name))) {
            return true;
        }
    }
    return false;
}

/* A statement that a later format adds, with its default. */
static bool added_default(const Side *side, const CpSymbolChild *child)
{
    static const char *const known[] = {"(exclude_from_sim no)",
        "(in_pos_files yes)", "(duplicate_pin_numbers_are_jumpers no)",
        "(embedded_fonts no)"};
    if (cp_text_is(child->word, "property")) {
        return child->empty;
    }
    for (size_t i = 0U; i < sizeof known / sizeof known[0]; ++i) {
        size_t at = 0U;
        while (known[i][at] != '\0' && child->start + at < child->end
               && side->text[child->start + at] == known[i][at]) {
            at++;
        }
        if (known[i][at] == '\0' && child->start + at == child->end) {
            return true;
        }
    }
    return false;
}

static bool no_datasheet(const Side *side, const CpSymbolChild *child)
{
    static const char mark[] = " \"~\"";
    if (!cp_text_is(child->name, "Datasheet")) {
        return false;
    }
    size_t at = 0U;
    while (mark[at] != '\0' && side->text[child->name_end + at] == mark[at]) {
        at++;
    }
    return (bool)(mark[at] == '\0');
}

/* The sum of the hashes of all items of a unit, in each order. */
static bool unit_sum(const Side *side, const CpSymbolChild *unit,
                     uint64_t *sum, size_t *count) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSymbolChildren c;
    *sum = 0U;
    *count = 0U;
    if (!cp_children_open(&c, side->text, unit->start, unit->end)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX; ++i) {
        CpSymbolChild item;
        uint64_t hash = 0U;
        CpKlibStatus status = cp_children_next(&c, &item);
        if (status != CP_KLIB_OK) {
            return (bool)(status == CP_KLIB_END);
        }
        if (!canonical_hash(side->text, item.start, item.end, &hash)) {
            return false;
        }
        *sum += hash;
        *count += 1U;
    }
    return false;
}

static bool same_unit(const Side *a, const CpSymbolChild *x, const Side *b,
                      const CpSymbolChild *y)
{
    uint64_t left = 0U;
    uint64_t right = 0U;
    size_t left_count = 0U;
    size_t right_count = 0U;
    return (bool)(unit_sum(a, x, &left, &left_count)
                  && unit_sum(b, y, &right, &right_count) && left == right
                  && left_count == right_count);
}

/* x is of the source, and y is of the converted definition. */
static bool same_child(const Side *a, const CpSymbolChild *x, const Side *b,
                       const CpSymbolChild *y)
{
    if (cp_text_is(x->word, "symbol")) {
        return same_unit(a, x, b, y);
    }
    return (bool)(same_group(a, x, b, y)
                  || (y->empty && no_datasheet(a, x)
                      && same_field_layout(a, x, b, y)));
}

/* Each child of the source has a partner. Each child of the converted
 * definition, also a repeated one, is equal to its partner or is an addition of
 * the format. */
static bool same_children(const Side *a, const Side *b, bool forward)
{
    const Side *own = forward ? a : b;
    CpSymbolChildren c;
    if (!cp_children_open(&c, own->text, own->start, own->end)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX; ++i) {
        CpSymbolChild child;
        CpSymbolChild found;
        CpKlibStatus status = cp_children_next(&c, &child);
        if (status != CP_KLIB_OK) {
            return (bool)(status == CP_KLIB_END);
        }
        bool partner = find_child(forward ? b : a, &child,
                                  cp_text_is(child.word, "symbol"), &found);
        bool good = forward ? partner : added_default(b, &child);
        if (partner) {
            good = forward ? same_child(a, &child, b, &found)
                           : same_child(a, &found, b, &child);
        }
        if (!good) {
            return false;
        }
    }
    return false;
}

/* List the symbols of a library. Return false for a bad library. */
static bool list_symbols(const char *text, size_t length, CpConvertWork *work,
                         CpConvertSymbol *out, size_t *count)
{
    CpKlibStatus status =
        cp_klib_reader_init_older(&work->reader, text, length);
    *count = 0U;
    for (size_t i = 0U; i <= (size_t)CP_KLIB_MAX_SYMBOLS && status == CP_KLIB_OK;
         ++i) {
        status = cp_klib_reader_next(&work->reader, &work->symbol);
        if (status != CP_KLIB_OK || *count >= (size_t)CP_KLIB_MAX_SYMBOLS) {
            break;
        }
        CpConvertSymbol *item = &out[*count];
        if (!cp_copy(item->name, sizeof item->name, work->symbol.name)) {
            return false;
        }
        item->start = work->symbol.start;
        item->end = work->symbol.end;
        *count += 1U;
    }
    return (bool)(status == CP_KLIB_END);
}

bool cp_library_same(const char *before, size_t before_length, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *after, size_t after_length,
                     CpConvertWork *work)
{
    if (before == NULL || after == NULL || work == NULL) {
        return false;
    }
    size_t old_count = 0U;
    size_t new_count = 0U;
    work->symbol_name[0] = '\0';
    if (!list_symbols(before, before_length, work, work->before, &old_count)
        || !list_symbols(after, after_length, work, work->after, &new_count)
        || old_count != new_count) {
        return false;
    }
    for (size_t i = 0U; i < old_count; ++i) {
        const CpConvertSymbol *old = &work->before[i];
        size_t at = 0U;
        while (at < new_count && !cp_text_is(work->after[at].name, old->name)) {
            at++;
        }
        (void)cp_copy(work->symbol_name, sizeof work->symbol_name, old->name);
        if (at >= new_count) {
            return false;
        }
        const Side left = {before, old->start, old->end};
        const Side right = {after, work->after[at].start, work->after[at].end};
        if (!same_children(&left, &right, true)
            || !same_children(&left, &right, false)) {
            return false;
        }
    }
    work->symbol_name[0] = '\0';
    return true;
}
