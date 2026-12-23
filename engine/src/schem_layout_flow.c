#include "schem_layout_flow.h"
#include "text.h"

/* The direction of the signals. The type and the side of a pin give the direction
 * at a unit. A bank has no direction of its own, because the pin numbers of a
 * resistor mean nothing. Its direction comes from the units and the ports on its
 * nets. */

enum { ANGLE_RIGHT = 0, ANGLE_LEFT = 180 };

/* How well a net of a bank is the place where the signal comes in. The order of
 * the pins decides only if nothing else does. */
typedef enum {
    RANK_NONE = 0,
    RANK_END,
    RANK_UPPER,
    RANK_FEEDBACK,
    RANK_LOOP,
    RANK_PORT,
    RANK_OUTPUT
} Rank;

static bool drives(CpPinType type)
{
    return (bool)(type == CP_PIN_OUTPUT || type == CP_PIN_TRI_STATE
                  || type == CP_PIN_OPEN_COLLECTOR
                  || type == CP_PIN_OPEN_EMITTER);
}

static const CpSchemPart *part_of(const CpPathSet *s, size_t component)
{
    return &s->design->parts[s->design->components[component].part];
}

static CpPathPin take_pin(const CpPathSet *s, size_t component, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchematic *d = s->design;
    const CpSchemPart *part = part_of(s, component);
    CpPathPin out;
    out.pin = &d->symbol_pins[part->symbol_pin_start + index];
    const int graph = cp_schem_graph_pin(d, component,
        d->record_pins[out.pin->record].number);
    const int net = graph < 0 ? CP_SCHEM_NONE : d->graph.pins[graph].net_index;
    out.net = net < 0 ? CP_SCHEM_NONE
        : cp_schem_local_net(d, &d->sheets[s->sheet], (size_t)net);
    /* The output of a regulator is a supply, and its wire goes to the port. */
    const bool source = (bool)(out.pin->type == CP_PIN_POWER_OUT);
    out.signal = (bool)(out.net >= 0 && (source || !s->rails[net]));
    out.drives = (bool)(source || drives(out.pin->type));
    return out;
}

static void find_uses(CpPathSet *s, size_t component)
{
    const size_t count = part_of(s, component)->symbol_pin_count;
    for (size_t i = 0U; i < count; ++i) {
        const CpPathPin pin = take_pin(s, component, i);
        if (pin.net >= 0) {
            s->driven[pin.net] = (bool)(s->driven[pin.net] || pin.drives);
            s->taken[pin.net] = (bool)(s->taken[pin.net]
                                       || pin.pin->type == CP_PIN_INPUT);
        }
    }
}

void cp_flow_start(CpPathSet *set)
{
    const CpSchematic *d = set->design;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (d->components[i].instance == d->sheets[set->sheet].first) {
            find_uses(set, i);
        }
    }
}

void cp_flow_add_unit(CpPathSet *set, size_t component, unsigned unit, // NOLINT(bugprone-easily-swappable-parameters)
                      bool side)
{
    const size_t count = part_of(set, component)->symbol_pin_count;
    if (set->unit_count >= sizeof set->units / sizeof set->units[0]
        || count > sizeof set->pins / sizeof set->pins[0] - set->pin_count) {
        return;
    }
    CpPathUnit own = {component, unit, side, false, set->pin_count, 0U};
    for (size_t i = 0U; i < count; ++i) {
        const CpPathPin pin = take_pin(set, component, i);
        if (pin.pin->unit == 0U || pin.pin->unit == unit) {
            set->pins[own.first + own.count] = pin;
            own.count++;
        }
    }
    set->pin_count += own.count;
    set->units[set->unit_count] = own;
    set->unit_count++;
}

/* True if the unit gives this net at the right side, or takes it at the left
 * side. A net that the unit gives and takes is a feedback. */
bool cp_flow_side(const CpPathSet *s, const CpPathUnit *u, int net,
                  bool gives)
{
    const unsigned angle = gives ? (unsigned)ANGLE_LEFT : (unsigned)ANGLE_RIGHT;
    for (size_t i = 0U; i < u->count; ++i) {
        const CpPathPin *pin = &s->pins[u->first + i];
        if (pin->net == net && pin->signal && pin->drives == gives
            && pin->pin->angle == angle) {
            return true;
        }
    }
    return false;
}

/* The next net after last, in the order of the pins, that the unit gives or
 * takes. index is the place of the search. */
