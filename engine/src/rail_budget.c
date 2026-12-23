#include "rail_eval.h"
#include "text.h"

/* The current of each rail and return against its capacity, and the voltage of
 * each rail against the supply range of each load and source. */

typedef struct {
    const CpRailEval *eval;
    int index; /* The declaration. */
    int point;
    int mode;
} Item;

static const CpRailFigures *figures_of(const Item *item, int rail)
{
    int position = cp_rail_position(item->eval, rail);
    return &item->eval->check->figures[position < 0 ? 0 : position][item->point];
}

static int return_of(const CpRailFacts *f, const CpRailDeclaration *rail)
{
    int net = cp_circuit_find_net(&f->graph, rail->other);
    return net < 0 ? CP_RAIL_NONE : f->nets[net].ret;
}

/* Rails */

static void check_rail(const Item *item)
{
    const CpRailEval *e = item->eval;
    const CpRailFacts *f = e->facts;
    const CpRailKey key = {"rail", f->model.items[item->index].id, "",
                           item->point, item->mode};
    CpRailResult *r = cp_rail_begin(e, &key);
    if (r == NULL) {
        return;
    }
    const CpRailDeclaration *rail = cp_rail_read(e, &r->trace, item->index);
    int net = cp_circuit_find_net(&f->graph, rail->id);
    const CpRailFigure *demand =
        &figures_of(item, item->index)->demand[item->mode];
    CpRailValue capacity;
    r->requirements = item->index;
    cp_rail_place_net(rail->id, &r->limiting);
    if (return_of(f, rail) < 0) {
        cp_rail_block(&r->trace, CP_RAIL_CODE_UNDECLARED_RETURN, rail->other);
    }
    cp_rail_merge(&r->trace, &demand->trace);
    int source = cp_rail_source_of(e, &r->trace, net);
    if (source < 0) {
        cp_rail_finish(r, CP_RAIL_CODE_NONE);
        return;
    }
    const CpRailDeclaration *d = cp_rail_read(e, &r->trace, source);
    cp_rail_place_pin(f, cp_rail_first_pin(f, source, &d->pins, 0U),
                      &r->limiting);
    r->counterpart = demand->place;
    if (!cp_rail_number(e, &r->trace, source, (CpRailSlot)item->mode,
                        item->point, CP_RAIL_NEED_LOW, &capacity)) {
        cp_rail_finish(r, CP_RAIL_CODE_NONE);
        return;
    }
    const int64_t pair[2] = {demand->high, capacity.low};
    cp_rail_compare(r, pair, false, CP_DIM_CURRENT, CP_RAIL_CODE_OVER_CAPACITY);
}

/* Returns */

/* True when the current of the rail comes into this return from outside: the
 * source is external, or it has its input on a rail with another return. */
static bool enters_return(const Item *item, CpRailTrace *trace, int source, // NOLINT(bugprone-easily-swappable-parameters)
                          int ret)
{
    const CpRailFacts *f = item->eval->facts;
    const CpRailDeclaration *d = cp_rail_read(item->eval, trace, source);
    if (d->choice == (unsigned)CP_RAIL_EXTERNAL) {
        return true;
    }
    int rail = cp_rail_of_pin(f, cp_rail_first_pin(f, source, &d->inputs, 0U));
    if (rail < 0) {
        return true;
    }
    cp_rail_mark(item->eval, trace, CP_RAIL_INPUT_DECLARATION, (size_t)rail);
    return (bool)(return_of(f, &f->model.items[rail]) != ret);
}

static void sum_return(const Item *item, CpRailResult *r, int64_t *sum)
{
    const CpRailFacts *f = item->eval->facts;
    int64_t largest = -1;
    for (size_t i = 0U; i < f->model.count; ++i) {
        const CpRailDeclaration *rail = &f->model.items[i];
        if (rail->kind != CP_RAIL_DECL_RAIL
            || return_of(f, rail) != item->index) {
            continue;
        }
        (void)cp_rail_read(item->eval, &r->trace, (int)i);
        int net = cp_circuit_find_net(&f->graph, rail->id);
        int source = cp_rail_source_of(item->eval, &r->trace, net);
        if (source < 0 || !enters_return(item, &r->trace, source, item->index)) {
            continue;
        }
        const CpRailFigure *demand =
            &figures_of(item, (int)i)->demand[item->mode];
        cp_rail_merge(&r->trace, &demand->trace);
        if (!cp_rail_add(*sum, demand->high, sum)) {
            cp_rail_block(&r->trace, CP_RAIL_CODE_OVERFLOW, r->id);
        }
        if (demand->high > largest) {
            largest = demand->high;
            cp_rail_place_pin(f, cp_rail_first_pin(f, source,
                &f->model.items[source].pins, 0U), &r->counterpart);
        }
    }
    if (largest < 0) {
        cp_rail_block(&r->trace, CP_RAIL_CODE_NO_RETURN_CURRENT, r->id);
    }
}

