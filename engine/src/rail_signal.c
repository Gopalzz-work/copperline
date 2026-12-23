#include "rail_eval.h"
#include "text.h"

/* Drivers and receivers of each net: the logic levels, the input limits and
 * the paths that can power a part through a signal pin. */

enum { RATIO_ONE = 1000000, MAX_CONTACTS = 64 };

/* The supply of a pin. domain is the rail that feeds the supply rail through
 * series parts. above has one bit for each rail that must be present for the
 * supply rail, which has a bit too. CP_RAIL_NONE is a supply outside the
 * model. */
typedef struct {
    int rail;
    int domain;
    uint32_t above;
} Supply;

/* One pin of a port. */
typedef struct {
    int pin;
    int port;
    CpRailRole role;
    Supply supply;
} Contact;

/* A net that is a rail has the rail as one more driver of a high level. */
typedef struct {
    const CpRailEval *eval;
    size_t net;
    int point;
    CpRailTrace base;
    Contact contacts[MAX_CONTACTS];
    size_t count;
    Supply tie; /* The rail that is the net itself. */
    int ret;
} Signal;

/* ratio * supply + offset. Without a rail the level is the offset. */
typedef struct {
    int rail;
    int64_t ratio;
    int64_t offset;
} Level;

typedef enum {
    ROLE_DRIVES_HIGH = 1,
    ROLE_DRIVES_LOW = 2,
    ROLE_RECEIVES = 4,
    ROLE_SHARES = 8 /* It must not drive at the same time as another. */
} RoleBit;

static unsigned role_bits(CpRailRole role)
{
    switch (role) {
    case CP_RAIL_INPUT:
        return (unsigned)ROLE_RECEIVES;
    case CP_RAIL_OUTPUT:
        return (unsigned)ROLE_DRIVES_HIGH | (unsigned)ROLE_DRIVES_LOW;
    case CP_RAIL_OPEN_DRAIN:
        return (unsigned)ROLE_DRIVES_LOW;
    case CP_RAIL_OPEN_DRAIN_IO:
        return (unsigned)ROLE_DRIVES_LOW | (unsigned)ROLE_RECEIVES;
    case CP_RAIL_TRI_STATE:
        return (unsigned)ROLE_DRIVES_HIGH | (unsigned)ROLE_DRIVES_LOW
            | (unsigned)ROLE_SHARES;
    case CP_RAIL_BIDIRECTIONAL:
        return (unsigned)ROLE_DRIVES_HIGH | (unsigned)ROLE_DRIVES_LOW
            | (unsigned)ROLE_SHARES | (unsigned)ROLE_RECEIVES;
    case CP_RAIL_PULL_UP:
    default:
        return 0U;
    }
}

static bool has_bit(const Contact *c, RoleBit bit)
{
    return (bool)((role_bits(c->role) & (unsigned)bit) != 0U);
}

/* Contacts */

/* Follow the sources from a rail to the source outside the model. */
static Supply find_supply(const CpRailEval *e, CpRailTrace *trace, int rail)
{
    const CpRailFacts *f = e->facts;
    Supply supply = {rail, rail, 0U};
    bool series = true;
    int at = rail;
    for (size_t i = 0U; at >= 0 && i < (size_t)CP_RAIL_MAX_RAILS; ++i) {
        supply.above |= 1U << (unsigned)cp_rail_position(e, at);
        supply.domain = series ? at : supply.domain;
        int source = cp_rail_source_of(
            e, trace, cp_circuit_find_net(&f->graph, f->model.items[at].id));
        if (source < 0) {
            break;
        }
        const CpRailDeclaration *d = cp_rail_read(e, trace, source);
        series = (bool)(series && d->choice == (unsigned)CP_RAIL_PASS);
        at = d->choice == (unsigned)CP_RAIL_EXTERNAL ? CP_RAIL_NONE
            : cp_rail_of_pin(f, cp_rail_first_pin(f, source, &d->inputs, 0U));
    }
    return supply;
}

