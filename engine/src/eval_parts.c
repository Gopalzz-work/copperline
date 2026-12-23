#include "eval.h"
#include "index_sort.h"
#include "text.h"

/* One identity for each part in all revisions. The UUID of a placed unit does
 * not change, so two parts of different revisions with a common unit are one
 * part. A unit that one side adds or removes does not change the identity. */

size_t cp_eval_find(size_t *group, size_t count, size_t item)
{
    for (size_t i = 0U; i < count && group[item] != item; ++i) {
        group[item] = group[group[item]];
        item = group[item];
    }
    return item;
}

void cp_eval_join(size_t *group, size_t count, size_t left, size_t right)
{
    const size_t first = cp_eval_find(group, count, left);
    const size_t second = cp_eval_find(group, count, right);
    if (first < second) {
        group[second] = first;
    } else {
        group[first] = second;
    }
}

static size_t part_of(size_t side, size_t component) // NOLINT(bugprone-easily-swappable-parameters)
{
    return side * (size_t)CP_SNAP_MAX_COMPONENTS + component;
}

static size_t side_of_part(size_t part)
{
    return part / (size_t)CP_SNAP_MAX_COMPONENTS;
}

static uint64_t hash_of(const char *text)
{
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_text(&hash, text);
    return hash;
}

static void add_units(CpEvalParts *p, const CpSnapshot *s, size_t side)
{
    for (size_t i = 0U; i < s->component_count; ++i) {
        const CpSnapComponent *item = &s->components[i];
        const size_t part = part_of(side, i);
        p->group[part] = part;
        p->fixed[part] = false;
        p->shared[part] = false;
        p->keys[part] = hash_of(cp_snap_text(s, item->reference));
        for (size_t k = 0U; k < item->units.count; ++k) {
            const CpSnapUnit *unit = &s->units[item->units.start + k];
            CpEvalUnit *out = &p->units[p->unit_count];
            out->hash = hash_of(cp_snap_text(s, unit->path));
            out->number = unit->number;
            out->part = part;
            p->unit_count++;
        }
    }
}

/* The units of one placed symbol are together. */
static int by_hash(const void *context, size_t left, size_t right)
{
    const CpEvalUnit *units = context;
    if (units[left].hash != units[right].hash) {
        return units[left].hash < units[right].hash ? -1 : 1;
    }
    return left < right ? -1 : 1;
}

/* The place after the units with the same UUID. */
static size_t end_of(const CpEvalParts *p, size_t start)
{
    size_t end = start + 1U;
    while (end < p->unit_count && p->units[p->order[end]].hash
           == p->units[p->order[start]].hash) {
        end++;
    }
    return end;
}

/* The key is the smallest hash of a unit that one of the revisions has. */
static void group_parts(CpEvalParts *p)
{
    cp_index_order(p->order, p->unit_count, by_hash, p->units);
    for (size_t i = 1U; i < p->unit_count; ++i) {
        const CpEvalUnit *left = &p->units[p->order[i - 1U]];
        const CpEvalUnit *right = &p->units[p->order[i]];
        if (left->hash == right->hash) {
            cp_eval_join(p->group, (size_t)CP_EVAL_MAX_PARTS, left->part,
                         right->part);
        }
    }
    /* The units are in the order of the hash, so the first one is final. */
    for (size_t i = 0U; i < p->unit_count; ++i) {
        const CpEvalUnit *unit = &p->units[p->order[i]];
        const size_t first = cp_eval_find(p->group,
            (size_t)CP_EVAL_MAX_PARTS, unit->part);
        if (!p->fixed[first]) {
            p->fixed[first] = true;
            p->keys[first] = unit->hash;
        }
    }
    for (size_t i = 0U; i < p->unit_count; ++i) {
        const size_t part = p->units[i].part;
        p->keys[part] = p->keys[cp_eval_find(p->group,
            (size_t)CP_EVAL_MAX_PARTS, part)];
    }
}

/* Parts that exchanged units */

typedef struct {
    const CpSnapshot *s;
    const uint64_t *ids;
} Pins;

static int by_pin(const void *context, size_t left, size_t right)
{
    const Pins *pins = context;
    if (pins->ids[left] != pins->ids[right]) {
        return pins->ids[left] < pins->ids[right] ? -1 : 1;
    }
    return left < right ? -1 : 1;
}

