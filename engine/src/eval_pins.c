#include "eval.h"
#include "index_sort.h"
#include "text.h"

/* Compare the connections of four revisions without names. The number of a net
 * is the sum of one hash for each pin on it, modulo 2^64. */

/* Spread the bits, so that a sum of hashes has no simple relation. */
static uint64_t mix(uint64_t value)
{
    value ^= value >> 30U;
    value *= 0xbf58476d1ce4e5b9ULL;
    value ^= value >> 27U;
    value *= 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

static int order_numbers(uint64_t left, uint64_t right)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

/* The first path of the units does not depend on their order. */
static const char *component_key(const CpSnapshot *s,
                                 const CpSnapComponent *item)
{
    const char *key = "";
    for (size_t i = 0U; i < item->units.count; ++i) {
        const char *path =
            cp_snap_text(s, s->units[item->units.start + i].path);
        if (i == 0U || cp_string_compare(path, key) < 0) {
            key = path;
        }
    }
    return key;
}

static int by_id(const void *context, size_t left, size_t right)
{
    const uint64_t *ids = context;
    const int order = order_numbers(ids[left], ids[right]);
    return order != 0 ? order : order_numbers(left, right);
}

void cp_eval_pins(const CpSnapshot *s, CpEvalPinWork *w, CpEvalPins *out)
{
    if (s == NULL || w == NULL || out == NULL) {
        return;
    }
    for (size_t i = 0U; i < s->net_count; ++i) {
        w->sums[i] = 0U;
    }
    for (size_t i = 0U; i < s->pin_count; ++i) {
        const CpSnapPin *pin = &s->pins[i];
        uint64_t hash = 14695981039346656037ULL;
        cp_hash_fnv1a_text(&hash,
            component_key(s, &s->components[pin->component]));
        cp_hash_fnv1a_text(&hash, "\n");
        cp_hash_fnv1a_text(&hash, cp_snap_text(s, pin->number));
        w->ids[i] = mix(hash);
        w->sums[pin->net] += mix(w->ids[i]);
    }
    cp_index_order(w->order, s->pin_count, by_id, w->ids);
    out->count = s->pin_count;
    for (size_t i = 0U; i < s->pin_count; ++i) {
        const CpSnapPin *pin = &s->pins[w->order[i]];
        out->pins[i].id = w->ids[w->order[i]];
        out->pins[i].net = w->sums[pin->net];
        out->pins[i].no_connect = pin->no_connect;
    }
}

/* Rows */

/* A physical number that a part has two times is one pin. */
static void take(const CpEvalPins *pins, size_t *at, CpEvalRevisionId id,
                 CpEvalRow *row)
{
    while (*at < pins->count && pins->pins[*at].id == row->id) {
        row->net[id] += pins->pins[*at].net;
        row->present[id] = true;
        row->no_connect[id] = (bool)(row->no_connect[id]
                                     || pins->pins[*at].no_connect);
        (*at)++;
    }
}

static bool smallest(const CpEvalPins pins[CP_REV_COUNT],
                     const size_t at[CP_REV_COUNT], uint64_t *id)
{
    bool found = false;
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        if (at[i] < pins[i].count
            && (!found || pins[i].pins[at[i]].id < *id)) {
            *id = pins[i].pins[at[i]].id;
            found = true;
        }
    }
    return found;
}

/* False when the revisions have too many different pins. */
static bool make_rows(const CpEvalPins pins[CP_REV_COUNT], CpEvalPinWork *w)
{
    size_t at[CP_REV_COUNT] = {0U, 0U, 0U, 0U};
    uint64_t id = 0U;
    w->row_count = 0U;
    for (size_t i = 0U; i < (size_t)CP_EVAL_MAX_ROWS; ++i) {
        if (!smallest(pins, at, &id)) {
            return true;
        }
        CpEvalRow *row = &w->rows[i];
        cp_zero_bytes(row, sizeof *row);
        row->id = id;
        for (size_t k = 0U; k < (size_t)CP_REV_COUNT; ++k) {
            take(&pins[k], &at[k], (CpEvalRevisionId)k, row);
        }
        w->group[i] = i;
        w->row_count++;
    }
    return (bool)!smallest(pins, at, &id);
}