static void check_return(const Item *item)
{
    const CpRailEval *e = item->eval;
    const CpRailKey key = {"return", e->facts->model.items[item->index].id, "",
                           item->point, item->mode};
    CpRailResult *r = cp_rail_begin(e, &key);
    if (r == NULL) {
        return;
    }
    int64_t sum = 0;
    CpRailValue capacity;
    const CpRailDeclaration *d = cp_rail_read(e, &r->trace, item->index);
    cp_rail_place_net(d->id, &r->limiting);
    r->trace.assumptions |= (unsigned)CP_RAIL_ASSUME_RETURN_PATH;
    if (item->mode == (int)CP_RAIL_PEAK) {
        r->trace.assumptions |= (unsigned)CP_RAIL_ASSUME_PEAKS_COINCIDE;
    }
    sum_return(item, r, &sum);
    if (!cp_rail_number(e, &r->trace, item->index, (CpRailSlot)item->mode,
                        item->point, CP_RAIL_NEED_LOW, &capacity)) {
        cp_rail_finish(r, CP_RAIL_CODE_NONE);
        return;
    }
    const int64_t pair[2] = {sum, capacity.low};
    cp_rail_compare(r, pair, false, CP_DIM_CURRENT, CP_RAIL_CODE_OVER_CAPACITY);
}

/* Supply ranges */

/* Compare a voltage range with a permitted range, and keep the side with the
 * smaller margin. */
static void compare_supply(CpRailResult *r, const CpRailFigure *voltage,
                           const CpRailValue *range)
{
    int64_t low = 0;
    int64_t high = 0;
    if (!cp_rail_subtract(voltage->low, range->low, &low)
        || !cp_rail_subtract(range->high, voltage->high, &high)) {
        cp_rail_block(&r->trace, CP_RAIL_CODE_OVERFLOW, r->id);
    }
    bool minimum = (bool)(low <= high);
    const int64_t pair[2] = {minimum ? voltage->low : voltage->high,
                             minimum ? range->low : range->high};
    cp_rail_compare(r, pair, minimum, CP_DIM_VOLTAGE,
                    minimum ? CP_RAIL_CODE_SUPPLY_LOW
                            : CP_RAIL_CODE_SUPPLY_HIGH);
}

static void check_supply(const Item *item, const CpRailSpan *pins,
                         size_t component)
{
    const CpRailEval *e = item->eval;
    const CpRailFacts *f = e->facts;
    const CpRailDeclaration *d = &f->model.items[item->index];
    const char *name = cp_rail_name(f, &d->components, component);
    const CpRailKey key = {"supply", d->id, name, item->point, CP_RAIL_NONE};
    if (!f->components[cp_rail_component(f, name)].fitted) {
        return;
    }
    CpRailResult *r = cp_rail_begin(e, &key);
    if (r == NULL) {
        return;
    }
    CpRailValue range;
    int pin = cp_rail_first_pin(f, item->index, pins, component);
    int rail = cp_rail_of_pin(f, pin);
    (void)cp_rail_read(e, &r->trace, item->index);
    cp_rail_place_pin(f, pin, &r->limiting);
    if (rail < 0) {
        cp_rail_block_input(e, &r->trace, CP_RAIL_CODE_NOT_ON_RAIL,
                            CP_RAIL_INPUT_DECLARATION, (size_t)item->index);
    } else {
        const CpRailFigure *voltage = &figures_of(item, rail)->voltage;
        cp_rail_merge(&r->trace, &voltage->trace);
        if (d->kind == CP_RAIL_DECL_SOURCE
            && d->choice == (unsigned)CP_RAIL_SWITCHING
            && !cp_rail_states_any(e, item->index, CP_RAIL_DROPOUT)) {
            r->trace.assumptions |= (unsigned)CP_RAIL_ASSUME_NO_DROPOUT;
        }
        if (cp_rail_number(e, &r->trace, item->index, CP_RAIL_SUPPLY,
                           item->point, CP_RAIL_NEED_BOTH, &range)) {
            compare_supply(r, voltage, &range);
            return;
        }
    }
    cp_rail_finish(r, CP_RAIL_CODE_NONE);
}

