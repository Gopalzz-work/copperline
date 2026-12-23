#include "stress_eval.h"
#include "text.h"

/* The voltage, the current, the loss and the temperature of each part against
 * the limit of its manufacturer curve and of the project policy. */

enum { MICRO = 1000000 };

static const int64_t unit_one = INT64_C(1000000000000);

static CpStressSlot slot_of(CpStressSlot first, CpStressQuantityKind quantity)
{
    return (CpStressSlot)((unsigned)first + (unsigned)quantity);
}

static const CpStressDeclaration *declaration(const CpStressItem *item)
{
    return &item->eval->facts->model.items[item->declaration];
}

/* Applied values */

static bool stated_value(const CpStressItem *item, CpStressTrace *trace,
                         CpStressQuantityKind quantity, int64_t *out)
{
    CpStressRange range = {0, 0};
    int at = CP_STRESS_NONE;
    const CpStressAsk ask = {item->declaration,
        slot_of(CP_STRESS_SLOT_APPLIED, quantity), item->point,
        CP_RAIL_NEED_HIGH};
    bool good = cp_stress_number(item->eval, trace, &ask, &range, &at);
    *out = range.high;
    return good;
}

/* The voltage of the first pin less that of the second. The two nets are
 * independent. */
static bool pin_range(const CpStressItem *item, CpStressTrace *trace,
                      CpStressRange *out)
{
    const CpStressQuantity *q =
        &declaration(item)->quantities[CP_STRESS_VOLTAGE];
    CpStressRange ends[2] = {{0, 0}, {0, 0}};
    bool good = true;
    int nets[2] = {CP_STRESS_NONE, CP_STRESS_NONE};
    *out = (CpStressRange){0, 0};
    for (size_t i = 0U; i < 2U; ++i) {
        nets[i] = cp_stress_net_of(item->eval, item->component, q->pins[i]);
        good = (bool)(cp_stress_net_range(item->eval, trace, nets[i],
                                          item->point, &ends[i]) && good);
    }
    if (!good || nets[0] == nets[1]) {
        return good;
    }
    if (!cp_rail_subtract(ends[0].high, ends[1].low, &out->high)
        || !cp_rail_subtract(ends[0].low, ends[1].high, &out->low)) {
        cp_stress_block(trace, CP_STRESS_CODE_OVERFLOW,
                        cp_stress_component_id(item->eval, item->component));
        return false;
    }
    return true;
}

/* The larger distance from zero. The range is inside +/-INT64_MAX. */
static bool pin_voltage(const CpStressItem *item, CpStressTrace *trace,
                        int64_t *out)
{
    CpStressRange range = {0, 0};
    int64_t down = 0;
    bool good = pin_range(item, trace, &range);
    good = (bool)(cp_rail_subtract(0, range.low, &down) && good);
    *out = range.high > down ? range.high : down;
    return good;
}

static int source_index(const CpStressItem *item, const CpStressQuantity *q)
{
    return cp_rail_find(&item->eval->rails.facts->model, CP_RAIL_DECL_SOURCE,
                        q->source);
}

/* Read one number of a rail source. */
static bool source_number(const CpStressItem *item, CpStressTrace *trace,
                          int source, CpRailSlot slot, CpRailNeed need, // NOLINT(bugprone-easily-swappable-parameters)
                          CpRailValue *out)
{
    CpRailTrace used;
    cp_zero_bytes(&used, sizeof used);
    (void)cp_rail_read(&item->eval->rails, &used, source);
    bool good = cp_rail_number(&item->eval->rails, &used, source, slot,
                               item->point, need, out);
    cp_stress_merge_rail(trace, &used);
    return good;
}

