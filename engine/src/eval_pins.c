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

static int by_id(const void *context, size_t left, size_t right)
{
    const uint64_t *ids = context;
    const int order = order_numbers(ids[left], ids[right]);
    return order != 0 ? order : order_numbers(left, right);
}

uint64_t cp_eval_pin_id(const CpSnapshot *s, size_t pin, uint64_t key) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (s == NULL || pin >= s->pin_count) {
        return 0U;
    }
    cp_hash_fnv1a_text(&key, "\n");
    cp_hash_fnv1a_text(&key, cp_snap_text(s, s->pins[pin].number));
    return mix(key);
}

/* The name after the path of the sheet, which can have another name. */
static uint64_t name_hash(const char *name)
{
    uint64_t hash = 14695981039346656037ULL;
    size_t start = 0U;
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        start = name[i] == '/' ? i + 1U : start;
    }
    cp_hash_fnv1a_text(&hash, &name[start]);
    return hash;
}

static bool starts_with(const char *text, const char *start) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (start[i] != '\0' && text[i] == start[i]) {
        i++;
    }
    return (bool)(start[i] == '\0');
}

/* True when a person or the generator gave the net its name. KiCad makes the
 * other names from a pin. */
static bool is_named(const char *name)
{
    return (bool)(name[0] != '\0' && !starts_with(name, "Net-(")
                  && !starts_with(name, "unconnected-("));
}

/* The pins are in the order of their identity. */
const CpEvalPin *cp_eval_find_pin(const CpEvalPins *pins, uint64_t id)
{
    size_t low = 0U;
    size_t high = pins != NULL ? pins->count : 0U;
    const size_t end = high;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        if (pins->pins[middle].id < id) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < end && pins->pins[low].id == id ? &pins->pins[low] : NULL;
}