/* True when the type in the record is that of the role and of no other one. */
static bool type_agrees(CpRailRole role, CpPinType type)
{
    static const CpPinType types[] = {CP_PIN_TYPE_NONE,
        [CP_RAIL_INPUT] = CP_PIN_INPUT, [CP_RAIL_OUTPUT] = CP_PIN_OUTPUT,
        [CP_RAIL_OPEN_DRAIN] = CP_PIN_OPEN_COLLECTOR,
        [CP_RAIL_TRI_STATE] = CP_PIN_TRI_STATE,
        [CP_RAIL_BIDIRECTIONAL] = CP_PIN_BIDIRECTIONAL,
        [CP_RAIL_PULL_UP] = CP_PIN_PASSIVE,
        [CP_RAIL_OPEN_DRAIN_IO] = CP_PIN_OPEN_COLLECTOR};
    return (bool)((size_t)role < sizeof types / sizeof types[0]
                  && types[role] == type);
}

static void add_contact(Signal *s, int pin)
{
    const CpRailFacts *f = s->eval->facts;
    int port = f->pins[pin].port;
    const CpRailDeclaration *d = cp_rail_read(s->eval, &s->base, port);
    if (s->count >= (size_t)MAX_CONTACTS) {
        s->eval->check->overflow = true;
        return;
    }
    Contact *c = &s->contacts[s->count];
    c->pin = pin;
    c->port = port;
    c->role = (CpRailRole)d->choice;
    int rail = CP_RAIL_NONE;
    if (d->other[0] != '\0') {
        rail = cp_rail_of_pin(f, cp_rail_pin(
            f, (int)f->graph.pins[pin].component_index, d->other));
        if (rail < 0) {
            cp_rail_block_input(s->eval, &s->base, CP_RAIL_CODE_NOT_ON_RAIL,
                                CP_RAIL_INPUT_DECLARATION, (size_t)port);
        }
    } else if (c->role == CP_RAIL_PULL_UP) {
        cp_rail_block_input(s->eval, &s->base, CP_RAIL_CODE_MISSING_SUPPLY_PIN,
                            CP_RAIL_INPUT_DECLARATION, (size_t)port);
    }
    if (!type_agrees(c->role, f->pins[pin].type)) {
        s->base.assumptions |= (unsigned)CP_RAIL_ASSUME_PIN_ROLE;
    }
    c->supply = find_supply(s->eval, &s->base, rail);
    s->count++;
}

/* A pin of a signal without a port. A passive part can load the net as much as
 * another one, so only a reviewed reason for no load replaces the port. It does
 * not replace the port of a contact that has a signal of the mating part. */
static void add_other_pin(Signal *s, int pin)
{
    const CpRailFacts *f = s->eval->facts;
    const CpRailPin *role = &f->pins[pin];
    if (role->type == CP_PIN_FREE) {
        return;
    }
    if (role->use == CP_RAIL_USE_LOAD && !cp_rail_signal_type(role->type)
        && f->model.items[role->supply_owner].reason[0] != '\0') {
        (void)cp_rail_read(s->eval, &s->base, role->supply_owner);
        s->base.assumptions |= (unsigned)CP_RAIL_ASSUME_NO_LOAD_ON_SIGNAL;
        if (!role->signal_contact) {
            return;
        }
    }
    cp_rail_block_pin(f, &s->base, CP_RAIL_CODE_UNDECLARED_PORT, pin);
}

static void collect(Signal *s)
{
    const CpRailFacts *f = s->eval->facts;
    const CpRailNet *net = cp_rail_read_net(s->eval, &s->base, (int)s->net);
    s->tie = find_supply(s->eval, &s->base, net->rail);
    s->ret = net->ret;
    if (net->interface >= 0) {
        const CpRailDeclaration *d =
            cp_rail_read(s->eval, &s->base, net->interface);
        s->base.assumptions |= d->reason[0] != '\0'
            ? (unsigned)CP_RAIL_ASSUME_EXCLUSIVE : 0U;
    } else if (s->tie.rail < 0 && s->ret < 0) {
        cp_rail_block_input(s->eval, &s->base, CP_RAIL_CODE_UNDECLARED_INTERFACE,
                            CP_RAIL_INPUT_NET, s->net);
    }
    for (size_t i = 0U; i < (size_t)f->graph.nets[s->net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, s->net, i);
        if (pin < 0
            || !f->components[f->graph.pins[pin].component_index].fitted) {
            continue;
        }
        if (f->pins[pin].port >= 0) {
            add_contact(s, pin);
        } else if (s->tie.rail < 0 && s->ret < 0) {
            add_other_pin(s, pin);
        }
    }
}

