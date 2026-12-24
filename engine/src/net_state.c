#include "net_state.h"
#include "text.h"

void cp_state_start(CpNetState *state, const CpSnapshot *snapshot)
{
    cp_graph_start(&state->graph, snapshot);
    state->graph.locals = true;
    cp_zero_bytes(state->sums, sizeof state->sums);
    cp_zero_bytes(state->flags, sizeof state->flags);
    state->doubt = CP_DOUBT_NONE;
    state->alias = false;
    state->variables = 0U;
}

/* Text variables */

/* KiCad resolves ${NAME} and @{EXPRESSION}. */
static bool opens_variable(const char *text)
{
    return (bool)((text[0] == '$' || text[0] == '@') && text[1] == '{');
}

static bool is_variable(const char *name)
{
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (opens_variable(&name[i])) {
            return true;
        }
    }
    return false;
}

/* The end of the string that starts at this quotation mark. */
static size_t string_end(const char *text, size_t start, size_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t at = start + 1U;
    while (at < length && text[at] != '"') {
        at += text[at] == '\\' ? 2U : 1U;
    }
    return at < length ? at : length;
}

static void read_string(CpNetState *state, const char *file, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t length)
{
    bool variable = false;
    for (size_t i = 0U; i + 1U < length && !variable; ++i) {
        variable = opens_variable(&text[i]);
    }
    if (variable) {
        uint64_t hash = CP_HASH_START;
        cp_hash_fnv1a_text(&hash, file);
        cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
        state->variables += hash;
    }
}

/* KiCad 10 keeps the aliases in the project file, and it still reads those of a
 * sheet. */
void cp_state_text(CpNetState *state, const char *file, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                   size_t length)
{
    static const char alias[] = "(bus_alias";
    size_t same = 0U;
    for (size_t i = 0U; i < length; ++i) {
        if (text[i] == '"') {
            const size_t end = string_end(text, i, length);
            read_string(state, file, &text[i], end - i);
            i = end;
            same = 0U;
            continue;
        }
        same = text[i] == alias[same] ? same + 1U : (size_t)(text[i] == '(');
        if (alias[same] == '\0') {
            state->alias = true;
            same = 0U;
        }
    }
}

/* Nets */

void cp_state_follow(CpNetState *state, const CpNetSheet *x)
{
    (void)cp_rv_follow(x->map, CP_RV_ALL_LINES);
    cp_graph_number(&state->graph, x, (unsigned)CP_NET_CONNECTS);
}

static bool connects(const CpNetSheet *x, size_t node)
{
    return (bool)((cp_net_kind(x, node) & (unsigned)CP_NET_CONNECTS) != 0U);
}

/* The number of spots at one place. */
static size_t spots_at(const CpNetPlaces *p, size_t start)
{
    const CpNetSpot *first = &p->spots[p->order[start]];
    size_t count = 1U;
    while (start + count < p->count) {
        const CpNetSpot *spot = &p->spots[p->order[start + count]];
        if (spot->x != first->x || spot->y != first->y) {
            break;
        }
        count++;
    }
    return count;
}

/* Join all objects at one place, and the lines through it. */
static void join_place(CpNetState *state, const CpNetSheet *x, size_t start, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t count)
{
    const CpNetPlaces *p = x->places;
    size_t first = cp_net_limit(x);
    for (size_t i = 0U; i < count; ++i) {
        const size_t node = p->spots[p->order[start + i]].node;
        if (!connects(x, node)) {
            continue;
        }
        first = first == cp_net_limit(x) ? node : first;
        cp_graph_join(&state->graph, cp_graph_node(&state->graph, x, first),
                      cp_graph_node(&state->graph, x, node));
    }
    CpNetStep step = {0U, 0U, false};
    while (first != cp_net_limit(x)) {
        const size_t line = cp_net_line_through(x, &p->spots[p->order[start]],
                                                &step);
        if (line == (size_t)CP_RV_MAX_ITEMS) {
            break;
        }
        cp_graph_join(&state->graph, cp_graph_node(&state->graph, x, first),
                      cp_graph_node(&state->graph, x, line));
    }
}

/* A label names its own sheet. A name of another kind can join the nets of other
 * sheets. */