/* current * drop, or current * (highest input - lowest output). */
static bool series_loss(const CpStressItem *item, CpStressTrace *trace,
                        int source, bool regulated, int64_t current,
                        int64_t *out)
{
    CpRailValue drop = {0, 0, false, false, false, 0};
    CpStressRange input = {0, 0};
    CpStressRange output = {0, 0};
    int64_t across = 0;
    if (!regulated) {
        bool good = source_number(item, trace, source, CP_RAIL_DROP,
                                  CP_RAIL_NEED_HIGH, &drop);
        return (bool)(good && cp_stress_power_vi(drop.high, current, out));
    }
    bool good = cp_stress_source_range(item->eval, trace, source, true,
                                       item->point, &input);
    good = (bool)(cp_stress_source_range(item->eval, trace, source, false,
                                         item->point, &output) && good);
    return (bool)(good && cp_rail_subtract(input.high, output.low, &across)
                  && cp_stress_power_vi(across, current, out));
}

/* highest output power * (1 - lowest efficiency) / lowest efficiency */
static bool switching_loss(const CpStressItem *item, CpStressTrace *trace,
                           int source, int64_t current, int64_t *out) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpRailValue efficiency;
    CpStressRange output = {0, 0};
    int64_t power = 0;
    bool good = source_number(item, trace, source, CP_RAIL_EFFICIENCY,
                              CP_RAIL_NEED_LOW, &efficiency);
    good = (bool)(cp_stress_source_range(item->eval, trace, source, false,
                                         item->point, &output) && good);
    return (bool)(good && cp_stress_power_vi(output.high, current, &power)
                  && cp_rail_scale(power, (int64_t)MICRO - efficiency.low,
                                   efficiency.low, CP_ROUND_UP, out));
}

/* The current that the source takes for itself, at the highest input. */
static bool own_loss(const CpStressItem *item, CpStressTrace *trace,
                     int source, int64_t *out)
{
    CpRailValue quiescent;
    CpStressRange input = {0, 0};
    bool good = source_number(item, trace, source, CP_RAIL_QUIESCENT,
                              CP_RAIL_NEED_HIGH, &quiescent);
    good = (bool)(cp_stress_source_range(item->eval, trace, source, true,
                                         item->point, &input) && good);
    return (bool)(good && cp_stress_power_vi(input.high, quiescent.high, out));
}

/* The loss of a rail source. An external source has its loss outside. */
static bool source_loss(const CpStressItem *item, CpStressTrace *trace,
                        const CpStressQuantity *q, int64_t *out)
{
    int source = source_index(item, q);
    unsigned kind =
        item->eval->rails.facts->model.items[source].choice;
    int64_t current = 0;
    int64_t main_loss = 0;
    int64_t own = 0;
    if (kind == (unsigned)CP_RAIL_EXTERNAL) {
        cp_stress_block(trace, CP_STRESS_CODE_NO_EFFECT_MODEL, q->source);
        return false;
    }
    bool good = cp_stress_demand(item->eval, trace, source, item->point,
                                 q->mode, &current);
    if (kind == (unsigned)CP_RAIL_SWITCHING) {
        good = (bool)(switching_loss(item, trace, source, current, &main_loss)
                      && good);
    } else {
        good = (bool)(series_loss(item, trace, source,
                          (bool)(kind == (unsigned)CP_RAIL_LINEAR), current,
                          &main_loss) && good);
    }
    if (kind != (unsigned)CP_RAIL_PASS) {
        good = (bool)(own_loss(item, trace, source, &own) && good);
    }
    return (bool)(good && cp_rail_add(main_loss, own, out));
}

/* A part with more than one source has one value for each quantity, so a value
 * of one source is not complete. */
static bool only_source(const CpStressItem *item, CpStressTrace *trace,
                        const CpStressQuantity *q)
{
    const CpRailFacts *f = item->eval->rails.facts;
    int used = source_index(item, q);
    bool good = true;
    for (size_t i = 0U; i < f->model.count; ++i) {
        const CpRailDeclaration *d = &f->model.items[i];
        if (d->kind == CP_RAIL_DECL_SOURCE && (int)i != used
            && cp_rail_component(f, cp_rail_name(f, &d->components, 0U))
                == item->component) {
            cp_stress_block(trace, CP_STRESS_CODE_OTHER_SOURCE, d->id);
            good = false;
        }
    }
    return good;
}