static CpRailResult *begin(const Signal *s, const char *kind, int point) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *name = s->eval->facts->graph.nets[s->net].name;
    const CpRailKey key = {kind, name, "", point, CP_RAIL_NONE};
    CpRailResult *r = cp_rail_begin(s->eval, &key);
    if (r != NULL) {
        cp_rail_merge(&r->trace, &s->base);
        cp_rail_place_net(name, &r->limiting);
        r->requirements = s->eval->facts->nets[s->net].interface;
    }
    return r;
}

/* Drivers */

typedef struct {
    size_t outputs;
    size_t shared;
    size_t drains;
    size_t pulls;
    size_t receivers;
} Roles;

static Roles count_roles(const Signal *s)
{
    Roles roles = {0U, 0U, 0U, 0U, 0U};
    for (size_t i = 0U; i < s->count; ++i) {
        const Contact *c = &s->contacts[i];
        roles.outputs += c->role == CP_RAIL_OUTPUT ? 1U : 0U;
        roles.shared += has_bit(c, ROLE_SHARES) ? 1U : 0U;
        roles.drains += c->role == CP_RAIL_OPEN_DRAIN
                || c->role == CP_RAIL_OPEN_DRAIN_IO ? 1U : 0U;
        roles.pulls += c->role == CP_RAIL_PULL_UP ? 1U : 0U;
        roles.receivers += has_bit(c, ROLE_RECEIVES) ? 1U : 0U;
    }
    return roles;
}

/* Name the first two pins with a role that can drive. */
static void place_drivers(const Signal *s, CpRailResult *r)
{
    size_t found = 0U;
    for (size_t i = 0U; i < s->count && found < 2U; ++i) {
        if (has_bit(&s->contacts[i], ROLE_DRIVES_LOW)) {
            cp_rail_place_pin(s->eval->facts, s->contacts[i].pin,
                              found == 0U ? &r->limiting : &r->counterpart);
            found++;
        }
    }
}

static void check_drive(const Signal *s)
{
    CpRailResult *r = begin(s, "drive", CP_RAIL_NONE);
    if (r == NULL) {
        return;
    }
    const Roles n = count_roles(s);
    const char *name = r->id;
    CpRailCode reason = CP_RAIL_CODE_NONE;
    place_drivers(s, r);
    if (n.outputs + n.shared + n.drains == 0U) {
        cp_rail_block(&r->trace, CP_RAIL_CODE_NO_DRIVER, name);
    }
    if (n.receivers == 0U) {
        cp_rail_block(&r->trace, CP_RAIL_CODE_NO_RECEIVER, name);
    }
    if (n.outputs > 1U || (n.outputs == 1U && n.drains > 0U)) {
        reason = CP_RAIL_CODE_OUTPUT_CONTENTION;
    } else if (n.drains > 0U && n.pulls == 0U) {
        reason = CP_RAIL_CODE_MISSING_PULL_UP;
    }
    if (n.shared > 0U && n.outputs + n.shared + n.drains > 1U
        && (r->trace.assumptions & (unsigned)CP_RAIL_ASSUME_EXCLUSIVE) == 0U) {
        cp_rail_block(&r->trace, CP_RAIL_CODE_EXCLUSIVE_DRIVE, name);
    }
    if (n.outputs == 0U && n.pulls == 0U) {
        r->trace.assumptions |= (unsigned)CP_RAIL_ASSUME_FLOATS;
    }
    cp_rail_finish(r, reason);
}

/* True for a fitted pin that gives a level to a rail or to a return. The
 * output of a source belongs on a rail, but not on a return. An output without
 * a port counts too. */
static bool drives_tied(const CpRailFacts *f, int pin)
{
    const CpRailPin *p = &f->pins[pin];
    const CpCircuitPin *c = &f->graph.pins[pin];
    if (!f->components[c->component_index].fitted) {
        return false;
    }
    if (p->use == CP_RAIL_USE_OUTPUT) {
        return (bool)(f->nets[c->net_index].ret >= 0);
    }
    return (bool)(p->port >= 0
        ? f->model.items[p->port].choice != (unsigned)CP_RAIL_INPUT
        : p->type == CP_PIN_OUTPUT);
}