int cp_flow_next(const CpPathSet *s, const CpPathUnit *u, bool gives,
                 size_t *index)
{
    while (*index < u->count) {
        const CpPathPin *pin = &s->pins[u->first + *index];
        *index += 1U;
        if (pin->signal && pin->drives == gives
            && cp_flow_side(s, u, pin->net, gives)
            && (gives || !cp_flow_side(s, u, pin->net, true))) {
            return pin->net;
        }
    }
    return CP_SCHEM_NONE;
}

static bool gives_supply(const CpPathPin *pin)
{
    return (bool)(pin->net >= 0 && pin->pin->type == CP_PIN_POWER_OUT);
}

/* The only device, if it gives a supply, or CP_SCHEM_NONE. */
int cp_flow_source(const CpPathSet *set)
{
    int found = CP_SCHEM_NONE;
    for (size_t i = 0U; i < set->unit_count; ++i) {
        if (!set->units[i].side && found >= 0) {
            return CP_SCHEM_NONE;
        }
        found = set->units[i].side ? found : (int)i;
    }
    const CpPathUnit *u = found < 0 ? NULL : &set->units[found];
    size_t i = 0U;
    while (u != NULL && i < u->count
           && !gives_supply(&set->pins[u->first + i])) {
        i++;
    }
    return u != NULL && i < u->count ? found : CP_SCHEM_NONE;
}

/* True if the bank is on the output of a regulator, for example the divider that
 * sets its voltage. */
bool cp_flow_loads(const CpPathSet *set, const CpBankRange *range)
{
    const int source = cp_flow_source(set);
    for (size_t i = 0U; source >= 0 && i < set->units[source].count; ++i) {
        const CpPathPin *pin = &set->pins[set->units[source].first + i];
        if (gives_supply(pin) && cp_bank_has(set->bank, range, pin->net)) {
            return true;
        }
    }
    return false;
}

static bool takes(const CpPathSet *s, const CpPathUnit *u, int net)
{
    return (bool)(cp_flow_side(s, u, net, false)
                  && !cp_flow_side(s, u, net, true));
}

/* Banks */

static bool is_signal(const CpPathSet *s, int net)
{
    return (bool)(net >= 0 && !s->rails[s->design->nets[net].net]);
}

/* True if the unit takes a net of a part of this set. */
static bool takes_from(const CpPathSet *s, const CpPathUnit *u, size_t owner)
{
    const CpBankSet *bank = s->bank;
    size_t i = 0U;
    while (i < bank->part_count
           && !(bank->parts[i].set == owner
                && (takes(s, u, bank->parts[i].nets[0])
                    || takes(s, u, bank->parts[i].nets[1])))) {
        i++;
    }
    return (bool)(i < bank->part_count);
}

/* A unit gives this net and takes another net of the same set. */
static bool is_feedback(const CpPathSet *s, size_t owner, int net) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (i < s->unit_count
           && !(cp_flow_side(s, &s->units[i], net, true)
                && takes_from(s, &s->units[i], owner))) {
        i++;
    }
    return (bool)(i < s->unit_count);
}

/* Parts from this net to two different supplies, as in a voltage divider. */
static bool is_divider(const CpPathSet *s, int net)
{
    const CpBankSet *bank = s->bank;
    int supply = CP_SCHEM_NONE;
    for (size_t i = 0U; i < bank->part_count; ++i) {
        const int *nets = bank->parts[i].nets;
        const int other = nets[0] == net ? nets[1]
            : nets[1] == net ? nets[0] : CP_SCHEM_NONE;
        if (other < 0 || is_signal(s, other)) {
            continue;
        }
        if (supply >= 0 && supply != other) {
            return true;
        }
        supply = other;
    }
    return false;
}

/* A net without an output or an input: a port with one part comes from outside,
 * and a net that is only at upper ends is the usual input of a filter. */
static Rank rank_passive(const CpPathSet *s, int net)
{
    size_t ends[2] = {0U, 0U};
    for (size_t i = 0U; i < s->bank->part_count; ++i) {
        ends[0] += s->bank->parts[i].nets[0] == net ? 1U : 0U;
        ends[1] += s->bank->parts[i].nets[1] == net ? 1U : 0U;
    }
    const bool single = (bool)(ends[0] + ends[1] == 1U);
    if (single && s->design->nets[net].port) {
        return RANK_PORT;
    }
    if (ends[1] == 0U && !is_divider(s, net)) {
        return RANK_UPPER;
    }
    return single ? RANK_END : RANK_NONE;
}

