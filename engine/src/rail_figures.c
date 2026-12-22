#include "rail_eval.h"
#include "text.h"

/* The voltage of each rail and the current that its loads take. A source can
 * have its input on another rail, so each pass calculates the rails for which
 * the other rail is known. There are never more passes than rails, and what
 * remains then is a cycle. */

enum { RATIO_ONE = 1000000 };

bool cp_rail_case_used(const CpRailEval *e, int point)
{
    return (bool)((e->facts->model.cases & (1U << (unsigned)point)) != 0U);
}

int cp_rail_first_pin(const CpRailFacts *facts, int declaration,
                      const CpRailSpan *pins, size_t component)
{
    const CpRailDeclaration *d = &facts->model.items[declaration];
    int at = cp_rail_component(facts,
                               cp_rail_name(facts, &d->components, component));
    int first = CP_RAIL_NONE;
    for (size_t i = 0U; i < pins->count; ++i) {
        int pin = cp_rail_pin(facts, at, cp_rail_name(facts, pins, i));
        if (pin >= 0 && facts->graph.pins[pin].net_index >= 0) {
            return pin;
        }
        first = first < 0 ? pin : first;
    }
    return first;
}

static bool pin_fitted(const CpRailFacts *f, int pin)
{
    return f->components[f->graph.pins[pin].component_index].fitted;
}

int cp_rail_source_of(const CpRailEval *e, CpRailTrace *trace, int net)
{
    const CpRailFacts *f = e->facts;
    int source = CP_RAIL_NONE;
    (void)cp_rail_read_net(e, trace, net);
    for (size_t i = 0U; i < (size_t)f->graph.nets[net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, (size_t)net, i);
        if (pin < 0 || f->pins[pin].use != CP_RAIL_USE_OUTPUT
            || !pin_fitted(f, pin) || f->pins[pin].supply_owner == source) {
            continue;
        }
        if (source >= 0) {
            cp_rail_block_input(e, trace, CP_RAIL_CODE_MULTIPLE_SOURCES,
                                CP_RAIL_INPUT_NET, (size_t)net);
            return CP_RAIL_NONE;
        }
        source = f->pins[pin].supply_owner;
    }
    if (source < 0) {
        cp_rail_block_input(e, trace, CP_RAIL_CODE_NO_SOURCE,
                            CP_RAIL_INPUT_NET, (size_t)net);
    }
    return source;
}

typedef struct {
    const CpRailEval *eval;
    size_t rail; /* The position in the figures. */
    int declaration;
    int net;
    int point;
    int mode;
} Job;

static CpRailFigures *figures_at(const Job *job, int position)
{
    return &job->eval->check->figures[position][job->point];
}

/* Voltage */

/* The input rail of a source, or CP_RAIL_NONE with a blocker. */
static int input_rail(const Job *job, CpRailTrace *trace, int source)
{
    const CpRailFacts *f = job->eval->facts;
    int pin = cp_rail_first_pin(f, source, &f->model.items[source].inputs, 0U);
    int rail = cp_rail_of_pin(f, pin);
    if (rail < 0) {
        cp_rail_block_input(job->eval, trace, CP_RAIL_CODE_NOT_ON_RAIL,
                            CP_RAIL_INPUT_DECLARATION, (size_t)source);
    }
    return rail;
}

/* The output of a switch or a series part is its input less its drop. Return
 * false when the input rail is not known yet. */
static bool passed_voltage(const Job *job, int source, CpRailFigure *figure)
{
    CpRailValue drop;
    int rail = input_rail(job, &figure->trace, source);
    if (rail < 0) {
        return true;
    }
    const CpRailFigure *input =
        &figures_at(job, cp_rail_position(job->eval, rail))->voltage;
    if (!input->done) {
        return false;
    }
    cp_rail_merge(&figure->trace, &input->trace);
    if (!cp_rail_number(job->eval, &figure->trace, source, CP_RAIL_DROP,
                        job->point, CP_RAIL_NEED_HIGH, &drop)
        || input->trace.blocker_count > 0U) {
        return true;
    }
    if (!drop.has_low) {
        figure->trace.assumptions |= (unsigned)CP_RAIL_ASSUME_ZERO_DROP;
    }
    if (input->low < 0) {
        cp_rail_block_input(job->eval, &figure->trace, CP_RAIL_CODE_POLARITY,
                            CP_RAIL_INPUT_DECLARATION, (size_t)source);
    } else if (!cp_rail_subtract(input->low, drop.high, &figure->low)
               || !cp_rail_subtract(input->high, drop.has_low ? drop.low : 0,
                                    &figure->high)) {
        cp_rail_block_input(job->eval, &figure->trace, CP_RAIL_CODE_OVERFLOW,
                            CP_RAIL_INPUT_DECLARATION, (size_t)source);
    }
    return true;
}