/* A driver on a net that a rail or a return holds. */
static void check_tied(const Signal *s)
{
    const CpRailFacts *f = s->eval->facts;
    CpRailResult *r = begin(s, "drive", CP_RAIL_NONE);
    size_t found = 0U;
    if (r == NULL) {
        return;
    }
    for (size_t i = 0U; i < (size_t)f->graph.nets[s->net].pin_count
                        && found < 2U; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, s->net, i);
        if (pin >= 0 && drives_tied(f, pin)) {
            cp_rail_place_pin(f, pin,
                              found == 0U ? &r->limiting : &r->counterpart);
            found++;
        }
    }
    cp_rail_finish(r, found > 0U ? CP_RAIL_CODE_OUTPUT_ON_RAIL
                                 : CP_RAIL_CODE_NONE);
}

/* Levels */

static const CpRailFigure *voltage_of(const Signal *s, int rail)
{
    return &s->eval->check
        ->figures[cp_rail_position(s->eval, rail)][s->point].voltage;
}

/* Depend on the voltage of a rail. Return false when it is not known. */
static bool use_rail(const Signal *s, CpRailTrace *trace, int rail)
{
    if (rail < 0) {
        return true;
    }
    const CpRailFigure *voltage = voltage_of(s, rail);
    cp_rail_merge(trace, &voltage->trace);
    return (bool)(voltage->trace.blocker_count == 0U);
}

/* Read one level of a contact. high selects the upper bound. */
static bool read_level(const Signal *s, CpRailTrace *trace, const Contact *c, // NOLINT(bugprone-easily-swappable-parameters)
                       CpRailSlot slot, bool high, Level *out)
{
    CpRailValue value;
    if (!cp_rail_number(s->eval, trace, c->port, slot, s->point,
                        high ? CP_RAIL_NEED_HIGH : CP_RAIL_NEED_LOW, &value)) {
        return false;
    }
    *out = (Level){CP_RAIL_NONE, 0, high ? value.high : value.low};
    if (!value.scaled) {
        return true;
    }
    if (c->supply.rail < 0) {
        cp_rail_block_input(s->eval, trace, CP_RAIL_CODE_MISSING_SUPPLY_PIN,
                            CP_RAIL_INPUT_DECLARATION, (size_t)c->port);
        return false;
    }
    out->rail = c->supply.rail;
    out->ratio = value.of_supply;
    return use_rail(s, trace, c->supply.rail);
}

/* The level at one end of the supply range. */
static bool level_at(const Signal *s, const Level *level, bool top, // NOLINT(bugprone-easily-swappable-parameters)
                     CpRounding rounding, int64_t *out)
{
    int64_t scaled = 0;
    if (level->rail < 0) {
        *out = level->offset;
        return true;
    }
    const CpRailFigure *voltage = voltage_of(s, level->rail);
    int64_t supply = top ? voltage->high : voltage->low;
    return (bool)(supply >= 0
        && cp_rail_scale(supply, level->ratio, (int64_t)RATIO_ONE, rounding,
                         &scaled)
        && cp_rail_add(scaled, level->offset, out));
}

/* One comparison: value must be at least the limit, or at most the limit. The
 * two supplies of one rail move together, so only equal ends are compared. The
 * value rounds away from the limit and the limit rounds to the strict side. */
typedef struct {
    Level value;
    Level limit;
    bool minimum;
    CpDimension dimension;
} Pair;

typedef struct {
    bool any;
    int64_t pair[2];
    int64_t margin;
} Worst;

static bool worst_of(const Signal *s, const Pair *p, Worst *worst)
{
    CpRounding value_round = p->minimum ? CP_ROUND_DOWN : CP_ROUND_UP;
    CpRounding limit_round = p->minimum ? CP_ROUND_UP : CP_ROUND_DOWN;
    bool same = (bool)(p->value.rail >= 0 && p->value.rail == p->limit.rail);
    for (unsigned corner = 0U; corner < 4U; ++corner) {
        bool value_top = (bool)((corner & 1U) != 0U);
        bool limit_top = (bool)((corner & 2U) != 0U);
        int64_t value = 0;
        int64_t limit = 0;
        int64_t margin = 0;
        if (same && value_top != limit_top) {
            continue;
        }
        if (!level_at(s, &p->value, value_top, value_round, &value)
            || !level_at(s, &p->limit, limit_top, limit_round, &limit)
            || !cp_rail_subtract(p->minimum ? value : limit,
                                 p->minimum ? limit : value, &margin)) {
            return false;
        }
        if (!worst->any || margin < worst->margin) {
            *worst = (Worst){true, {value, limit}, margin};
        }
    }
    return true;
}