void cp_eval_pins(const CpSnapshot *s, const uint64_t *keys, CpEvalPinWork *w,
                  CpEvalPins *out)
{
    if (s == NULL || keys == NULL || w == NULL || out == NULL) {
        return;
    }
    for (size_t i = 0U; i < s->net_count; ++i) {
        w->sums[i] = 0U;
    }
    for (size_t i = 0U; i < s->pin_count; ++i) {
        w->ids[i] = cp_eval_pin_id(s, i, keys[s->pins[i].component]);
        out->ids[i] = w->ids[i];
        w->sums[s->pins[i].net] += mix(w->ids[i]);
    }
    cp_index_order(w->order, s->pin_count, by_id, w->ids);
    out->count = s->pin_count;
    for (size_t i = 0U; i < s->pin_count; ++i) {
        const CpSnapPin *pin = &s->pins[w->order[i]];
        const CpSnapNet *net = &s->nets[pin->net];
        out->pins[i].id = w->ids[w->order[i]];
        out->pins[i].net = w->sums[pin->net];
        out->pins[i].name = name_hash(cp_snap_text(s, net->name));
        out->pins[i].named = is_named(cp_snap_text(s, net->name));
        out->pins[i].at = w->order[i];
        out->pins[i].pick = w->picks[pin->component];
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
        row->name[id] = pins->pins[*at].named ? pins->pins[*at].name : 0U;
        /* The decision must be the same in each revision that has the pin. */
        row->pick = !row->known || row->pick == pins->pins[*at].pick
            ? pins->pins[*at].pick : CP_PICK_BOTH;
        row->known = true;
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

/* True when the two revisions connect the pin differently. */
static bool moves(const CpEvalRow *row, CpEvalRevisionId left,
                  CpEvalRevisionId right)
{
    return (bool)(row->present[left] != row->present[right]
                  || row->net[left] != row->net[right]
                  || row->no_connect[left] != row->no_connect[right]);
}

/* The proposal cannot take back a connection of the person: each one needs the
 * decision to keep it. */
static void check_pick(CpEvalRow *row)
{
    if (row->pick == CP_PICK_PROPOSED && row->present[CP_REV_BASELINE]
        && row->present[CP_REV_CURRENT]
        && moves(row, CP_REV_BASELINE, CP_REV_CURRENT)) {
        row->pick = CP_PICK_BOTH;
    }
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
        check_pick(row);
        w->group[i] = i;
        w->row_count++;
    }
    return (bool)!smallest(pins, at, &id);
}

/* The state that both changes together give, or that of the chosen side. */
static bool merge_state(const CpEvalRow *row, const bool state[CP_REV_COUNT])
{
    if (row->pick != CP_PICK_BOTH) {
        return state[row->pick == CP_PICK_CURRENT ? CP_REV_CURRENT
                                                  : CP_REV_PROPOSED];
    }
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
    if (order == 0) {
        order = order_numbers(o->work->rows[left].net[CP_REV_BASELINE],
                              o->work->rows[right].net[CP_REV_BASELINE]);
    }
    return order != 0 ? order : order_numbers(left, right);
}

void cp_eval_sort_rows(CpEvalPinWork *w, CpEvalRevisionId first, // NOLINT(bugprone-easily-swappable-parameters)
                       CpEvalRevisionId second)
{
    if (w == NULL) {
        return;
    }
    const Order order = {w, first, second};
    cp_index_order(w->order, w->row_count, by_keys, &order);
}

static void join(CpEvalPinWork *w, size_t left, size_t right)
{
    cp_eval_join(w->group, w->row_count, left, right);
}

static bool stays(const CpEvalRow *row)
{
    return merge_state(row, row->present);
}

/* A pin that follows both changes. */
static bool is_free(const CpEvalRow *row)
{
    return (bool)(row->pick == CP_PICK_BOTH && stays(row));
}

static bool same_net(const CpEvalRow *left, const CpEvalRow *right,
                     CpEvalRevisionId id)
{
    return (bool)(left->present[id] && right->present[id]
                  && left->net[id] == right->net[id]);
}

/* The place after the net of the side that starts at this place. */
static size_t end_of_net(const CpEvalPinWork *w, CpEvalRevisionId side, // NOLINT(bugprone-easily-swappable-parameters)
                         size_t start)
{
    const uint64_t net = w->rows[w->order[start]].net[side];
    size_t end = start;
    while (end < w->row_count && w->rows[w->order[end]].net[side] == net) {
        end++;
    }
    return end;
}

/* True when the side put pins of two nets of the baseline, or new pins, on
 * this net. */
static bool is_joined(const CpEvalPinWork *w, CpEvalRevisionId side, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t start, size_t end)
{
    const CpEvalRow *first = NULL;
    for (size_t i = start; i < end; ++i) {
        const CpEvalRow *row = &w->rows[w->order[i]];
        if (!row->present[side] || !is_free(row)) {
            continue;
        }
        if (first != NULL && !same_net(first, row, CP_REV_BASELINE)) {
            return true;
        }
        first = first == NULL ? row : first;
    }
    return false;
}

/* The other side moved this pin away from its net, and this side did not. */
static bool is_away(const CpEvalRow *row, CpEvalRevisionId side)
{
    return (bool)(row->home[side]
                  && row->away[side == CP_REV_CURRENT ? CP_REV_PROPOSED
                                                      : CP_REV_CURRENT]);
}

/* Join the pins that are from one net of the baseline to the first pin of the
 * net. A pin that the other side moved away follows the other side, except if
 * no pin of its net stayed. Return the place after these pins. */
static size_t join_origin(CpEvalPinWork *w, CpEvalRevisionId side, // NOLINT(bugprone-easily-swappable-parameters)
                          size_t start, size_t end, size_t *first)
{
    const uint64_t net = w->rows[w->order[start]].net[CP_REV_BASELINE];
    bool stayed = false;
    size_t next = start;
    for (; next < end
         && w->rows[w->order[next]].net[CP_REV_BASELINE] == net; ++next) {
        const CpEvalRow *row = &w->rows[w->order[next]];
        stayed = (bool)(stayed || (row->present[side] && is_free(row)
                                   && !is_away(row, side)));
    }
    for (size_t i = start; i < next; ++i) {
        const CpEvalRow *row = &w->rows[w->order[i]];
        if (row->present[side] && is_free(row)
            && (!stayed || !is_away(row, side))) {
            *first = *first == SIZE_MAX ? w->order[i] : *first;
            join(w, *first, w->order[i]);
        }
    }
    return next;
}

/* Join the pins of the net that starts at this place, if the side joined it
 * from different nets of the baseline. Return the place after the net. */
static size_t join_net(CpEvalPinWork *w, CpEvalRevisionId side, size_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t end = end_of_net(w, side, start);
    size_t first = SIZE_MAX;
    size_t at = is_joined(w, side, start, end) ? start : end;
    for (size_t i = start; i < end && at < end; ++i) {
        at = join_origin(w, side, at, end, &first);
    }
    return end;
}

static void join_side(CpEvalPinWork *w, CpEvalRevisionId side)
{
    size_t at = 0U;
    cp_eval_sort_rows(w, side, CP_REV_BASELINE);
    for (size_t i = 0U; i < w->row_count && at < w->row_count; ++i) {
        at = join_net(w, side, at);
    }
}

/* Pins of one net of the baseline that no side separated stay on one net. The
 * order of the current net, the proposed net and the net of the baseline puts
 * these pins together. */
static void join_same(CpEvalPinWork *w)
{
    size_t last = SIZE_MAX;
    cp_eval_sort_rows(w, CP_REV_CURRENT, CP_REV_PROPOSED);
    for (size_t i = 0U; i < w->row_count; ++i) {
        const size_t at = w->order[i];
        if (!is_free(&w->rows[at])) {
            continue;
        }
        if (last != SIZE_MAX
            && same_net(&w->rows[last], &w->rows[at], CP_REV_BASELINE)
            && same_net(&w->rows[last], &w->rows[at], CP_REV_CURRENT)
            && same_net(&w->rows[last], &w->rows[at], CP_REV_PROPOSED)) {
            join(w, last, at);
        }
        last = at;
    }
}

/* How good a pin shows the net of the side: a free pin that the other side did
 * not move away is the best one. 0 is a pin that does not show it. */
static unsigned rank_of(const CpEvalRow *row, CpEvalPick pick,
                        CpEvalRevisionId side)
{
    if (!row->present[side]) {
        return 0U;
    }
    if (is_free(row)) {
        return is_away(row, side) ? 2U : 3U;
    }
    return row->pick == pick ? 1U : 0U;
}

/* Put the pins with this decision on the net of their side that starts at this
 * place. This joins no other pins. Return the place after the net. */
static size_t join_decided_net(CpEvalPinWork *w, CpEvalPick pick, size_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpEvalRevisionId side = pick == CP_PICK_CURRENT ? CP_REV_CURRENT
                                                          : CP_REV_PROPOSED;
    const size_t end = end_of_net(w, side, start);
    size_t anchor = start;
    unsigned best = 0U;
    for (size_t i = start; i < end; ++i) {
        const unsigned rank = rank_of(&w->rows[w->order[i]], pick, side);
        anchor = rank > best ? w->order[i] : anchor;
        best = rank > best ? rank : best;
    }
    for (size_t i = start; i < end && best > 0U; ++i) {
        const CpEvalRow *row = &w->rows[w->order[i]];
        if (row->present[side] && row->pick == pick) {
            join(w, anchor, w->order[i]);
        }
    }
    return end;
}

static void join_decided(CpEvalPinWork *w, CpEvalPick pick)
{
    size_t at = 0U;
    cp_eval_sort_rows(w, pick == CP_PICK_CURRENT ? CP_REV_CURRENT : CP_REV_PROPOSED,
              CP_REV_BASELINE);
    for (size_t i = 0U; i < w->row_count && at < w->row_count; ++i) {
        at = join_decided_net(w, pick, at);
    }
}

static void make_groups(CpEvalPinWork *w)
{
    cp_eval_find_homes(w, CP_REV_CURRENT);
    cp_eval_find_homes(w, CP_REV_PROPOSED);
    join_same(w);
    join_side(w, CP_REV_CURRENT);
    join_side(w, CP_REV_PROPOSED);
    join_decided(w, CP_PICK_CURRENT);
    join_decided(w, CP_PICK_PROPOSED);
    for (size_t i = 0U; i < w->row_count; ++i) {
        w->group[i] = cp_eval_find(w->group, w->row_count, i);
    }
}

/* The pins of one net of the baseline on one expected net, for one side. */
typedef struct {
    /* The first pin that is not on the net that continues, and if there is one
     * on another net. */
    const CpEvalRow *moved;
    bool apart;
    /* This side moved each such pin to a net with other pins. */
    bool attached;
    /* There is a pin on the net that continues, and one that the other side
     * did not move away. */
    bool home;
    bool stays;
} Contents;

static bool is_same_group(const CpEvalPinWork *w, size_t left, size_t right)
{
    return (bool)(w->group[left] == w->group[right]
                  && same_net(&w->rows[left], &w->rows[right],
                              CP_REV_BASELINE));
}

static Contents read_contents(const CpEvalPinWork *w, CpEvalRevisionId side, // NOLINT(bugprone-easily-swappable-parameters)
                              size_t start, size_t end)
{
    Contents c = {NULL, false, true, false, false};
    for (size_t i = start; i < end; ++i) {
        const CpEvalRow *row = &w->rows[w->order[i]];
        if (!is_free(row)) {
            continue;
        }
        if (row->home[side]) {
            c.home = true;
            c.stays = (bool)(c.stays || !is_away(row, side));
            continue;
        }
        c.moved = c.moved == NULL ? row : c.moved;
        c.apart = (bool)(c.apart || !same_net(c.moved, row, side));
        c.attached = (bool)(c.attached && row->mixed[side]);
    }
    return c;
}

/* Two pins of one net of the baseline that a side separated cannot be on one
 * net because of the other side. The exception is a net to which each side
 * moved another one of these pins. */
static void find_contradiction(CpEvalPinWork *w, CpEvalRevisionId side, // NOLINT(bugprone-easily-swappable-parameters)
                               size_t start, size_t end)
{
    const Contents c = read_contents(w, side, start, end);
    if (!c.apart && (c.moved == NULL || !c.home || (c.attached && !c.stays))) {
        return;
    }
    for (size_t i = start; i < end; ++i) {
        CpEvalRow *row = &w->rows[w->order[i]];
        row->wrong = (bool)(row->wrong || is_free(row));
    }
}

static void find_contradictions(CpEvalPinWork *w)
{
    size_t start = 0U;
    cp_eval_sort_rows(w, CP_REV_COUNT, CP_REV_BASELINE);
    for (size_t i = 1U; i <= w->row_count; ++i) {
        if (i < w->row_count
            && is_same_group(w, w->order[start], w->order[i])) {
            continue;
        }
        /* One pin cannot be separated. */
        if (i - start > 1U) {
            find_contradiction(w, CP_REV_CURRENT, start, i);
            find_contradiction(w, CP_REV_PROPOSED, start, i);
        }
        start = i;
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
    cp_eval_sort_rows(w, CP_REV_COUNT, CP_REV_MERGED);
    compare_neighbours(w, true);
    cp_eval_sort_rows(w, CP_REV_MERGED, CP_REV_COUNT);
    compare_neighbours(w, false);
}

static bool is_wrong(const CpEvalRow *row)
{
    return (bool)(row->wrong
        || row->present[CP_REV_MERGED] != stays(row)
        || (row->present[CP_REV_MERGED]
            && row->no_connect[CP_REV_MERGED]
                != merge_state(row, row->no_connect)));
}

/* A side changed the connection of the pin, and the result is different. */
static bool is_lost(const CpEvalRow *row, CpEvalRevisionId side)
{
    return (bool)(moves(row, CP_REV_BASELINE, side)
                  && moves(row, side, CP_REV_MERGED));
}

static void count_pin(const CpEvalRow *row, CpEvalPinResult *r)
{
    if (is_wrong(row)) {
        if (r->wrong < (size_t)CP_EVAL_MAX_BROKEN) {
            r->wrong_ids[r->wrong] = row->id;
        }
        r->wrong++;
        r->lost += is_lost(row, CP_REV_PROPOSED) ? 1U : 0U;
        return;
    }
    if (row->pick != CP_PICK_BOTH
        && is_lost(row, row->pick == CP_PICK_CURRENT ? CP_REV_PROPOSED
                                                     : CP_REV_CURRENT)) {
        if (r->decided < (size_t)CP_EVAL_MAX_BROKEN) {
            r->decided_ids[r->decided] = row->id;
        }
        r->decided++;
    }
}

void cp_eval_check_pins(const CpEvalPins pins[CP_REV_COUNT],
                        CpEvalPinWork *w, CpEvalPinResult *result)
{
    if (pins == NULL || w == NULL || result == NULL) {
        return;
    }
    cp_zero_bytes(result, sizeof *result);
    const bool complete = make_rows(pins, w);
    make_groups(w);
    find_contradictions(w);
    find_differences(w);
    for (size_t i = 0U; i < w->row_count; ++i) {
        count_pin(&w->rows[i], result);
    }
    result->wrong += complete ? 0U : 1U;
}