static bool find_voltage(const Job *job, CpRailFigure *figure)
{
    const CpRailEval *e = job->eval;
    int source = cp_rail_source_of(e, &figure->trace, job->net);
    if (source < 0) {
        return true;
    }
    const CpRailDeclaration *d = cp_rail_read(e, &figure->trace, source);
    if (d->choice == (unsigned)CP_RAIL_SWITCH
        || d->choice == (unsigned)CP_RAIL_PASS) {
        return passed_voltage(job, source, figure);
    }
    CpRailValue value;
    if (cp_rail_number(e, &figure->trace, source, CP_RAIL_VOLTAGE, job->point,
                       CP_RAIL_NEED_BOTH, &value)) {
        figure->low = value.low;
        figure->high = value.high;
    }
    return true;
}

/* Demand */

typedef struct {
    int64_t continuous;
    int64_t current; /* The current in the mode of the job. */
} Item;

static void block_source(const Job *job, CpRailTrace *trace, CpRailCode code,
                         int source)
{
    cp_rail_block_input(job->eval, trace, code, CP_RAIL_INPUT_DECLARATION,
                        (size_t)source);
}

/* output current * highest output voltage / lowest input voltage / lowest
 * efficiency. Each step rounds up. */
static bool converted(const Job *job, CpRailTrace *trace, int source,
                      const CpRailFigure *output, int64_t *current)
{
    CpRailValue efficiency;
    const CpRailFigure *input = &figures_at(job, (int)job->rail)->voltage;
    bool good = cp_rail_number(job->eval, trace, source, CP_RAIL_EFFICIENCY,
                               job->point, CP_RAIL_NEED_LOW, &efficiency);
    cp_rail_merge(trace, &input->trace);
    cp_rail_merge(trace, &output->trace);
    trace->assumptions |= (unsigned)CP_RAIL_ASSUME_STEADY_VOLTAGE;
    if (!good || input->trace.blocker_count > 0U
        || output->trace.blocker_count > 0U) {
        return false;
    }
    if (input->low <= 0 || output->low < 0) {
        block_source(job, trace, CP_RAIL_CODE_POLARITY, source);
        return false;
    }
    int64_t power = 0;
    if (!cp_rail_scale(*current, output->high, input->low, CP_ROUND_UP, &power)
        || !cp_rail_scale(power, (int64_t)RATIO_ONE, efficiency.low,
                          CP_ROUND_UP, current)) {
        block_source(job, trace, CP_RAIL_CODE_OVERFLOW, source);
        return false;
    }
    return true;
}

/* The input current of a source for one demand of its output rail. */
static void source_input(const Job *job, CpRailTrace *trace, int source, // NOLINT(bugprone-easily-swappable-parameters)
                         int output, int mode, int64_t *current)
{
    const CpRailFigures *figures = figures_at(job, output);
    const CpRailDeclaration *d = &job->eval->facts->model.items[source];
    CpRailValue quiescent;
    cp_rail_merge(trace, &figures->demand[mode].trace);
    *current = figures->demand[mode].high;
    if (d->choice == (unsigned)CP_RAIL_SWITCHING
        && !converted(job, trace, source, &figures->voltage, current)) {
        return;
    }
    if (d->choice != (unsigned)CP_RAIL_PASS
        && cp_rail_number(job->eval, trace, source, CP_RAIL_QUIESCENT,
                          job->point, CP_RAIL_NEED_HIGH, &quiescent)
        && !cp_rail_add(*current, quiescent.high, current)) {
        block_source(job, trace, CP_RAIL_CODE_OVERFLOW, source);
    }
}

/* A source with its input on the rail is a load of the rail. Return false when
 * the demand of its output rail is not known yet. */
static bool source_item(const Job *job, CpRailTrace *trace, int source,
                        Item *item)
{
    const CpRailFacts *f = job->eval->facts;
    int pin = cp_rail_first_pin(f, source, &f->model.items[source].pins, 0U);
    int rail = cp_rail_of_pin(f, pin);
    if (rail < 0) {
        block_source(job, trace, CP_RAIL_CODE_NOT_ON_RAIL, source);
        return true;
    }
    int output = cp_rail_position(job->eval, rail);
    if (!figures_at(job, output)->demand[job->mode].done) {
        return false;
    }
    source_input(job, trace, source, output, job->mode, &item->current);
    if (job->mode == (int)CP_RAIL_PEAK) {
        source_input(job, trace, source, output, (int)CP_RAIL_CONTINUOUS,
                     &item->continuous);
    }
    return true;
}

