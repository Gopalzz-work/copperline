#include "schem_diff.h"
#include "schem_symbol.h"
#include "symbol_children.h"
#include "text.h"

enum { PIN_TEXT_CAP = 48, MILLIMETRE = 1000000 };

typedef struct {
    const CpSymbolText *before;
    const CpSymbolText *after;
    CpDiffWork *work;
    CpSymbolDifferences *out;
} Diff;

/* Copy a text, and mark the end of one that is too long. */
static void put_value(char *out, size_t cap, const char *text)
{
    static const char mark[] = "...";
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
    if (!writer.failed) {
        return;
    }
    size_t at = 0U;
    while (at + sizeof mark < cap && text[at] != '\0') {
        out[at] = text[at];
        at++;
    }
    /* Do not cut inside a UTF-8 character. */
    while (at > 0U && ((unsigned char)text[at] & 0xC0U) == 0x80U) {
        at--;
    }
    for (size_t i = 0U; i < sizeof mark; ++i) {
        out[at + i] = mark[i];
    }
}

static void add(const Diff *d, const char *item, const char *before, // NOLINT(bugprone-easily-swappable-parameters)
                const char *after)
{
    CpSymbolDifferences *list = d->out;
    if (cp_text_is(before, after)) {
        return;
    }
    list->count++;
    if (list->stored >= (size_t)CP_DIFF_LIST_CAP) {
        return;
    }
    CpSymbolDifference *out = &list->items[list->stored];
    put_value(out->item, sizeof out->item, item);
    put_value(out->before, sizeof out->before, before);
    put_value(out->after, sizeof out->after, after);
    list->stored++;
}

static void add_named(const Diff *d, const char *kind, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *before, const char *after)
{
    char item[CP_LIB_ID_CAP + CP_DIFF_ITEM_CAP];
    CpText text;
    cp_text_init(&text, item, sizeof item);
    cp_text_add(&text, kind);
    cp_text_char(&text, ' ');
    cp_text_add(&text, name);
    add(d, item, before, after);
}

/* Fields and statements */

/* The k-th child with this word, and for a property with this name. */
static bool find_child(const CpSymbolText *t, const CpSymbolChild *like,
                       CpSymbolChild *out)
{
    CpSymbolChildren c;
    if (!cp_children_open(&c, t->text, 0U, t->length)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX; ++i) {
        if (cp_children_next(&c, out) != CP_KLIB_OK) {
            return false;
        }
        if (cp_text_is(out->word, like->word)
            && cp_text_is(out->name, like->name)) {
            return true;
        }
    }
    return false;
}

static void copy_range(const CpSymbolText *t, size_t start, size_t end, // NOLINT(bugprone-easily-swappable-parameters)
                       char out[CP_DIFF_VALUE_CAP + 1])
{
    size_t length = end - start;
    if (length > (size_t)CP_DIFF_VALUE_CAP) {
        length = (size_t)CP_DIFF_VALUE_CAP;
    }
    for (size_t i = 0U; i < length; ++i) {
        out[i] = t->text[start + i];
    }
    out[length] = '\0';
}

/* The value of a property is the string after its name. */
static void property_value(const CpSymbolText *t, const CpSymbolChild *child,
                           char out[CP_DIFF_VALUE_CAP + 1])
{
    CpSexprReader r;
    CpSexprToken token;
    out[0] = '\0';
    size_t start = child->name_end;
    if (cp_sexpr_reader_init(&r, &t->text[start], child->end - start,
                             (size_t)CP_KLIB_MAX_TOKENS)
        && cp_sexpr_reader_next(&r, &token)
        && token.kind == CP_SEXPR_TOKEN_STRING) {
        copy_range(t, start + token.start, start + token.start + token.len,
                   out);
    }
}

static bool same_tokens(const CpSymbolText *a, const CpSymbolChild *x,
                        const CpSymbolText *b, const CpSymbolChild *y)
{
    char left[32] = {0};
    char right[32] = {0};
    return (bool)(cp_symbol_token_hash(&a->text[x->start], x->end - x->start,
                                       left)
                  && cp_symbol_token_hash(&b->text[y->start],
                                          y->end - y->start, right)
                  && cp_text_is(left, right));
}