/* The state that both changes together give. */
static bool merge_state(const bool state[CP_REV_COUNT])
{
    return state[CP_REV_CURRENT] == state[CP_REV_BASELINE]
        ? state[CP_REV_PROPOSED] : state[CP_REV_CURRENT];
}

/* Expected nets */

typedef struct {
    const CpEvalPinWork *work;
    /* The first key. CP_REV_COUNT is the expected net. */
    CpEvalRevisionId first;
    CpEvalRevisionId second;
} Order;

static uint64_t key_of(const CpEvalPinWork *w, CpEvalRevisionId id, size_t row) // NOLINT(bugprone-easily-swappable-parameters)
{
    return id == CP_REV_COUNT ? (uint64_t)w->group[row]
                              : w->rows[row].net[id];
}

static int by_keys(const void *context, size_t left, size_t right)
{
    const Order *o = context;
    int order = order_numbers(key_of(o->work, o->first, left),
                              key_of(o->work, o->first, right));
    if (order == 0) {
        order = order_numbers(key_of(o->work, o->second, left),
                              key_of(o->work, o->second, right));
    }
    return order != 0 ? order : order_numbers(left, right);
}

static void sort_rows(CpEvalPinWork *w, CpEvalRevisionId first, // NOLINT(bugprone-easily-swappable-parameters)
                      CpEvalRevisionId second)
{
    const Order order = {w, first, second};
    cp_index_order(w->order, w->row_count, by_keys, &order);
}

/* The first pin of the net. Each step also shortens the way. */
static size_t find(CpEvalPinWork *w, size_t row)
{
    for (size_t i = 0U; i < w->row_count && w->group[row] != row; ++i) {
        w->group[row] = w->group[w->group[row]];
        row = w->group[row];
    }
    return row;
}

static void join(CpEvalPinWork *w, size_t left, size_t right)
{
    const size_t first = find(w, left);
    const size_t second = find(w, right);
    if (first < second) {
        w->group[second] = first;
    } else {
        w->group[first] = second;
    }
}

static bool stays(const CpEvalRow *row)
{
    return merge_state(row->present);
}

static bool same_net(const CpEvalRow *left, const CpEvalRow *right,
                     CpEvalRevisionId id)
{
    return (bool)(left->present[id] && right->present[id]
                  && left->net[id] == right->net[id]);
}

/* Join the pins of the net that starts at this place, if the side joined it
 * from different nets of the baseline. Return the place after the net. */
static size_t join_net(CpEvalPinWork *w, CpEvalRevisionId side, size_t start)
{
    const CpEvalRow *first = NULL;
    bool joined = false;
    size_t end = start;
    for (; end < w->row_count; ++end) {
        const CpEvalRow *row = &w->rows[w->order[end]];
        if (row->net[side] != w->rows[w->order[start]].net[side]) {
            break;
        }
        if (!row->present[side] || !stays(row)) {
            continue;
        }
        joined = (bool)(joined || (first != NULL
                                   && !same_net(first, row, CP_REV_BASELINE)));
        first = first == NULL ? row : first;
    }
    for (size_t i = start; i < end && joined; ++i) {
        const CpEvalRow *row = &w->rows[w->order[i]];
        if (row->present[side] && stays(row)) {
            join(w, (size_t)(first - w->rows), w->order[i]);
        }
    }
    return end;
}

static void join_side(CpEvalPinWork *w, CpEvalRevisionId side)
{
    size_t at = 0U;
    sort_rows(w, side, CP_REV_BASELINE);
    for (size_t i = 0U; i < w->row_count && at < w->row_count; ++i) {
        at = join_net(w, side, at);
    }
}

/* Pins that no side separated stay on one net. The order of the current net
 * and the proposed net puts these pins together. */