static void read_name(CpNetState *state, const CpNetSheet *x, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                      bool local)
{
    if (!is_variable(name)) {
        return;
    }
    for (size_t i = 0U; i < state->graph.compact_count && local; ++i) {
        state->flags[state->graph.base[x->sheet] + i] |=
            (uint8_t)CP_FLAG_VARIABLE;
    }
    state->doubt = local ? state->doubt : CP_DOUBT_VARIABLE;
}

static void read_flags(CpNetState *state, const CpNetSheet *x)
{
    const unsigned wide = (unsigned)(CP_NET_GLOBALS | CP_NET_PORTS
                                     | CP_NET_SHEET_PINS);
    const unsigned buses = (unsigned)(CP_NET_BUSES | CP_NET_ENTRIES);
    for (size_t i = 0U; i < x->map->item_count; ++i) {
        const unsigned kind = cp_net_kind(x, i);
        if ((kind & (wide | (unsigned)CP_NET_LOCALS)) != 0U) {
            read_name(state, x, cp_rv_word(x->map, x->map->items[i].name),
                      (bool)((kind & wide) == 0U));
        }
        if ((kind & buses) != 0U) {
            state->flags[cp_graph_node(&state->graph, x, i)] |=
                (uint8_t)CP_FLAG_BUS;
        }
    }
    for (size_t i = 0U; i < x->map->pin_count; ++i) {
        const CpRvPin *pin = &x->map->pins[i];
        if (pin->names_net) {
            read_name(state, x, cp_rv_word(x->map, pin->net_name), false);
        }
    }
}

void cp_state_add(CpNetState *state, const CpNetSheet *x)
{
    cp_graph_add(&state->graph, x);
    if (state->graph.lost) {
        return;
    }
    for (size_t at = 0U; at < x->places->count;) {
        const size_t count = spots_at(x->places, at);
        join_place(state, x, at, count);
        at += count;
    }
    read_flags(state, x);
}

void cp_state_join(CpNetState *state)
{
    if (state->graph.lost) {
        state->doubt = CP_DOUBT_LIMIT;
        return;
    }
    cp_graph_finish(&state->graph);
    for (size_t i = 0U; i < state->graph.node_count; ++i) {
        const uint32_t top = cp_graph_top(&state->graph, (uint32_t)i);
        state->flags[top] |= state->flags[i];
    }
}

uint64_t cp_state_of(const CpNetState *state, uint32_t top)
{
    return state->sums[top];
}

CpDoubt cp_state_doubt(const CpNetState *state, uint32_t top)
{
    if (state->doubt != CP_DOUBT_NONE) {
        return state->doubt;
    }
    if ((state->flags[top] & (unsigned)CP_FLAG_VARIABLE) != 0U) {
        return CP_DOUBT_VARIABLE;
    }
    return state->alias && (state->flags[top] & (unsigned)CP_FLAG_BUS) != 0U
        ? CP_DOUBT_ALIAS : CP_DOUBT_NONE;
}

/* State */

static void add_number(uint64_t *hash, uint64_t value)
{
    for (unsigned bit = 0U; bit < 64U; bit += 8U) {
        const unsigned char byte = (unsigned char)((value >> bit) & 0xFFU);
        cp_hash_fnv1a_update(hash, &byte, 1U);
    }
}

static void add_word(uint64_t *hash, const char *text)
{
    cp_hash_fnv1a_text(hash, text);
    cp_hash_fnv1a_text(hash, "\n");
}

/* Two sums of the objects at one place, in a fixed order. */
static uint64_t mix(uint64_t ends, uint64_t through, uint64_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint64_t hash = CP_HASH_START;
    add_number(&hash, end);
    add_number(&hash, ends);
    add_number(&hash, through);
    return hash;
}

/* Which end of a line or an entry is at the place. A change can open one end and
 * close the other one. */
static uint64_t end_at(const CpNetSheet *x, const CpNetSpot *spot)
{
    const unsigned kinds = (unsigned)(CP_NET_WIRES | CP_NET_BUSES
                                      | CP_NET_ENTRIES);
    const CpRvItem *item = cp_net_item(x, spot->node);
    if ((cp_net_kind(x, spot->node) & kinds) == 0U) {
        return 0U;
    }
    return item->x == spot->x && item->y == spot->y ? 1U : 2U;
}

