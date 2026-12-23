#include "schem_diff.h"
#include "schem_symbol.h"
#include "symbol_children.h"
#include "text.h"

enum { PIN_TEXT_CAP = 48, CONTEXT = 40, CHARACTER_TAIL = 3 };

typedef struct {
    const CpSymbolText *before;
    const CpSymbolText *after;
    CpDiffWork *work;
    CpSymbolDifferences *out;
} Diff;

/* A part of a text. The first difference from the other side is at offset at. */
typedef struct {
    const char *text;
    size_t length;
    size_t at;
} Value;

static Value value_of(const char *text)
{
    Value out = {text, 0U, 0U};
    while (text[out.length] != '\0') {
        out.length++;
    }
    return out;
}

/* The offset of the first byte that differs. */
static size_t first_byte(const Value *a, const Value *b)
{
    size_t i = 0U;
    while (i < a->length && i < b->length && a->text[i] == b->text[i]) {
        i++;
    }
    return i;
}

/* Do not cut inside a UTF-8 character. */
static size_t character_start(const Value *v, size_t at)
{
    while (at > 0U && at < v->length
           && ((unsigned char)v->text[at] & 0xC0U) == 0x80U) {
        at--;
    }
    return at;
}

/* Copy the value, or the part around the first difference. Return false for a
 * part. */
static bool put_value(char *out, const Value *v)
{
    static const char mark[] = "...";
    const size_t room = (size_t)CP_DIFF_VALUE_CAP - 1U;
    const size_t inside = room - 2U * (sizeof mark - 1U)
        - (size_t)CHARACTER_TAIL;
    CpText writer;
    cp_text_init(&writer, out, (size_t)CP_DIFF_VALUE_CAP);
    bool whole = (bool)(v->length <= room);
    size_t start = 0U;
    size_t end = v->length;
    if (!whole) {
        start = v->at > (size_t)CONTEXT ? v->at - (size_t)CONTEXT : 0U;
        start = start + inside > v->length ? v->length - inside : start;
        end = character_start(v, start + inside);
        start = character_start(v, start);
    }
    cp_text_add(&writer, start > 0U ? mark : "");
    for (size_t i = start; i < end; ++i) {
        cp_text_char(&writer, v->text[i]);
    }
    cp_text_add(&writer, end < v->length ? mark : "");
    return whole;
}

static void add_values(const Diff *d, const char *item, const Value *before, // NOLINT(bugprone-easily-swappable-parameters)
                       const Value *after)
{
    CpSymbolDifferences *list = d->out;
    list->count++;
    if (list->stored >= (size_t)CP_DIFF_LIST_CAP) {
        list->complete = false;
        return;
    }
    CpSymbolDifference *out = &list->items[list->stored];
    CpText text;
    cp_text_init(&text, out->item, sizeof out->item);
    cp_text_add(&text, item);
    bool whole = put_value(out->before, before);
    whole = (bool)(put_value(out->after, after) && whole);
    out->excerpt = (bool)(!whole || text.failed);
    list->complete = (bool)(list->complete && !out->excerpt);
    list->stored++;
}

static void add(const Diff *d, const char *item, const char *before, // NOLINT(bugprone-easily-swappable-parameters)
                const char *after)
{
    Value left = value_of(before);
    Value right = value_of(after);
    left.at = first_byte(&left, &right);
    right.at = left.at;
    if (left.at < left.length || left.at < right.length) {
        add_values(d, item, &left, &right);
    }
}

static void put_item(char out[CP_DIFF_ITEM_CAP], const char *kind, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *name)
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_DIFF_ITEM_CAP);
    cp_text_add(&text, kind);
    cp_text_char(&text, ' ');
    cp_text_add(&text, name);
}

static void add_named(const Diff *d, const char *kind, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *before, const char *after)
{
    char item[CP_DIFF_ITEM_CAP];
    put_item(item, kind, name);
    add(d, item, before, after);
}

/* Fields and statements */

static bool same_child(const CpSymbolChild *a, const CpSymbolChild *b)
{
    return (bool)(cp_text_is(a->word, b->word) && cp_text_is(a->name, b->name));
}

/* The child with this word, and for a property with this name, that has so many
 * equal ones before it. Thus a repeated statement is compared with the one at
 * its own place. */
static bool find_child(const CpSymbolText *t, const CpSymbolChild *like,
                       size_t before, CpSymbolChild *out)
{
    CpSymbolChildren c;
    if (!cp_children_open(&c, t->text, 0U, t->length)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX; ++i) {
        if (cp_children_next(&c, out) != CP_KLIB_OK) {
            return false;
        }
        if (!same_child(out, like)) {
            continue;
        }
        if (before == 0U) {
            return true;
        }
        before--;
    }
    return false;
}