static bool source_value(const CpStressItem *item, CpStressTrace *trace,
                         CpStressQuantityKind quantity, int64_t *out)
{
    const CpStressQuantity *q = &declaration(item)->quantities[quantity];
    bool good = only_source(item, trace, q);
    bool read = quantity == CP_STRESS_CURRENT
        ? cp_stress_demand(item->eval, trace, source_index(item, q),
                           item->point, q->mode, out)
        : source_loss(item, trace, q, out);
    return (bool)(read && good);
}

static bool simple_value(const CpStressItem *item, CpStressTrace *trace,
                         CpStressQuantityKind quantity, int64_t *out)
{
    const CpStressQuantity *q = &declaration(item)->quantities[quantity];
    if (!q->stated || q->excluded) {
        cp_stress_block(trace, CP_STRESS_CODE_NOT_STATED,
                        cp_stress_quantity_name(quantity));
        return false;
    }
    switch (q->method) {
    case CP_STRESS_FROM_NUMBER:
        return stated_value(item, trace, quantity, out);
    case CP_STRESS_FROM_PINS:
        return pin_voltage(item, trace, out);
    case CP_STRESS_FROM_SOURCE:
        return source_value(item, trace, quantity, out);
    case CP_STRESS_FROM_NOTHING:
    case CP_STRESS_FROM_VOLTAGE:
    case CP_STRESS_FROM_CURRENT:
    case CP_STRESS_FROM_PRODUCT:
    default:
        return false;
    }
}

/* The loss of a resistor or of a part with one voltage and one current. */
static bool product_loss(const CpStressItem *item, CpStressTrace *trace,
                         CpStressMethod method, int64_t *out)
{
    CpStressRange resistance = {0, 0};
    int64_t voltage = 0;
    int64_t current = 0;
    bool good = true;
    if (method != CP_STRESS_FROM_CURRENT) {
        good = simple_value(item, trace, CP_STRESS_VOLTAGE, &voltage);
    }
    if (method != CP_STRESS_FROM_VOLTAGE) {
        good = (bool)(simple_value(item, trace, CP_STRESS_CURRENT, &current)
                      && good);
    }
    if (method != CP_STRESS_FROM_PRODUCT) {
        good = (bool)(cp_stress_resistance(item->eval, trace, item->component,
                                           item->point, &resistance) && good);
    }
    if (!good) {
        return false;
    }
    if (method == CP_STRESS_FROM_VOLTAGE) {
        return cp_stress_power_v2r(voltage, resistance.low, out);
    }
    return method == CP_STRESS_FROM_CURRENT
        ? cp_stress_power_i2r(current, resistance.high, out)
        : cp_stress_power_vi(voltage, current, out);
}

static bool applied_value(const CpStressItem *item, CpStressTrace *trace,
                          CpStressQuantityKind quantity, int64_t *out)
{
    CpStressMethod method = declaration(item)->quantities[quantity].method;
    bool product = (bool)(method == CP_STRESS_FROM_VOLTAGE
                          || method == CP_STRESS_FROM_CURRENT
                          || method == CP_STRESS_FROM_PRODUCT);
    size_t before = trace->blocker_count;
    bool good = product ? product_loss(item, trace, method, out)
                        : simple_value(item, trace, quantity, out);
    if (!good && trace->blocker_count == before) {
        cp_stress_block(trace, CP_STRESS_CODE_OVERFLOW,
                        cp_stress_component_id(item->eval, item->component));
    }
    return good;
}

/* Limits */

/* The policy of a quantity, or NULL with a blocker. */
static const CpStressDeclaration *policy_of(const CpStressItem *item,
                                            CpStressResult *r,
                                            CpStressQuantityKind quantity)
{
    const CpStressModel *m = &item->eval->facts->model;
    const CpStressQuantity *q = &declaration(item)->quantities[quantity];
    if (q->policy[0] == '\0') {
        cp_stress_block(&r->trace, CP_STRESS_CODE_MISSING_POLICY, r->id);
        return NULL;
    }
    r->policy = cp_stress_find(m, CP_STRESS_DECL_POLICY, q->policy);
    return cp_stress_read(item->eval, &r->trace, r->policy);
}