/* What the object is, without what touches it. A reference is only a name. */
static uint64_t hash_object(const CpNetSheet *x, size_t node)
{
    const CpRvItem *item = cp_net_item(x, node);
    const char *uuid = cp_net_uuid(x, node);
    const bool is_pin = cp_net_is_pin(node);
    uint64_t hash = CP_HASH_START;
    add_number(&hash, cp_net_kind(x, node));
    add_word(&hash, uuid);
    if (uuid[0] == '\0') {
        add_number(&hash, (uint64_t)(is_pin ? cp_net_pin(x, node)->x : item->x));
        add_number(&hash, (uint64_t)(is_pin ? cp_net_pin(x, node)->y : item->y));
    }
    if (is_pin) {
        const CpRvPin *pin = cp_net_pin(x, node);
        add_word(&hash, cp_rv_word(x->map, pin->number));
        add_word(&hash, cp_rv_word(x->map, pin->name));
        add_word(&hash, cp_rv_word(x->map, pin->names_net ? pin->net_name : 0U));
        add_number(&hash, (uint64_t)pin->type);
        add_number(&hash, (pin->hidden ? 1U : 0U) | (item->power ? 2U : 0U)
                              | (item->power_local ? 4U : 0U));
    } else {
        add_word(&hash, cp_rv_word(x->map, item->name));
    }
    return hash;
}

/* Each object at the place gets the others, and so does each line through it. */
static void touch_place(CpNetState *state, const CpNetSheet *x, size_t start, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t count)
{
    const CpNetPlaces *p = x->places;
    const CpNetSpot *place = &p->spots[p->order[start]];
    uint64_t ends = 0U;
    uint64_t through = 0U;
    for (size_t i = 0U; i < count; ++i) {
        const size_t node = p->spots[p->order[start + i]].node;
        ends += connects(x, node) ? state->object[node] : 0U;
    }
    CpNetStep step = {0U, 0U, false};
    for (size_t line = cp_net_line_through(x, place, &step);
         line != (size_t)CP_RV_MAX_ITEMS;
         line = cp_net_line_through(x, place, &step)) {
        through += state->object[line];
    }
    for (size_t i = 0U; i < count; ++i) {
        const CpNetSpot *spot = &p->spots[p->order[start + i]];
        if (connects(x, spot->node)) {
            state->touch[spot->node] += mix(ends - state->object[spot->node],
                                            through, end_at(x, spot));
        }
    }
    cp_zero_bytes(&step, sizeof step);
    for (size_t line = cp_net_line_through(x, place, &step);
         line != (size_t)CP_RV_MAX_ITEMS && ends != 0U;
         line = cp_net_line_through(x, place, &step)) {
        state->touch[line] += mix(ends, through - state->object[line], 3U);
    }
}

void cp_state_touch(CpNetState *state, const CpNetSheet *x)
{
    cp_zero_bytes(state->touch, sizeof state->touch);
    for (size_t node = cp_net_first(x); node < cp_net_limit(x);
         node = cp_net_next(x, node)) {
        state->object[node] = hash_object(x, node);
    }
    for (size_t at = 0U; at < x->places->count;) {
        const size_t count = spots_at(x->places, at);
        touch_place(state, x, at, count);
        at += count;
    }
}

void cp_state_sum(CpNetState *state, const CpNetSheet *x)
{
    const char *path = cp_snap_text(x->s, x->s->sheets[x->sheet].path);
    for (size_t node = cp_net_first(x);
         node < cp_net_limit(x) && !state->graph.lost;
         node = cp_net_next(x, node)) {
        if (!connects(x, node) || !cp_net_is_used(x, node)) {
            continue;
        }
        uint64_t hash = CP_HASH_START;
        add_word(&hash, path);
        add_number(&hash, state->object[node]);
        add_number(&hash, state->touch[node]);
        state->sums[cp_graph_top(&state->graph,
            cp_graph_node(&state->graph, x, node))] += hash;
    }
}