/* The voltage across a regulator against its dropout voltage. */
static void check_dropout(const Item *item)
{
    const CpRailEval *e = item->eval;
    const CpRailFacts *f = e->facts;
    const CpRailDeclaration *d = &f->model.items[item->index];
    const CpRailKey key = {"dropout", d->id, "", item->point, CP_RAIL_NONE};
    if (!f->components[cp_rail_component(
            f, cp_rail_name(f, &d->components, 0U))].fitted) {
        return;
    }
    CpRailResult *r = cp_rail_begin(e, &key);
    if (r == NULL) {
        return;
    }
    CpRailValue dropout;
    int output_pin = cp_rail_first_pin(f, item->index, &d->pins, 0U);
    int input = cp_rail_of_pin(f, cp_rail_first_pin(f, item->index, &d->inputs,
                                                    0U));
    int output = cp_rail_of_pin(f, output_pin);
    int64_t across = 0;
    (void)cp_rail_read(e, &r->trace, item->index);
    cp_rail_place_pin(f, output_pin, &r->limiting);
    bool good = cp_rail_number(e, &r->trace, item->index, CP_RAIL_DROPOUT,
                               item->point, CP_RAIL_NEED_HIGH, &dropout);
    if (input < 0 || output < 0) {
        cp_rail_block_input(e, &r->trace, CP_RAIL_CODE_NOT_ON_RAIL,
                            CP_RAIL_INPUT_DECLARATION, (size_t)item->index);
        good = false;
    } else {
        const CpRailFigure *in = &figures_of(item, input)->voltage;
        const CpRailFigure *out = &figures_of(item, output)->voltage;
        cp_rail_merge(&r->trace, &in->trace);
        cp_rail_merge(&r->trace, &out->trace);
        if (!cp_rail_subtract(in->low, out->high, &across)) {
            cp_rail_block(&r->trace, CP_RAIL_CODE_OVERFLOW, r->id);
        }
    }
    if (!good) {
        cp_rail_finish(r, CP_RAIL_CODE_NONE);
        return;
    }
    const int64_t pair[2] = {across, dropout.high};
    cp_rail_compare(r, pair, true, CP_DIM_VOLTAGE, CP_RAIL_CODE_DROPOUT);
}

static void check_source(const Item *item)
{
    const CpRailDeclaration *d = &item->eval->facts->model.items[item->index];
    if (d->choice == (unsigned)CP_RAIL_EXTERNAL
        || (d->choice == (unsigned)CP_RAIL_PASS
            && !cp_rail_states_any(item->eval, item->index, CP_RAIL_SUPPLY))) {
        return;
    }
    check_supply(item, &d->inputs, 0U);
    if (d->choice == (unsigned)CP_RAIL_LINEAR
        || (d->choice == (unsigned)CP_RAIL_SWITCHING
            && cp_rail_states_any(item->eval, item->index,
                                  CP_RAIL_DROPOUT))) {
        check_dropout(item);
    }
}

static void check_modes(Item *item, bool rail)
{
    for (int mode = 0; mode < CP_RAIL_MODE_COUNT; ++mode) {
        item->mode = mode;
        if (rail) {
            check_rail(item);
        } else {
            check_return(item);
        }
    }
}

static void check_item(const CpRailEval *e, size_t index, int point)
{
    Item copy = {e, (int)index, point, 0};
    Item *item = &copy;
    const CpRailDeclaration *d = &e->facts->model.items[index];
    if (!cp_rail_case_used(e, point)) {
        return;
    }
    if (d->kind == CP_RAIL_DECL_RAIL || d->kind == CP_RAIL_DECL_RETURN) {
        check_modes(item, (bool)(d->kind == CP_RAIL_DECL_RAIL));
    } else if (d->kind == CP_RAIL_DECL_SOURCE) {
        check_source(item);
    } else if (d->kind == CP_RAIL_DECL_LOAD
               && (d->reason[0] == '\0'
                   || cp_rail_states_any(e, item->index, CP_RAIL_SUPPLY))) {
        for (size_t i = 0U; i < d->components.count; ++i) {
            check_supply(item, &d->pins, i);
        }
    }
}

void cp_rail_check_budgets(const CpRailEval *e)
{
    for (size_t i = 0U; i < e->facts->model.count; ++i) {
        for (int point = 0; point < CP_OPERATING_COUNT; ++point) {
            check_item(e, i, point);
        }
    }
}