/* One child of the earlier definition and the same one of the other, or NULL. */
static void compare_child(const Diff *d, const CpSymbolChild *old,
                          const CpSymbolChild *new_child)
{
    char before[CP_DIFF_VALUE_CAP + 1] = {0};
    char after[CP_DIFF_VALUE_CAP + 1] = {0};
    const CpSymbolChild *named = old != NULL ? old : new_child;
    if (named == NULL) {
        return;
    }
    bool field = cp_text_is(named->word, "property");
    if (old != NULL && new_child != NULL
        && same_tokens(d->before, old, d->after, new_child)) {
        return;
    }
    if (field && (old == NULL || new_child == NULL)) {
        put_value(before, sizeof before, old != NULL ? "present" : "");
        put_value(after, sizeof after, new_child != NULL ? "present" : "");
        add_named(d, "field", named->name, before, after);
    }
    if (field && old != NULL) {
        property_value(d->before, old, before);
    } else if (old != NULL) {
        copy_range(d->before, old->start, old->end, before);
    }
    if (field && new_child != NULL) {
        property_value(d->after, new_child, after);
    } else if (new_child != NULL) {
        copy_range(d->after, new_child->start, new_child->end, after);
    }
    if (field && old != NULL && new_child != NULL
        && cp_text_is(before, after)) {
        add_named(d, "field layout", named->name, "earlier", "changed");
        return;
    }
    add_named(d, field ? "field value" : "statement",
              field ? named->name : named->word, before, after);
}

static bool compare_children(const Diff *d, bool forward)
{
    const CpSymbolText *own = forward ? d->before : d->after;
    const CpSymbolText *other = forward ? d->after : d->before;
    CpSymbolChildren c;
    if (!cp_children_open(&c, own->text, 0U, own->length)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX; ++i) {
        CpSymbolChild child;
        CpSymbolChild found;
        CpKlibStatus status = cp_children_next(&c, &child);
        if (status != CP_KLIB_OK) {
            return (bool)(status == CP_KLIB_END);
        }
        if (cp_text_is(child.word, "symbol")) {
            continue;
        }
        bool both = find_child(other, &child, &found);
        if (forward) {
            compare_child(d, &child, both ? &found : NULL);
        } else if (!both) {
            compare_child(d, NULL, &child);
        }
    }
    return false;
}

/* Pins */

static void pin_position(const CpKlibPin *pin, char out[PIN_TEXT_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)PIN_TEXT_CAP);
    cp_symbol_put_length(&text, pin->x);
    cp_text_char(&text, ' ');
    cp_symbol_put_length(&text, pin->y);
    cp_text_char(&text, ' ');
    cp_text_uint(&text, (unsigned long long)pin->angle);
}

static void compare_pin(const Diff *d, const CpKlibPin *a, const CpKlibPin *b)
{
    char name[PIN_TEXT_CAP];
    char left[PIN_TEXT_CAP];
    char right[PIN_TEXT_CAP];
    CpText text;
    cp_text_init(&text, name, sizeof name);
    cp_text_add(&text, "pin ");
    cp_text_add(&text, a->number);
    add_named(d, name, "name", a->name, b->name);
    add_named(d, name, "type", cp_pin_type_name(a->type),
              cp_pin_type_name(b->type));
    cp_text_init(&text, left, sizeof left);
    cp_text_uint(&text, (unsigned long long)a->unit);
    cp_text_init(&text, right, sizeof right);
    cp_text_uint(&text, (unsigned long long)b->unit);
    add_named(d, name, "unit", left, right);
    pin_position(a, left);
    pin_position(b, right);
    add_named(d, name, "position", left, right);
    add_named(d, name, "hidden", a->hidden ? "yes" : "no",
              b->hidden ? "yes" : "no");
    add_named(d, name, "alternates", a->alternates ? "yes" : "no",
              b->alternates ? "yes" : "no");
}

/* The next pin of the other definition with this number, body style and, if
 * possible, unit. */