static void load_item(const Job *job, CpRailTrace *trace, int load, Item *item)
{
    CpRailValue value;
    if (cp_rail_number(job->eval, trace, load, (CpRailSlot)job->mode,
                       job->point, CP_RAIL_NEED_HIGH, &value)) {
        item->current = value.high;
    }
    if (job->mode == (int)CP_RAIL_PEAK
        && cp_rail_number(job->eval, trace, load, CP_RAIL_CONTINUOUS,
                          job->point, CP_RAIL_NEED_HIGH, &value)) {
        item->continuous = value.high;
    }
}

typedef struct {
    int64_t sum;       /* Of the currents in the mode. */
    int64_t base;      /* Of the continuous currents. */
    int64_t excess;    /* The largest peak above its continuous current. */
    int64_t largest;
    size_t items;
} Total;

static void add_item(const Job *job, CpRailFigure *figure, int pin,
                     const Item *item, Total *total)
{
    const char *subject = job->eval->facts->model
        .items[job->eval->facts->pins[pin].supply_owner].id;
    if (job->mode == (int)CP_RAIL_PEAK && item->current < item->continuous
        && figure->trace.blocker_count == 0U) {
        cp_rail_block(&figure->trace, CP_RAIL_CODE_PEAK_BELOW_CONTINUOUS,
                      subject);
    }
    int64_t excess = item->current - item->continuous;
    if (!cp_rail_add(total->sum, item->current, &total->sum)
        || !cp_rail_add(total->base, item->continuous, &total->base)) {
        cp_rail_block(&figure->trace, CP_RAIL_CODE_OVERFLOW, subject);
    }
    total->excess = excess > total->excess ? excess : total->excess;
    if (total->items == 0U || item->current > total->largest) {
        total->largest = item->current;
        cp_rail_place_pin(job->eval->facts, pin, &figure->place);
    }
    total->items++;
}

static void undeclared(const Job *job, CpRailTrace *trace, int pin)
{
    const CpRailFacts *f = job->eval->facts;
    char subject[CP_RAIL_ID_CAP] = {0};
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, "component:");
    cp_text_add(&text, f->graph.components[f->graph.pins[pin].component_index]
                           .source_component_id);
    cp_text_char(&text, '/');
    cp_text_add(&text, f->graph.pins[pin].number);
    cp_rail_block(trace, CP_RAIL_CODE_UNDECLARED_LOAD, subject);
}

/* Add the load of one pin. Return false when it is not known yet. */
static bool add_pin(const Job *job, CpRailFigure *figure, int pin,
                    Total *total)
{
    const CpRailFacts *f = job->eval->facts;
    const CpRailPin *role = &f->pins[pin];
    Item item = {0, 0};
    if (!pin_fitted(f, pin) || role->use == CP_RAIL_USE_OUTPUT) {
        return true;
    }
    if (role->supply_owner < 0) {
        undeclared(job, &figure->trace, pin);
        return true;
    }
    const CpRailDeclaration *d =
        cp_rail_read(job->eval, &figure->trace, role->supply_owner);
    if (!role->first || (role->use == CP_RAIL_USE_LOAD && d->reason[0] != '\0')) {
        return true;
    }
    if (role->use == CP_RAIL_USE_LOAD) {
        load_item(job, &figure->trace, role->supply_owner, &item);
    } else if (!source_item(job, &figure->trace, role->supply_owner, &item)) {
        return false;
    }
    add_item(job, figure, pin, &item, total);
    return true;
}

static void apply_rule(const Job *job, CpRailFigure *figure, const Total *total)
{
    const CpRailDeclaration *rail =
        cp_rail_read(job->eval, &figure->trace, job->declaration);
    figure->high = total->sum;
    if (job->mode == (int)CP_RAIL_STARTUP) {
        figure->trace.assumptions |= (unsigned)CP_RAIL_ASSUME_STARTUP_COINCIDES;
    } else if (job->mode == (int)CP_RAIL_PEAK
               && rail->choice == (unsigned)CP_RAIL_PEAKS_ONE) {
        figure->trace.assumptions |= (unsigned)CP_RAIL_ASSUME_ONE_PEAK;
        if (!cp_rail_add(total->base, total->excess, &figure->high)) {
            cp_rail_block(&figure->trace, CP_RAIL_CODE_OVERFLOW, rail->id);
        }
    } else if (job->mode == (int)CP_RAIL_PEAK) {
        figure->trace.assumptions |= (unsigned)CP_RAIL_ASSUME_PEAKS_COINCIDE;
    }
    if (total->items == 0U) {
        cp_rail_block_input(job->eval, &figure->trace, CP_RAIL_CODE_NO_LOAD,
                            CP_RAIL_INPUT_NET, (size_t)job->net);
    }
}