/* The number of the limit. An absolute maximum needs a policy that reduces
 * it. */
static bool rated_limit(const CpStressItem *item, CpStressResult *r,
                        const CpStressAsk *ask, bool reduced,
                        CpStressRange *out)
{
    bool good = cp_stress_number(item->eval, &r->trace, ask, out, &r->number);
    if (good && !reduced
        && item->eval->facts->model.numbers[r->number].absolute) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_ABSOLUTE_ONLY, r->id);
        return false;
    }
    return good;
}

/* The smallest value of the curve between the ambient temperatures. */
static bool curve_limit(const CpStressItem *item, CpStressResult *r,
                        CpStressSlot slot, int64_t *out)
{
    const CpStressModel *m = &item->eval->facts->model;
    CpStressRange ambient = {0, 0};
    CpStressRange unused = {0, 0};
    const CpStressAsk ask = {item->declaration, slot, item->point,
                             CP_RAIL_NEED_HIGH};
    bool good = cp_stress_number(item->eval, &r->trace, &ask, &unused,
                                 &r->curve);
    good = (bool)(cp_stress_ambient(item->eval, &r->trace, item->point,
                                    &ambient) && good);
    if (!good) {
        return false;
    }
    const CpRailSpan *span = &m->numbers[r->curve].points;
    if (!cp_stress_curve_limit(&m->points[span->start], span->count, &ambient,
                               out)) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_OUTSIDE_CURVE, r->id);
        return false;
    }
    return true;
}

/* The highest point of a curve is the limit without the temperature. */
static int64_t curve_top(const CpStressModel *m, int curve)
{
    const CpRailSpan *span = &m->numbers[curve].points;
    int64_t top = 0;
    for (size_t i = 0U; i < span->count; ++i) {
        int64_t limit = m->points[span->start + i].limit;
        top = limit > top ? limit : top;
    }
    return top;
}

/* The limit after the policy, rounded to zero. */
static bool reduce(CpStressResult *r, const CpStressDeclaration *policy,
                   int64_t limit, int64_t *out)
{
    if (limit < 0) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_NEGATIVE_LIMIT, r->id);
        return false;
    }
    return cp_rail_scale(limit, policy->factor, (int64_t)MICRO, CP_ROUND_DOWN,
                         out);
}

/* The limits after the curve and the policy. low is that of a rating with a
 * lowest value of zero or less, and otherwise zero. */
static bool derated_limit(const CpStressItem *item, CpStressResult *r,
                          CpStressQuantityKind quantity, CpStressRange *out)
{
    const CpStressEval *e = item->eval;
    CpStressSlot curve = slot_of(CP_STRESS_SLOT_CURVE, quantity);
    CpStressRange rated = {0, INT64_MAX};
    int64_t least = INT64_MAX;
    const CpStressAsk ask = {item->declaration,
        slot_of(CP_STRESS_SLOT_LIMIT, quantity), item->point,
        CP_RAIL_NEED_HIGH};
    const CpStressDeclaration *policy = policy_of(item, r, quantity);
    bool good = (bool)(policy != NULL);
    bool curved = cp_stress_states(e, item->declaration, curve, item->point);
    bool stated = cp_stress_states(e, item->declaration, ask.slot,
                                   item->point);
    if (!curved && !stated) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_MISSING_LIMIT, r->id);
        return false;
    }
    if (stated) {
        bool reduced = (bool)(policy == NULL
                              || policy->factor < (int64_t)MICRO);
        good = (bool)(rated_limit(item, r, &ask, reduced, &rated) && good);
    }
    if (curved) {
        good = (bool)(curve_limit(item, r, curve, &least) && good);
    }
    if (!good) {
        return false;
    }
    r->has_nominal = true;
    r->nominal = stated ? rated.high : curve_top(&e->facts->model, r->curve);
    int64_t down = 0;
    if (rated.low < 0 && !cp_rail_subtract(0, rated.low, &down)) {
        return false;
    }
    down = down < least ? down : least;
    good = reduce(r, policy, down, &down);
    out->low = -down;
    return (bool)(reduce(r, policy, rated.high < least ? rated.high : least,
                         &out->high) && good);
}