/* reached has the nets after this set. */
static Rank rank_of(const CpPathSet *s, size_t owner, int net) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!is_signal(s, net)) {
        return RANK_NONE;
    }
    if (s->driven[net]) {
        return !s->reached[net] ? RANK_OUTPUT
            : is_feedback(s, owner, net) ? RANK_FEEDBACK : RANK_LOOP;
    }
    return s->taken[net] ? RANK_NONE : rank_passive(s, net);
}

static bool reach_net(CpPathSet *s, int net)
{
    if (!is_signal(s, net) || s->reached[net]) {
        return false;
    }
    s->reached[net] = true;
    return true;
}

/* The nets after the units that take a reached net. */
static bool pass_units(CpPathSet *s)
{
    bool changed = false;
    for (size_t i = 0U; i < s->unit_count; ++i) {
        const CpPathUnit *u = &s->units[i];
        bool open = false;
        for (size_t k = 0U; k < u->count; ++k) {
            const CpPathPin *pin = &s->pins[u->first + k];
            open = (bool)(open || (pin->signal && !pin->drives
                                   && s->reached[pin->net]));
        }
        for (size_t k = 0U; k < u->count && open; ++k) {
            const CpPathPin *pin = &s->pins[u->first + k];
            changed = (bool)((pin->drives && reach_net(s, pin->net))
                             || changed);
        }
    }
    return changed;
}

/* The nets after the parts of the other sets. Only a unit reaches an output. */
static bool pass_parts(CpPathSet *s, size_t owner)
{
    bool changed = false;
    for (size_t i = 0U; i < s->bank->part_count; ++i) {
        const CpBankPart *part = &s->bank->parts[i];
        for (size_t end = 0U; end < 2U && part->set != owner; ++end) {
            const int from = part->nets[end];
            const int to = part->nets[1U - end];
            changed = (bool)((is_signal(s, from) && s->reached[from] && to >= 0
                              && !s->driven[to] && reach_net(s, to))
                             || changed);
        }
    }
    return changed;
}

/* Find all nets after this set. An output among them is a feedback. */
static void find_reached(CpPathSet *s, size_t owner)
{
    const CpBankSet *bank = s->bank;
    bool more = false;
    cp_zero_bytes(s->reached, sizeof s->reached);
    for (size_t i = 0U; i < 2U * bank->part_count; ++i) {
        const int net = bank->parts[i / 2U].nets[i % 2U];
        if (bank->parts[i / 2U].set != owner || !is_signal(s, net)) {
            continue;
        }
        more = (bool)(more || s->driven[net]);
        s->reached[net] = !s->driven[net];
    }
    const size_t limit = s->unit_count + bank->part_count;
    for (size_t i = 0U; i < limit && more; ++i) {
        const bool units = pass_units(s);
        more = (bool)(pass_parts(s, owner) || units);
    }
}

/* The net with the highest rank, in the order of the parts. */
static int find_entry(const CpPathSet *s, size_t owner)
{
    const CpBankSet *bank = s->bank;
    Rank best = RANK_NONE;
    int entry = CP_SCHEM_NONE;
    for (size_t i = 2U * owner; i < 2U * bank->part_count; ++i) {
        const CpBankPart *part = &bank->parts[i / 2U];
        const int net = part->nets[i % 2U];
        const Rank rank = part->set == owner ? rank_of(s, owner, net)
                                             : RANK_NONE;
        entry = rank > best ? net : entry;
        best = rank > best ? rank : best;
    }
    return entry;
}

void cp_flow_entries(CpPathSet *set)
{
    CpBankSet *bank = set->bank;
    for (size_t owner = 0U; owner < bank->part_count; ++owner) {
        if (bank->parts[owner].set == owner) {
            find_reached(set, owner);
            bank->entries[owner] = find_entry(set, owner);
        }
    }
}

bool cp_flow_gives(const CpPathSet *set, const CpBankRange *range, int net)
{
    if (!is_signal(set, net) || set->driven[net] || net == range->entry
        || (!set->taken[net] && rank_passive(set, net) != RANK_NONE)) {
        return false;
    }
    /* Without an input, the signal comes from a divider. */
    bool given = (bool)(range->entry >= 0);
    for (size_t i = 0U; i < 2U * set->bank->part_count && !given; ++i) {
        const int own = set->bank->parts[i / 2U].nets[i % 2U];
        given = (bool)(is_signal(set, own)
                       && cp_bank_has(set->bank, range, own)
                       && is_divider(set, own));
    }
    return given;
}