/* Keep the pair of contacts with the smallest margin in the result. */
typedef struct {
    CpRailResult *result;
    Worst worst;
    bool minimum;
    CpRailCode reason;
    bool found; /* A driver and a receiver, also of one supply domain. */
} Search;

static void consider(const Signal *s, Search *search, const Pair *p,
                     const Contact *driver, const Contact *receiver) // NOLINT(bugprone-easily-swappable-parameters)
{
    Worst worst = {false, {0, 0}, 0};
    if (!worst_of(s, p, &worst)) {
        cp_rail_block_input(s->eval, &search->result->trace,
                            CP_RAIL_CODE_OVERFLOW, CP_RAIL_INPUT_NET, s->net);
        return;
    }
    if (search->worst.any && worst.margin >= search->worst.margin) {
        return;
    }
    search->worst = worst;
    cp_rail_place_pin(s->eval->facts, receiver->pin, &search->result->limiting);
    if (driver == NULL) {
        cp_rail_place_net(s->eval->facts->graph.nets[s->net].name,
                          &search->result->counterpart);
        return;
    }
    cp_rail_place_pin(s->eval->facts, driver->pin,
                      &search->result->counterpart);
    if (driver->role == CP_RAIL_PULL_UP
        && search->reason == CP_RAIL_CODE_INPUT_ABOVE_LIMIT) {
        search->reason = CP_RAIL_CODE_PULL_UP_DOMAIN;
    } else if (search->reason == CP_RAIL_CODE_PULL_UP_DOMAIN
               && driver->role != CP_RAIL_PULL_UP) {
        search->reason = CP_RAIL_CODE_INPUT_ABOVE_LIMIT;
    }
}

/* Finish with the worst pair. Without a pair, empty applies. */
static void conclude(const Signal *s, Search *search, CpRailCode empty)
{
    CpRailResult *r = search->result;
    if (search->worst.any) {
        cp_rail_compare(r, search->worst.pair, search->minimum, CP_DIM_VOLTAGE,
                        search->reason);
    } else if (empty == CP_RAIL_CODE_SAME_DOMAIN && search->found) {
        cp_rail_not_applicable(r, empty);
    } else {
        cp_rail_block_input(s->eval, &r->trace,
            empty == CP_RAIL_CODE_SAME_DOMAIN ? CP_RAIL_CODE_NO_DRIVER : empty,
            CP_RAIL_INPUT_NET, s->net);
        cp_rail_finish(r, CP_RAIL_CODE_NONE);
    }
}

/* Logic levels */

/* The level of a pull-up or a rail is its supply less the stated drop. */
static bool pulled_level(const Signal *s, CpRailTrace *trace, const Contact *c, // NOLINT(bugprone-easily-swappable-parameters)
                         bool highest, Level *out)
{
    CpRailValue drop;
    if (c->supply.rail < 0 || !use_rail(s, trace, c->supply.rail)) {
        return false;
    }
    *out = (Level){c->supply.rail, (int64_t)RATIO_ONE, 0};
    if (highest) {
        return true;
    }
    return (bool)(cp_rail_number(s->eval, trace, c->port, CP_RAIL_DROP,
                                 s->point, CP_RAIL_NEED_HIGH, &drop)
                  && cp_rail_subtract(0, drop.high, &out->offset));
}

/* The level that a contact gives to the net: the lowest high level, or the
 * highest low level. */
static bool driven_level(const Signal *s, CpRailTrace *trace, const Contact *c, // NOLINT(bugprone-easily-swappable-parameters)
                         bool high, Level *out)
{
    if (c->role == CP_RAIL_PULL_UP) {
        return pulled_level(s, trace, c, false, out);
    }
    return read_level(s, trace, c, high ? CP_RAIL_VOH : CP_RAIL_VOL, !high,
                      out);
}

static bool gives_level(const Contact *c, bool high, bool output) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (c->role == CP_RAIL_PULL_UP) {
        return (bool)(high && !output);
    }
    return has_bit(c, high ? ROLE_DRIVES_HIGH : ROLE_DRIVES_LOW);
}