/* The current that the part survives in a short: its rating without a policy,
 * at the highest ambient temperature. */
bool cp_stress_part_current(const CpStressItem *item, CpStressResult *r,
                            int64_t *out)
{
    const CpStressEval *e = item->eval;
    CpStressSlot curve = slot_of(CP_STRESS_SLOT_CURVE, CP_STRESS_CURRENT);
    CpStressRange rated = {0, INT64_MAX};
    int64_t least = INT64_MAX;
    const CpStressAsk ask = {item->declaration,
        slot_of(CP_STRESS_SLOT_LIMIT, CP_STRESS_CURRENT), item->point,
        CP_RAIL_NEED_HIGH};
    bool curved = cp_stress_states(e, item->declaration, curve, item->point);
    bool stated = cp_stress_states(e, item->declaration, ask.slot,
                                   item->point);
    bool good = (bool)(curved || stated);
    if (!good) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_MISSING_LIMIT, r->id);
    }
    (void)cp_stress_read(e, &r->trace, item->declaration);
    if (stated) {
        good = (bool)(rated_limit(item, r, &ask, true, &rated) && good);
    }
    if (curved) {
        good = (bool)(curve_limit(item, r, curve, &least) && good);
    }
    *out = rated.high < least ? rated.high : least;
    if (good && *out < 0) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_NEGATIVE_LIMIT, r->id);
        return false;
    }
    return good;
}

/* Results */

/* A quantity that the declaration does not state or excludes. */
static bool settled(const CpStressItem *item, CpStressResult *r,
                    CpStressQuantityKind quantity)
{
    const CpStressQuantity *q = &declaration(item)->quantities[quantity];
    if (!q->stated) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_NOT_STATED, r->id);
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return true;
    }
    if (q->excluded) {
        if (q->reason[0] == '\0') {
            cp_stress_block(&r->trace, CP_STRESS_CODE_MISSING_REASON, r->id);
        }
        cp_stress_not_applicable(r, CP_STRESS_CODE_NOT_RELEVANT);
        return true;
    }
    return false;
}

/* A thermal resistance and a temperature limit make the loss comparable. */
static bool has_thermal_path(const CpStressItem *item)
{
    return (bool)(cp_stress_states(item->eval, item->declaration,
                                   CP_STRESS_SLOT_THERMAL, item->point)
        && cp_stress_states(item->eval, item->declaration,
               slot_of(CP_STRESS_SLOT_LIMIT, CP_STRESS_TEMPERATURE),
               item->point));
}

static bool has_power_limit(const CpStressItem *item)
{
    return (bool)(cp_stress_states(item->eval, item->declaration,
                                   CP_STRESS_SLOT_CURVE_POWER, item->point)
        || cp_stress_states(item->eval, item->declaration,
                            CP_STRESS_SLOT_LIMIT_POWER, item->point));
}

static CpDimension dimension_of(CpStressQuantityKind quantity)
{
    return cp_stress_slot_dimension(slot_of(CP_STRESS_SLOT_LIMIT, quantity));
}

/* A rating with a lowest value has a sign, so the direction of the voltage
 * between the two pins counts. One number is a highest value. */
static bool has_direction(const CpStressItem *item, const CpStressResult *r)
{
    const CpStressModel *m = &item->eval->facts->model;
    return (bool)(declaration(item)->quantities[CP_STRESS_VOLTAGE].method
                      == CP_STRESS_FROM_PINS
                  && r->number >= 0 && m->numbers[r->number].has_low
                  && m->numbers[r->number].low
                      < m->numbers[r->number].high);
}