static bool find_demand(const Job *job, CpRailFigure *figure)
{
    const CpRailFacts *f = job->eval->facts;
    Total total;
    cp_zero_bytes(&total, sizeof total);
    (void)cp_rail_read_net(job->eval, &figure->trace, job->net);
    for (size_t i = 0U; i < (size_t)f->graph.nets[job->net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, (size_t)job->net, i);
        if (pin >= 0 && !add_pin(job, figure, pin, &total)) {
            return false;
        }
    }
    apply_rule(job, figure, &total);
    return true;
}

/* Passes */

static CpRailFigure *figure_of(CpRailFigures *figures, int mode)
{
    return mode < 0 ? &figures->voltage : &figures->demand[mode];
}

static const CpRailFigure *previous_figure(const Job *job)
{
    const CpRailCheck *old = job->eval->previous;
    const char *name = job->eval->check->rails[job->rail];
    for (size_t i = 0U; old != NULL && i < old->rail_count; ++i) {
        if (cp_text_is(old->rails[i], name)) {
            const CpRailFigures *figures = &old->figures[i][job->point];
            return job->mode < 0 ? &figures->voltage
                                 : &figures->demand[job->mode];
        }
    }
    return NULL;
}

/* A cycle depends on each source and on the net of each rail. */
static void block_cycle(const Job *job, CpRailFigure *figure)
{
    const CpRailModel *m = &job->eval->facts->model;
    cp_zero_bytes(figure, sizeof *figure);
    for (size_t i = 0U; i < m->count; ++i) {
        if (m->items[i].kind == CP_RAIL_DECL_SOURCE) {
            cp_rail_mark(job->eval, &figure->trace, CP_RAIL_INPUT_DECLARATION, i);
        } else if (m->items[i].kind == CP_RAIL_DECL_RAIL) {
            int net = cp_circuit_find_net(&job->eval->facts->graph,
                                          m->items[i].id);
            (void)cp_rail_read_net(job->eval, &figure->trace, net);
        }
    }
    cp_rail_block_input(job->eval, &figure->trace, CP_RAIL_CODE_SOURCE_CYCLE,
                        CP_RAIL_INPUT_NET, (size_t)job->net);
    figure->done = true;
}

static bool run_job(const Job *job)
{
    CpRailFigure *figure = figure_of(figures_at(job, (int)job->rail), job->mode);
    if (figure->done) {
        return true;
    }
    if (cp_rail_reuse_figure(job->eval, previous_figure(job), figure)) {
        return true;
    }
    cp_zero_bytes(figure, sizeof *figure);
    figure->done = job->mode < 0 ? find_voltage(job, figure)
                                 : find_demand(job, figure);
    job->eval->check->evaluated_figures += figure->done ? 1U : 0U;
    return figure->done;
}

static void set_job(Job *job, size_t rail)
{
    const CpRailFacts *f = job->eval->facts;
    const char *name = job->eval->check->rails[rail];
    job->rail = rail;
    job->declaration = cp_rail_find(&f->model, CP_RAIL_DECL_RAIL, name);
    job->net = cp_circuit_find_net(&f->graph, name);
}

static void run_passes(const CpRailEval *e, int point, int mode)
{
    size_t count = e->check->rail_count;
    size_t left = count;
    Job job = {e, 0U, 0, 0, point, mode};
    for (size_t pass = 0U; pass < count && left > 0U; ++pass) {
        left = 0U;
        for (size_t i = 0U; i < count; ++i) {
            set_job(&job, i);
            left += run_job(&job) ? 0U : 1U;
        }
    }
    for (size_t i = 0U; i < count && left > 0U; ++i) {
        set_job(&job, i);
        CpRailFigure *figure = figure_of(figures_at(&job, (int)i), mode);
        if (!figure->done) {
            block_cycle(&job, figure);
            e->check->evaluated_figures++;
        }
    }
}

void cp_rail_figures_build(const CpRailEval *e)
{
    const CpRailModel *m = &e->facts->model;
    for (size_t i = 0U; i < m->count
                        && e->check->rail_count < (size_t)CP_RAIL_MAX_RAILS;
         ++i) {
        if (m->items[i].kind == CP_RAIL_DECL_RAIL) {
            (void)cp_copy(e->check->rails[e->check->rail_count],
                          (size_t)CP_RAIL_NAME_CAP, m->items[i].id);
            e->check->rail_count++;
        }
    }
    for (int point = 0; point < CP_OPERATING_COUNT; ++point) {
        if (!cp_rail_case_used(e, point)) {
            continue;
        }
        for (int mode = CP_RAIL_NONE; mode < CP_RAIL_MODE_COUNT; ++mode) {
            run_passes(e, point, mode);
        }
    }
}