static size_t pair_pin(const Diff *d, const CpKlibPin *pin)
{
    const CpKlibSymbol *other = &d->work->after;
    size_t found = other->pin_count;
    for (size_t i = 0U; i < other->pin_count; ++i) {
        const CpKlibPin *p = &other->pins[i];
        if (d->work->paired[i] || p->style != pin->style
            || !cp_text_is(p->number, pin->number)) {
            continue;
        }
        if (p->unit == pin->unit) {
            return i;
        }
        found = found == other->pin_count ? i : found;
    }
    return found;
}

static void compare_pins(const Diff *d)
{
    CpDiffWork *w = d->work;
    cp_zero_bytes(w->paired, sizeof w->paired);
    for (size_t i = 0U; i < w->before.pin_count; ++i) {
        const CpKlibPin *pin = &w->before.pins[i];
        size_t at = pair_pin(d, pin);
        if (at < w->after.pin_count) {
            w->paired[at] = true;
            compare_pin(d, pin, &w->after.pins[at]);
        } else {
            add_named(d, "pin", pin->number, "present", "");
        }
    }
    for (size_t i = 0U; i < w->after.pin_count; ++i) {
        if (!w->paired[i]) {
            add_named(d, "pin", w->after.pins[i].number, "", "present");
        }
    }
}

static bool add_items(const CpSymbolText *t, const CpSymbolChild *unit,
                      bool pins, uint64_t *hash)
{
    CpSymbolChildren items;
    if (!cp_children_open(&items, t->text, unit->start, unit->end)) {
        return false;
    }
    for (size_t k = 0U; k < (size_t)CP_CHILDREN_MAX; ++k) {
        CpSymbolChild item;
        char part[32] = {0};
        CpKlibStatus status = cp_children_next(&items, &item);
        if (status != CP_KLIB_OK) {
            return (bool)(status == CP_KLIB_END);
        }
        if (cp_text_is(item.word, "pin") != pins) {
            continue;
        }
        if (!cp_symbol_token_hash(&t->text[item.start], item.end - item.start,
                                  part)) {
            return false;
        }
        cp_part_digest_text(hash, part);
    }
    return false;
}

/* A hash of the graphics of all units, or of their pins with the text layout,
 * so that no difference is without a line. */
static bool unit_hash(const CpSymbolText *t, bool pins, char out[32])
{
    CpSymbolChildren units;
    CpKlibStatus status = CP_KLIB_OK;
    uint64_t hash = 14695981039346656037ULL;
    if (!cp_children_open(&units, t->text, 0U, t->length)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX && status == CP_KLIB_OK;
         ++i) {
        CpSymbolChild unit;
        status = cp_children_next(&units, &unit);
        if (status != CP_KLIB_OK || !cp_text_is(unit.word, "symbol")) {
            continue;
        }
        cp_part_digest_text(&hash, cp_children_unit_suffix(unit.name));
        if (!add_items(t, &unit, pins, &hash)) {
            return false;
        }
    }
    return (bool)(status == CP_KLIB_END && cp_hash_format(out, hash));
}

static bool compare_units(const Diff *d)
{
    char before[32] = {0};
    char after[32] = {0};
    if (!unit_hash(d->before, false, before)
        || !unit_hash(d->after, false, after)) {
        return false;
    }
    add(d, "graphics", before, after);
    if (!unit_hash(d->before, true, before)
        || !unit_hash(d->after, true, after)) {
        return false;
    }
    add(d, "all pin statements", before, after);
    return true;
}

bool cp_symbol_differences(const CpSymbolText *before,
                           const CpSymbolText *after, CpDiffWork *work,
                           CpSymbolDifferences *out)
{
    if (before == NULL || after == NULL || work == NULL || out == NULL) {
        return false;
    }
    const Diff d = {before, after, work, out};
    out->stored = 0U;
    out->count = 0U;
    if (cp_klib_symbol_at(before->text, before->length, 0U, &work->before)
            != CP_KLIB_OK
        || cp_klib_symbol_at(after->text, after->length, 0U, &work->after)
            != CP_KLIB_OK) {
        return false;
    }
    add(&d, "symbol name", work->before.name, work->after.name);
    if (!compare_children(&d, true) || !compare_children(&d, false)) {
        return false;
    }
    compare_pins(&d);
    return compare_units(&d);
}