static void compare_direction(const CpStressItem *item, CpStressResult *r,
                              const CpStressRange *limit)
{
    CpStressRange value = {0, 0};
    CpStressTrace unused;
    int64_t low = item->eval->facts->model.numbers[r->number].low;
    cp_zero_bytes(&unused, sizeof unused);
    (void)pin_range(item, &unused, &value);
    /* A range above zero, such as that of a supply, has its own lowest value.
     * The policy does not change it. */
    if (low > 0) {
        bool under = (bool)(value.low < low);
        const int64_t pair[2] = {under ? value.low : value.high,
                                 under ? low : limit->high};
        cp_stress_compare(r, pair, under, CP_DIM_VOLTAGE,
                          under ? CP_STRESS_CODE_BELOW_RATING
                          : value.high > r->nominal
                              ? CP_STRESS_CODE_ABOVE_RATING
                              : CP_STRESS_CODE_ABOVE_DERATED);
        r->nominal = under ? low : r->nominal;
        return;
    }
    const CpStressCode reasons[2] = {
        value.low < low ? CP_STRESS_CODE_ABOVE_RATING
                        : CP_STRESS_CODE_ABOVE_DERATED,
        value.high > r->nominal ? CP_STRESS_CODE_ABOVE_RATING
                                : CP_STRESS_CODE_ABOVE_DERATED};
    cp_stress_compare_range(r, &value, limit, CP_DIM_VOLTAGE, reasons);
    r->nominal = r->limit_is_minimum ? low : r->nominal;
}

/* A loss below a nominal rating is not a pass when nothing says how the rating
 * changes with the temperature. */
static void check_limit(const CpStressItem *item, CpStressResult *r,
                        CpStressQuantityKind quantity)
{
    int64_t value = 0;
    CpStressRange limit = {0, 0};
    /* A part with a thermal path often has no power rating. */
    if (quantity == CP_STRESS_POWER && !has_power_limit(item)
        && has_thermal_path(item)) {
        cp_stress_not_applicable(r, CP_STRESS_CODE_THERMAL_ONLY);
        return;
    }
    if (quantity == CP_STRESS_POWER && !has_power_limit(item)) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_THERMAL_DATA, r->id);
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    bool good = applied_value(item, &r->trace, quantity, &value);
    good = (bool)(derated_limit(item, r, quantity, &limit) && good);
    if (!good) {
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    if (quantity == CP_STRESS_POWER && value <= limit.high && r->curve < 0
        && !has_thermal_path(item)) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_THERMAL_DATA, r->id);
    }
    if (quantity == CP_STRESS_VOLTAGE && has_direction(item, r)) {
        compare_direction(item, r, &limit);
        return;
    }
    const int64_t pair[2] = {value, limit.high};
    cp_stress_compare(r, pair, false, dimension_of(quantity),
                      value > r->nominal ? CP_STRESS_CODE_ABOVE_RATING
                                         : CP_STRESS_CODE_ABOVE_DERATED);
}

/* ambient + loss * thermal resistance. The lowest temperature is that of the
 * ambient, without a loss. */
static bool part_temperature(const CpStressItem *item, CpStressResult *r,
                             CpStressRange *out)
{
    const CpStressEval *e = item->eval;
    const CpStressQuantity *power =
        &declaration(item)->quantities[CP_STRESS_POWER];
    bool thermal = cp_stress_states(e, item->declaration,
                                    CP_STRESS_SLOT_THERMAL, item->point);
    bool good = cp_stress_ambient(e, &r->trace, item->point, out);
    if (!thermal) {
        bool curve = cp_stress_states(e, item->declaration,
            slot_of(CP_STRESS_SLOT_CURVE, CP_STRESS_POWER), item->point);
        if (!power->stated || (!power->excluded && !curve)) {
            cp_stress_block(&r->trace, CP_STRESS_CODE_THERMAL_DATA, r->id);
            return false;
        }
        return good;
    }
    CpStressRange resistance = {0, 0};
    int at = CP_STRESS_NONE;
    int64_t loss = 0;
    int64_t rise = 0;
    const CpStressAsk ask = {item->declaration, CP_STRESS_SLOT_THERMAL,
                             item->point, CP_RAIL_NEED_HIGH};
    r->trace.assumptions |= (unsigned)CP_STRESS_ASSUME_THERMAL_BOARD;
    good = (bool)(cp_stress_number(e, &r->trace, &ask, &resistance, &at)
                  && good);
    good = (bool)(applied_value(item, &r->trace, CP_STRESS_POWER, &loss)
                  && good);
    if (good && (!cp_rail_scale(loss, resistance.high, unit_one, CP_ROUND_UP,
                                &rise)
                 || !cp_rail_add(out->high, rise, &out->high))) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_OVERFLOW, r->id);
        return false;
    }
    return good;
}