static void compare_logic(const Signal *s, Search *search, const Contact *driver,
                          const Contact *receiver, bool high)
{
    CpRailTrace *trace = &search->result->trace;
    Pair pair = {{CP_RAIL_NONE, 0, 0}, {CP_RAIL_NONE, 0, 0}, high,
                 CP_DIM_VOLTAGE};
    bool good = read_level(s, trace, receiver,
                           high ? CP_RAIL_VIH : CP_RAIL_VIL, !high,
                           &pair.limit);
    if (driver != NULL) {
        good = (bool)(driven_level(s, trace, driver, high, &pair.value)
                      && good);
    } else if (s->tie.rail >= 0) {
        good = (bool)(use_rail(s, trace, s->tie.rail) && good);
        pair.value = (Level){s->tie.rail, (int64_t)RATIO_ONE, 0};
    }
    if (good) {
        consider(s, search, &pair, driver, receiver);
    }
}

/* Compare one receiver with each contact that gives the level. */
static void compare_drivers(const Signal *s, Search *search, size_t index,
                            bool high)
{
    bool output = (bool)(count_roles(s).outputs > 0U);
    for (size_t i = 0U; i < s->count; ++i) {
        if (i != index && gives_level(&s->contacts[i], high, output)) {
            compare_logic(s, search, &s->contacts[i], &s->contacts[index],
                          high);
        }
    }
}

static void check_logic(const Signal *s, bool high)
{
    CpRailResult *r = begin(s, high ? "logic_high" : "logic_low", s->point);
    if (r == NULL) {
        return;
    }
    Search search = {r, {false, {0, 0}, 0}, high,
        high ? CP_RAIL_CODE_HIGH_BELOW_THRESHOLD
             : CP_RAIL_CODE_LOW_ABOVE_THRESHOLD, false};
    bool tied = (bool)(s->tie.rail >= 0 || s->ret >= 0);
    for (size_t i = 0U; i < s->count; ++i) {
        const Contact *receiver = &s->contacts[i];
        if (!has_bit(receiver, ROLE_RECEIVES)) {
            continue;
        }
        if (tied) {
            compare_logic(s, &search, NULL, receiver, high);
        } else {
            compare_drivers(s, &search, i, high);
        }
    }
    conclude(s, &search, count_roles(s).receivers > 0U
                             ? CP_RAIL_CODE_NO_DRIVER
                             : CP_RAIL_CODE_NO_RECEIVER);
}

/* Limits of the inputs */

/* The highest level that a contact can give. Without a stated maximum, a
 * driver reaches its supply. */
static bool highest_level(const Signal *s, CpRailTrace *trace, const Contact *c,
                          Level *out)
{
    CpRailValue value;
    if (c->role == CP_RAIL_PULL_UP) {
        return pulled_level(s, trace, c, true, out);
    }
    if (!cp_rail_number(s->eval, trace, c->port, CP_RAIL_VOH, s->point,
                        CP_RAIL_NEED_LOW, &value)) {
        return false;
    }
    if (value.has_high || c->supply.rail < 0) {
        return read_level(s, trace, c, CP_RAIL_VOH, true, out);
    }
    trace->assumptions |= (unsigned)CP_RAIL_ASSUME_DRIVEN_TO_SUPPLY;
    *out = (Level){c->supply.rail, (int64_t)RATIO_ONE, 0};
    return use_rail(s, trace, c->supply.rail);
}

/* With unpowered, the supply of the receiver is 0 V. */
static void compare_limit(const Signal *s, Search *search, const Contact *driver,
                          const Contact *receiver, bool unpowered)
{
    CpRailTrace *trace = &search->result->trace;
    Pair pair = {{CP_RAIL_NONE, 0, 0}, {CP_RAIL_NONE, 0, 0}, false,
                 CP_DIM_VOLTAGE};
    bool good = false;
    if (unpowered) {
        CpRailValue value;
        good = cp_rail_number(s->eval, trace, receiver->port,
                              CP_RAIL_UNPOWERED_MAX, s->point,
                              CP_RAIL_NEED_HIGH, &value);
        pair.limit.offset = value.high;
    } else {
        good = read_level(s, trace, receiver, CP_RAIL_INPUT_MAX, true,
                          &pair.limit);
    }
    if (driver != NULL) {
        good = (bool)(highest_level(s, trace, driver, &pair.value) && good);
    } else {
        good = (bool)(use_rail(s, trace, s->tie.rail) && good);
        pair.value = (Level){s->tie.rail, (int64_t)RATIO_ONE, 0};
    }
    if (good) {
        consider(s, search, &pair, driver, receiver);
    }
}