/* The number of equal children before this one. */
static size_t children_before(const CpSymbolText *t, const CpSymbolChild *like)
{
    CpSymbolChildren c;
    size_t count = 0U;
    CpKlibStatus status = cp_children_open(&c, t->text, 0U, t->length)
        ? CP_KLIB_OK : CP_KLIB_MALFORMED;
    for (size_t i = 0U; i < (size_t)CP_CHILDREN_MAX && status == CP_KLIB_OK;
         ++i) {
        CpSymbolChild child;
        status = cp_children_next(&c, &child);
        if (status == CP_KLIB_OK && child.start >= like->start) {
            break;
        }
        count += status == CP_KLIB_OK && same_child(&child, like) ? 1U : 0U;
    }
    return count;
}

/* The value of a property is the string after its name. */
static Value property_value(const CpSymbolText *t, const CpSymbolChild *child)
{
    CpSexprReader r;
    CpSexprToken token;
    size_t start = child->name_end;
    Value out = {"", 0U, 0U};
    if (cp_sexpr_reader_init(&r, &t->text[start], child->end - start,
                             (size_t)CP_KLIB_MAX_TOKENS)
        && cp_sexpr_reader_next(&r, &token)
        && token.kind == CP_SEXPR_TOKEN_STRING) {
        out.text = &t->text[start + token.start];
        out.length = token.len;
    }
    return out;
}

/* The place of the first token that differs. White space is no difference.
 * Return false for equal tokens. */
static bool first_token(Value *a, Value *b)
{
    CpSexprReader left;
    CpSexprReader right;
    if (!cp_sexpr_reader_init(&left, a->text, a->length,
                              (size_t)CP_KLIB_MAX_TOKENS)
        || !cp_sexpr_reader_init(&right, b->text, b->length,
                                 (size_t)CP_KLIB_MAX_TOKENS)) {
        return true;
    }
    for (size_t step = 0U; step < (size_t)CP_KLIB_MAX_TOKENS; ++step) {
        CpSexprToken x;
        CpSexprToken y;
        a->at = left.pos;
        b->at = right.pos;
        if (!cp_sexpr_reader_next(&left, &x)
            || !cp_sexpr_reader_next(&right, &y) || x.kind != y.kind) {
            return true;
        }
        if (x.kind == CP_SEXPR_TOKEN_EOF) {
            return false;
        }
        const Value one = {&a->text[x.start], x.len, 0U};
        const Value two = {&b->text[y.start], y.len, 0U};
        size_t same = first_byte(&one, &two);
        if (same < one.length || same < two.length) {
            a->at = x.start + same;
            b->at = y.start + same;
            return true;
        }
    }
    return true;
}

static Value child_value(const CpSymbolText *t, const CpSymbolChild *child)
{
    Value out = {"", 0U, 0U};
    if (child != NULL) {
        out.text = &t->text[child->start];
        out.length = child->end - child->start;
    }
    return out;
}

/* A field that only one definition has gets one line more, because its value
 * can be empty. */
static void compare_field(const Diff *d, const CpSymbolChild *old,
                          const CpSymbolChild *new_child, const char *name)
{
    char item[CP_DIFF_ITEM_CAP];
    Value before = {"", 0U, 0U};
    Value after = {"", 0U, 0U};
    if (old != NULL) {
        before = property_value(d->before, old);
    }
    if (new_child != NULL) {
        after = property_value(d->after, new_child);
    }
    if (old == NULL || new_child == NULL) {
        add_named(d, "field", name, old != NULL ? "present" : "",
                  new_child != NULL ? "present" : "");
    }
    before.at = first_byte(&before, &after);
    after.at = before.at;
    if (before.at < before.length || after.at < after.length) {
        put_item(item, "field value", name);
        add_values(d, item, &before, &after);
    } else if (old != NULL && new_child != NULL) {
        add_named(d, "field layout", name, "earlier", "changed");
    }
}

/* One child of the earlier definition and the same one of the other, or NULL. */
static void compare_child(const Diff *d, const CpSymbolChild *old,
                          const CpSymbolChild *new_child)
{
    char item[CP_DIFF_ITEM_CAP];
    const CpSymbolChild *named = old != NULL ? old : new_child;
    Value before = child_value(d->before, old);
    Value after = child_value(d->after, new_child);
    if (named == NULL || !first_token(&before, &after)) {
        return;
    }
    if (cp_text_is(named->word, "property")) {
        compare_field(d, old, new_child, named->name);
        return;
    }
    put_item(item, "statement", named->word);
    add_values(d, item, &before, &after);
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
        bool both = find_child(other, &child, children_before(own, &child),
                               &found);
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
    out->complete = false;
    if (cp_klib_symbol_at(before->text, before->length, 0U, &work->before)
            != CP_KLIB_OK
        || cp_klib_symbol_at(after->text, after->length, 0U, &work->after)
            != CP_KLIB_OK) {
        return false;
    }
    out->complete = true;
    add(&d, "symbol name", work->before.name, work->after.name);
    bool read = (bool)(compare_children(&d, true)
                       && compare_children(&d, false));
    if (read) {
        compare_pins(&d);
        read = compare_units(&d);
    }
    out->complete = (bool)(out->complete && read);
    return read;
}