static void check_temperature(const CpStressItem *item, CpStressResult *r)
{
    static const CpStressCode reasons[2] = {CP_STRESS_CODE_TOO_COLD,
                                            CP_STRESS_CODE_TOO_HOT};
    CpStressRange value = {0, 0};
    CpStressRange limit = {0, 0};
    const CpStressAsk ask = {item->declaration,
        slot_of(CP_STRESS_SLOT_LIMIT, CP_STRESS_TEMPERATURE), item->point,
        CP_RAIL_NEED_BOTH};
    bool good = part_temperature(item, r, &value);
    const CpStressDeclaration *policy =
        policy_of(item, r, CP_STRESS_TEMPERATURE);
    good = (bool)(rated_limit(item, r, &ask,
                              (bool)(policy == NULL || policy->margin > 0),
                              &limit) && good && policy != NULL);
    if (good) {
        r->has_nominal = true;
        r->nominal = limit.high;
        good = cp_rail_subtract(limit.high, policy->margin, &limit.high);
    }
    if (!good) {
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    /* The high side has the loss, so its margin is of more use. */
    if (value.low >= limit.low) {
        const int64_t pair[2] = {value.high, limit.high};
        cp_stress_compare(r, pair, false, CP_DIM_TEMPERATURE, reasons[1]);
        return;
    }
    cp_stress_compare_range(r, &value, &limit, CP_DIM_TEMPERATURE, reasons);
}

static void check_quantity(const CpStressItem *item,
                           CpStressQuantityKind quantity)
{
    const CpStressEval *e = item->eval;
    const char *component = cp_stress_component_id(e, item->component);
    const CpStressKey key = {cp_stress_quantity_name(quantity),
        declaration(item)->id, component, "", item->point};
    CpStressResult *r = cp_stress_begin(e, &key);
    if (r == NULL) {
        return;
    }
    (void)cp_stress_read(e, &r->trace, item->declaration);
    (void)cp_copy(r->limiting.component, sizeof r->limiting.component,
                  component);
    if (settled(item, r, quantity)) {
        return;
    }
    if (quantity == CP_STRESS_TEMPERATURE) {
        check_temperature(item, r);
    } else {
        check_limit(item, r, quantity);
    }
}

static void check_component(const CpStressEval *e, int declaration_index, // NOLINT(bugprone-easily-swappable-parameters)
                            int component)
{
    if (!cp_stress_fitted(e, component)) {
        return;
    }
    for (int point = 0; point < CP_OPERATING_COUNT; ++point) {
        const CpStressItem item = {e, declaration_index, component, point};
        if (!cp_stress_case_used(e, point)) {
            continue;
        }
        for (int i = 0; i < CP_STRESS_QUANTITY_COUNT; ++i) {
            check_quantity(&item, (CpStressQuantityKind)i);
        }
    }
}

void cp_stress_check_parts(const CpStressEval *e)
{
    const CpStressModel *m = &e->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        for (size_t k = 0U; d->kind == CP_STRESS_DECL_PART
                            && k < d->components.count; ++k) {
            check_component(e, (int)i, cp_stress_component(e, d, k));
        }
    }
}