/* True when the receiver has power each time that the driver has power. Two
 * supplies outside the model are the same only in the same component. */
static bool powered_together(const Signal *s, const Contact *driver,
                             const Contact *receiver)
{
    const CpCircuitPin *pins = s->eval->facts->graph.pins;
    const Supply *supply = driver == NULL ? &s->tie : &driver->supply;
    if (receiver->supply.domain >= 0) {
        unsigned bit = (unsigned)cp_rail_position(s->eval,
                                                  receiver->supply.domain);
        return (bool)((supply->above & (1U << bit)) != 0U);
    }
    return (bool)(driver != NULL && supply->rail < 0
                  && pins[driver->pin].component_index
                      == pins[receiver->pin].component_index);
}

/* Compare one receiver with the rail of the net and with each driver. */
static void compare_limits(const Signal *s, Search *search, size_t index,
                           bool unpowered)
{
    const Contact *receiver = &s->contacts[index];
    search->found = (bool)(search->found || s->tie.rail >= 0);
    if (s->tie.rail >= 0
        && (!unpowered || !powered_together(s, NULL, receiver))) {
        compare_limit(s, search, NULL, receiver, unpowered);
    }
    for (size_t i = 0U; i < s->count; ++i) {
        const Contact *driver = &s->contacts[i];
        if (i == index || !gives_level(driver, true, false)) {
            continue;
        }
        search->found = true;
        if (!unpowered || !powered_together(s, driver, receiver)) {
            compare_limit(s, search, driver, receiver, unpowered);
        }
    }
}

static void check_limit(const Signal *s, bool unpowered)
{
    CpRailResult *r = begin(s, unpowered ? "back_power" : "input_limit",
                            s->point);
    if (r == NULL) {
        return;
    }
    Search search = {r, {false, {0, 0}, 0}, false,
        unpowered ? CP_RAIL_CODE_BACK_POWER : CP_RAIL_CODE_INPUT_ABOVE_LIMIT,
        false};
    for (size_t i = 0U; i < s->count; ++i) {
        if (s->contacts[i].role != CP_RAIL_PULL_UP) {
            compare_limits(s, &search, i, unpowered);
        }
    }
    conclude(s, &search, unpowered ? CP_RAIL_CODE_SAME_DOMAIN
                                   : CP_RAIL_CODE_NO_DRIVER);
}

/* Nets */

static void check_cases(Signal *s)
{
    for (int point = 0; point < CP_OPERATING_COUNT; ++point) {
        if (!cp_rail_case_used(s->eval, point)) {
            continue;
        }
        s->point = point;
        if (s->ret < 0) {
            check_logic(s, true);
        }
        if (s->tie.rail < 0) {
            check_logic(s, false);
        }
        if (s->ret < 0) {
            check_limit(s, false);
            check_limit(s, true);
        }
    }
}

/* True when a fitted pin of the net has a port. With drivers, true when a pin
 * gives a level to a rail or a return. */
static bool has_pin(const CpRailFacts *f, size_t net, bool drivers) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < (size_t)f->graph.nets[net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, net, i);
        if (pin >= 0
            && (drivers ? drives_tied(f, pin)
                        : f->pins[pin].port >= 0
                            && f->components[f->graph.pins[pin].component_index]
                                   .fitted)) {
            return true;
        }
    }
    return false;
}

static void check_net(const CpRailEval *e, size_t index)
{
    const CpRailFacts *f = e->facts;
    const CpRailNet *net = &f->nets[index];
    bool tied = (bool)(net->rail >= 0 || net->ret >= 0);
    bool ported = (bool)(net->interface >= 0 || has_pin(f, index, false));
    Signal signal;
    if (!ported && !(tied && has_pin(f, index, true))) {
        return;
    }
    cp_zero_bytes(&signal, sizeof signal);
    signal.eval = e;
    signal.net = index;
    collect(&signal);
    if (tied) {
        check_tied(&signal);
    } else {
        check_drive(&signal);
    }
    if (ported) {
        check_cases(&signal);
    }
}

void cp_rail_check_signals(const CpRailEval *e)
{
    for (size_t i = 0U; i < e->facts->graph.net_count; ++i) {
        check_net(e, i);
    }
}
