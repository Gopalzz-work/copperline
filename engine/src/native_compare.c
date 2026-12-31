#include "native.h"
#include "text.h"

/* Compare two reads of one project, before and after an edit. */

typedef struct {
    const CpReadProject *a;
    const CpReadProject *b;
    const CpNativeChange *allowed;
} Pair;

static bool in_range(const CpReadRange *range, size_t index)
{
    return (bool)(index >= range->start && index - range->start < range->count);
}

static const CpReadSheet *moved_file(const Pair *p)
{
    return p->allowed->moved == CP_SCHEM_NONE ? NULL
                                              : &p->a->files[p->allowed->moved];
}

/* The first node of a net names it, so equal numbers mean equal groups. */
static bool same_nets(const Pair *p)
{
    if (p->a->set_count != p->b->set_count
        || p->a->instance_count != p->b->instance_count) {
        return false;
    }
    for (size_t i = 0U; i < p->a->set_count; ++i) {
        if (cp_read_node_net(p->a, i) != cp_read_node_net(p->b, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < p->a->instance_count; ++i) {
        if (!cp_text_is(p->a->instances[i].path, p->b->instances[i].path)
            || p->a->instances[i].file != p->b->instances[i].file) {
            return false;
        }
    }
    return true;
}

static bool same_uses(const Pair *p, const CpReadSymbol *left,
                      const CpReadSymbol *right)
{
    if (left->uses.count != right->uses.count) {
        return false;
    }
    for (size_t i = 0U; i < left->uses.count; ++i) {
        const CpReadUse *one = &p->a->uses[left->uses.start + i];
        const CpReadUse *two = &p->b->uses[right->uses.start + i];
        if (!cp_text_is(one->path, two->path)
            || !cp_text_is(one->reference, two->reference)
            || one->unit != two->unit) {
            return false;
        }
    }
    return true;
}

static bool same_symbol(const Pair *p, size_t index)
{
    const CpReadSymbol *x = &p->a->symbols[index];
    const CpReadSymbol *y = &p->b->symbols[index];
    const CpReadSheet *moved = moved_file(p);
    const bool value = (bool)((int)index == p->allowed->symbol
                              || cp_text_is(x->value, y->value));
    const bool place = (bool)((moved != NULL && in_range(&moved->symbols, index))
                              || (x->x == y->x && x->y == y->y));
    const bool use = (bool)(x->use.exclude_from_sim == y->use.exclude_from_sim
        && x->use.in_bom == y->use.in_bom && x->use.on_board == y->use.on_board
        && x->use.in_pos_files == y->use.in_pos_files
        && x->fitted == y->fitted && x->unit == y->unit);
    return (bool)(value && place && use && cp_text_is(x->id, y->id)
        && cp_text_is(x->footprint, y->footprint)
        && cp_text_is(x->manufacturer, y->manufacturer)
        && cp_text_is(x->mpn, y->mpn) && x->definition == y->definition
        && same_uses(p, x, y));
}

static bool same_symbols(const Pair *p)
{
    bool same = (bool)(p->a->symbol_count == p->b->symbol_count
                       && p->a->definition_count == p->b->definition_count
                       && p->a->pin_count == p->b->pin_count);
    for (size_t i = 0U; same && i < p->a->definition_count; ++i) {
        same = (bool)(cp_text_is(p->a->definitions[i].id,
                                 p->b->definitions[i].id)
                      && cp_text_is(p->a->definitions[i].hash,
                                    p->b->definitions[i].hash));
    }
    for (size_t i = 0U; same && i < p->a->symbol_count; ++i) {
        same = same_symbol(p, i);
    }
    return same;
}

static bool same_names(const Pair *p)
{
    bool same = (bool)(p->a->file_count == p->b->file_count
                       && p->a->point_count == p->b->point_count
                       && p->a->child_count == p->b->child_count);
    for (size_t i = 0U; same && i < p->a->file_count; ++i) {
        same = cp_text_is(p->a->files[i].name, p->b->files[i].name);
    }
    for (size_t i = 0U; same && i < p->a->point_count; ++i) {
        same = (bool)(p->a->points[i].kind == p->b->points[i].kind
                      && cp_text_is(p->a->points[i].name, p->b->points[i].name));
    }
    for (size_t i = 0U; same && i < p->a->child_count; ++i) {
        same = (bool)(cp_text_is(p->a->children[i].name, p->b->children[i].name)
            && cp_text_is(p->a->children[i].file, p->b->children[i].file));
    }
    return same;
}

static bool same_identifiers(const Pair *p)
{
    bool same = (bool)(p->a->uuid_count == p->b->uuid_count);
    for (size_t i = 0U; same && i < p->a->uuid_count; ++i) {
        same = cp_text_is(p->a->uuids[i], p->b->uuids[i]);
    }
    return same;
}

/* The places of the marks, labels and wires of the files that did not move. */
static bool same_places(const Pair *p)
{
    const CpReadSheet *moved = moved_file(p);
    if (p->a->wire_count != p->b->wire_count) {
        return false;
    }
    for (size_t i = 0U; i < p->a->point_count; ++i) {
        const CpReadPoint *x = &p->a->points[i];
        const CpReadPoint *y = &p->b->points[i];
        if ((x->x != y->x || x->y != y->y)
            && (moved == NULL || !in_range(&moved->points, i))) {
            return false;
        }
    }
    for (size_t i = 0U; i < p->a->wire_count; ++i) {
        const CpReadWire *x = &p->a->wires[i];
        const CpReadWire *y = &p->b->wires[i];
        if ((x->x1 != y->x1 || x->y1 != y->y1 || x->x2 != y->x2
             || x->y2 != y->y2)
            && (moved == NULL || !in_range(&moved->wires, i))) {
            return false;
        }
    }
    return true;
}

const char *cp_native_difference(const CpReadProject *left,
                                 const CpReadProject *right,
                                 const CpNativeChange *allowed)
{
    const Pair pair = {left, right, allowed};
    if (!same_nets(&pair)) {
        return "connections";
    }
    if (!same_symbols(&pair)) {
        return "symbols";
    }
    if (!same_names(&pair)) {
        return "names";
    }
    if (!same_identifiers(&pair)) {
        return "identifiers";
    }
    return same_places(&pair) ? NULL : "places";
}