static void join_same(CpEvalPinWork *w)
{
    sort_rows(w, CP_REV_CURRENT, CP_REV_PROPOSED);
    for (size_t i = 1U; i < w->row_count; ++i) {
        const CpEvalRow *left = &w->rows[w->order[i - 1U]];
        const CpEvalRow *right = &w->rows[w->order[i]];
        if (stays(left) && stays(right)
            && same_net(left, right, CP_REV_CURRENT)
            && same_net(left, right, CP_REV_PROPOSED)) {
            join(w, w->order[i - 1U], w->order[i]);
        }
    }
}

static void make_groups(CpEvalPinWork *w)
{
    join_same(w);
    join_side(w, CP_REV_CURRENT);
    join_side(w, CP_REV_PROPOSED);
    for (size_t i = 0U; i < w->row_count; ++i) {
        w->group[i] = find(w, i);
    }
}

/* Two pins of one net of the baseline that a side separated cannot be on one
 * net because of the other side. */
static void find_contradictions(CpEvalPinWork *w)
{
    sort_rows(w, CP_REV_COUNT, CP_REV_BASELINE);
    for (size_t i = 1U; i < w->row_count; ++i) {
        CpEvalRow *left = &w->rows[w->order[i - 1U]];
        CpEvalRow *right = &w->rows[w->order[i]];
        if (w->group[w->order[i - 1U]] == w->group[w->order[i]]
            && same_net(left, right, CP_REV_BASELINE)
            && (!same_net(left, right, CP_REV_CURRENT)
                || !same_net(left, right, CP_REV_PROPOSED))) {
            left->wrong = true;
            right->wrong = true;
        }
    }
}

/* Each expected net must be one net of the merged project, and each net of the
 * merged project must be one expected net. */
static void compare_neighbours(CpEvalPinWork *w, bool expected)
{
    for (size_t i = 1U; i < w->row_count; ++i) {
        CpEvalRow *left = &w->rows[w->order[i - 1U]];
        CpEvalRow *right = &w->rows[w->order[i]];
        const bool one_net = (bool)(w->group[w->order[i - 1U]]
                                    == w->group[w->order[i]]);
        if (stays(left) && stays(right) && one_net == expected
            && same_net(left, right, CP_REV_MERGED) != expected) {
            left->wrong = true;
            right->wrong = true;
        }
    }
}

static void find_differences(CpEvalPinWork *w)
{
    sort_rows(w, CP_REV_COUNT, CP_REV_MERGED);
    compare_neighbours(w, true);
    sort_rows(w, CP_REV_MERGED, CP_REV_COUNT);
    compare_neighbours(w, false);
}

static bool is_wrong(const CpEvalRow *row, bool decided)
{
    const bool wrong = (bool)(row->wrong
        || row->present[CP_REV_MERGED] != stays(row)
        || (row->present[CP_REV_MERGED]
            && row->no_connect[CP_REV_MERGED]
                != merge_state(row->no_connect)));
    if (!wrong || !decided) {
        return wrong;
    }
    for (size_t i = (size_t)CP_REV_CURRENT; i <= (size_t)CP_REV_PROPOSED;
         ++i) {
        if (row->present[i] == row->present[CP_REV_MERGED]
            && row->net[i] == row->net[CP_REV_MERGED]
            && row->no_connect[i] == row->no_connect[CP_REV_MERGED]) {
            return false;
        }
    }
    return true;
}

size_t cp_eval_broken(const CpEvalPins pins[CP_REV_COUNT], bool decided,
                      CpEvalPinWork *w, uint64_t ids[CP_EVAL_MAX_BROKEN])
{
    size_t count = 0U;
    if (pins == NULL || w == NULL || ids == NULL) {
        return 1U;
    }
    const bool complete = make_rows(pins, w);
    make_groups(w);
    find_contradictions(w);
    find_differences(w);
    for (size_t i = 0U; i < w->row_count; ++i) {
        const bool wrong = is_wrong(&w->rows[i], decided);
        if (wrong && count < (size_t)CP_EVAL_MAX_BROKEN) {
            ids[count] = w->rows[i].id;
        }
        count += wrong ? 1U : 0U;
    }
    return complete ? count : count + 1U;
}