/* Two parts of one revision can have one key, if another revision has their
 * units in one part. The key is then good only if they have no pin with the
 * same number. */
static bool find_shared(CpEvalParts *p, const CpSnapshot *s, size_t side,
                        CpEvalPinWork *w)
{
    const Pins pins = {s, w->ids};
    bool found = false;
    for (size_t i = 0U; i < s->pin_count; ++i) {
        w->ids[i] = cp_eval_pin_id(s, i, p->keys[part_of(side,
                                       s->pins[i].component)]);
    }
    cp_index_order(w->order, s->pin_count, by_pin, &pins);
    for (size_t i = 1U; i < s->pin_count; ++i) {
        const size_t left = w->order[i - 1U];
        const size_t right = w->order[i];
        if (w->ids[left] == w->ids[right]
            && s->pins[left].component != s->pins[right].component) {
            p->shared[cp_eval_find(p->group, (size_t)CP_EVAL_MAX_PARTS,
                part_of(side, s->pins[left].component))] = true;
            found = true;
        }
    }
    return found;
}

static bool is_shared(CpEvalParts *p, size_t part)
{
    return p->shared[cp_eval_find(p->group, (size_t)CP_EVAL_MAX_PARTS, part)];
}

/* The key of the first of the units that all revisions have. This is usually
 * the unit A, so the other units can go to another part. */
static void offer_unit(CpEvalParts *p, const CpEvalUnit *unit)
{
    const size_t part = unit->part;
    if (is_shared(p, part)
        && (!p->fixed[part] || unit->number < p->first[part])) {
        p->fixed[part] = true;
        p->first[part] = unit->number;
        p->keys[part] = unit->hash;
    }
}

static void use_first_unit(CpEvalParts *p)
{
    size_t end = 0U;
    for (size_t i = 0U; i < p->unit_count; ++i) {
        p->fixed[p->units[i].part] = false;
    }
    for (size_t start = 0U; start < p->unit_count; start = end) {
        end = end_of(p, start);
        for (size_t i = start; i < end
             && end - start == (size_t)CP_REV_COUNT; ++i) {
            offer_unit(p, &p->units[p->order[i]]);
        }
    }
}

/* True when the revisions agree about the part that has this unit as its
 * first one. */
static bool is_clear_unit(CpEvalParts *p, size_t start, size_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t same = 0U;
    for (size_t i = start; i < end; ++i) {
        const CpEvalUnit *unit = &p->units[p->order[i]];
        if (!is_shared(p, unit->part)) {
            continue;
        }
        p->unclear = unit->part;
        if (!p->fixed[unit->part]) {
            return false;
        }
        same += p->keys[unit->part] == unit->hash ? 1U : 0U;
    }
    return (bool)(same == 0U || same == (size_t)CP_REV_COUNT);
}

static bool is_clear(CpEvalParts *p)
{
    size_t end = 0U;
    for (size_t start = 0U; start < p->unit_count; start = end) {
        end = end_of(p, start);
        if (!is_clear_unit(p, start, end)) {
            return false;
        }
    }
    return true;
}

bool cp_eval_identify(const CpSnapshot *const sides[CP_REV_COUNT],
                      CpEvalPinWork *w, CpEvalParts *p)
{
    bool shared = false;
    if (sides == NULL || w == NULL || p == NULL) {
        return false;
    }
    p->unit_count = 0U;
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        add_units(p, sides[i], i);
    }
    group_parts(p);
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        shared = (bool)(find_shared(p, sides[i], i, w) || shared);
    }
    if (!shared) {
        return true;
    }
    use_first_unit(p);
    return is_clear(p);
}

const uint64_t *cp_eval_keys(const CpEvalParts *p, CpEvalRevisionId id)
{
    return p == NULL || (size_t)id >= (size_t)CP_REV_COUNT ? NULL
        : &p->keys[part_of((size_t)id, 0U)];
}

const char *cp_eval_unclear(const CpSnapshot *const sides[CP_REV_COUNT],
                            const CpEvalParts *p)
{
    if (sides == NULL || p == NULL) {
        return "";
    }
    const CpSnapshot *s = sides[side_of_part(p->unclear)];
    return cp_snap_text(s, s->components[p->unclear
        % (size_t)CP_SNAP_MAX_COMPONENTS].reference);
}
