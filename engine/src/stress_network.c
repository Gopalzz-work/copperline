#include "stress_eval.h"
#include "text.h"

/* The output of each resistor network with all tolerances, and the ambient
 * temperature against the requirements. */

/* A network of two resistors for one case. The nets are CP_STRESS_NONE if the
 * circuit does not have the network. */
typedef struct {
    const CpStressEval *eval;
    const CpStressDeclaration *declaration;
    int index;
    int point;
    int resistors[2];
    int top;
    int tap;
} Network;

static bool is_return(const CpStressEval *e, int net)
{
    return (bool)(net >= 0 && e->rails.facts->nets[net].ret >= 0);
}

bool cp_stress_two_nets(const CpStressEval *e, int component, int nets[2])
{
    const int *ends = component < 0 ? NULL : e->facts->ends[component];
    nets[0] = ends == NULL ? CP_STRESS_NONE : ends[0];
    nets[1] = ends == NULL ? CP_STRESS_NONE : ends[1];
    return (bool)(nets[0] >= 0);
}

/* The bottom resistor is between the tap and a return, and the top resistor is
 * between the tap and the net above it. */
static bool connect(Network *n)
{
    int top[2] = {CP_STRESS_NONE, CP_STRESS_NONE};
    int bottom[2] = {CP_STRESS_NONE, CP_STRESS_NONE};
    if (!cp_stress_fitted(n->eval, n->resistors[0])
        || !cp_stress_fitted(n->eval, n->resistors[1])
        || !cp_stress_two_nets(n->eval, n->resistors[0], top)
        || !cp_stress_two_nets(n->eval, n->resistors[1], bottom)
        || is_return(n->eval, bottom[0]) == is_return(n->eval, bottom[1])) {
        return false;
    }
    n->tap = is_return(n->eval, bottom[0]) ? bottom[1] : bottom[0];
    n->top = top[0] == n->tap ? top[1] : top[0];
    return (bool)((top[0] == n->tap || top[1] == n->tap)
                  && !is_return(n->eval, n->top));
}

/* The source of the rail above a feedback network has a pin on the tap. */
static int feedback_source(const Network *n, CpStressTrace *trace)
{
    const CpRailFacts *f = n->eval->rails.facts;
    CpRailTrace used;
    cp_zero_bytes(&used, sizeof used);
    if (f->nets[n->top].rail < 0) {
        return CP_STRESS_NONE;
    }
    int source = cp_rail_source_of(&n->eval->rails, &used, n->top);
    cp_stress_merge_rail(trace, &used);
    if (source < 0) {
        return CP_STRESS_NONE;
    }
    int component = cp_rail_component(f, cp_rail_name(
        f, &f->model.items[source].components, 0U));
    for (size_t i = 0U; i < (size_t)f->graph.nets[n->tap].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, (size_t)n->tap, i);
        if (pin >= 0 && (int)f->graph.pins[pin].component_index == component) {
            return source;
        }
    }
    return CP_STRESS_NONE;
}

int cp_stress_feedback_of(const CpStressEval *e, int component, int tap)
{
    const CpStressModel *m = &e->facts->model;
    CpStressTrace unused;
    cp_zero_bytes(&unused, sizeof unused);
    for (size_t i = 0U; i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        if (d->kind != CP_STRESS_DECL_NETWORK
            || d->choice != (unsigned)CP_STRESS_NETWORK_FEEDBACK) {
            continue;
        }
        Network n = {e, d, (int)i, 0, {cp_stress_component(e, d, 0U),
            cp_stress_component(e, d, 1U)}, CP_STRESS_NONE, CP_STRESS_NONE};
        if (connect(&n) && (n.resistors[0] == component
                            || n.resistors[1] == component || n.tap == tap)) {
            return feedback_source(&n, &unused);
        }
    }
    return CP_STRESS_NONE;
}

/* The circuit states a capacitance of the part. */
static bool is_capacitor(const CpRailFacts *f, int component)
{
    const CpCircuitComponent *c = &f->graph.components[component];
    for (size_t i = 0U; i < c->statement_count; ++i) {
        CpCircuitField field =
            f->graph.statements[c->statement_start + i].field;
        if (field == CP_FIELD_CAPACITANCE
            || field == CP_FIELD_DISPLAY_CAPACITANCE) {
            return true;
        }
    }
    return false;
}

/* True when the part is one of the two resistors of the network of the tap. */
static bool in_network(const CpStressEval *e, int component, int tap) // NOLINT(bugprone-easily-swappable-parameters)
{
    int nets[2] = {CP_STRESS_NONE, CP_STRESS_NONE};
    return (bool)(cp_stress_feedback_of(e, component, CP_STRESS_NONE) >= 0
                  && cp_stress_two_nets(e, component, nets)
                  && (nets[0] == tap || nets[1] == tap));
}

bool cp_stress_feedback_tap(const CpStressEval *e, int net)
{
    const CpRailFacts *f = e->rails.facts;
    int source = cp_stress_feedback_of(e, CP_STRESS_NONE, net);
    int own = source < 0 ? CP_STRESS_NONE
        : cp_rail_component(f, cp_rail_name(
              f, &f->model.items[source].components, 0U));
    if (own < 0) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)f->graph.nets[net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, (size_t)net, i);
        int part = pin < 0 ? own : (int)f->graph.pins[pin].component_index;
        if (part != own && cp_stress_fitted(e, part)
            && !is_capacitor(f, part) && !in_network(e, part, net)) {
            return false;
        }
    }
    return true;
}

/* A part that the model names as one without a steady current. */
static bool takes_no_current(const Network *n, int component)
{
    for (size_t i = 2U; i < n->declaration->components.count; ++i) {
        if (cp_stress_component(n->eval, n->declaration, i) == component) {
            return true;
        }
    }
    return false;
}

/* Each other part on the tap must be a signal input or the source. */
static void check_tap(const Network *n, int source, CpStressTrace *trace)
{
    const CpRailFacts *f = n->eval->rails.facts;
    int own = source < 0 ? CP_STRESS_NONE
        : cp_rail_component(f, cp_rail_name(
              f, &f->model.items[source].components, 0U));
    for (size_t i = 0U; i < (size_t)f->graph.nets[n->tap].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, (size_t)n->tap, i);
        int component = pin < 0 ? CP_STRESS_NONE
                                : (int)f->graph.pins[pin].component_index;
        int port = pin < 0 ? CP_STRESS_NONE : f->pins[pin].port;
        bool input = (bool)(port >= 0 && f->model.items[port].choice
                                         == (unsigned)CP_RAIL_INPUT);
        if (!cp_stress_fitted(n->eval, component) || component == own || input
            || component == n->resistors[0] || component == n->resistors[1]
            || takes_no_current(n, component)) {
            continue;
        }
        cp_stress_block(trace, CP_STRESS_CODE_NETWORK_LOAD,
                        cp_stress_component_id(n->eval, component));
    }
}

/* value * (top + bottom) / bottom for the feedback, and
 * value * bottom / (top + bottom) for a divider. */
static bool ratio(bool feedback, int64_t value, int64_t top, int64_t bottom, // NOLINT(bugprone-easily-swappable-parameters)
                  CpRounding rounding, int64_t *out)
{
    int64_t sum = 0;
    if (!cp_rail_add(top, bottom, &sum)) {
        return false;
    }
    return feedback
        ? cp_rail_scale(value, sum, bottom, rounding, out)
        : cp_rail_scale(value, bottom, sum, rounding, out);
}

/* The extreme outputs. A large top resistor raises the output of a feedback
 * network and lowers that of a divider. */
static bool extremes(const Network *n, CpStressTrace *trace,
                     const CpStressRange *input, CpStressRange *out)
{
    bool feedback = (bool)(n->declaration->choice
                           == (unsigned)CP_STRESS_NETWORK_FEEDBACK);
    CpStressRange r[2] = {{0, 0}, {0, 0}};
    bool good = true;
    for (size_t i = 0U; i < 2U; ++i) {
        good = (bool)(cp_stress_resistance(n->eval, trace, n->resistors[i],
                                           n->point, &r[i]) && good);
    }
    if (!good) {
        return false;
    }
    if (ratio(feedback, input->low, feedback ? r[0].low : r[0].high,
              feedback ? r[1].high : r[1].low, CP_ROUND_DOWN, &out->low)
        && ratio(feedback, input->high, feedback ? r[0].high : r[0].low,
                 feedback ? r[1].low : r[1].high, CP_ROUND_UP, &out->high)) {
        return true;
    }
    cp_stress_block(trace, CP_STRESS_CODE_OVERFLOW, n->declaration->id);
    return false;
}

static bool network_input(const Network *n, CpStressTrace *trace,
                          CpStressRange *out)
{
    int at = CP_STRESS_NONE;
    if (n->declaration->choice == (unsigned)CP_STRESS_NETWORK_DIVIDER) {
        return cp_stress_net_range(n->eval, trace, n->top, n->point, out);
    }
    const CpStressAsk ask = {n->index, CP_STRESS_SLOT_REFERENCE, n->point,
                             CP_RAIL_NEED_BOTH};
    return cp_stress_number(n->eval, trace, &ask, out, &at);
}

/* The rail check uses the stated voltage of the source, so the network must
 * keep it. The smaller of this range and of the stated output applies. */
static bool network_limit(const Network *n, CpStressResult *r, int source,
                          CpStressRange *out)
{
    bool good = true;
    *out = (CpStressRange){INT64_MIN, INT64_MAX};
    if (source >= 0) {
        CpRailTrace used;
        CpRailValue stated;
        cp_zero_bytes(&used, sizeof used);
        (void)cp_rail_read(&n->eval->rails, &used, source);
        good = cp_rail_number(&n->eval->rails, &used, source, CP_RAIL_VOLTAGE,
                              n->point, CP_RAIL_NEED_BOTH, &stated);
        cp_stress_merge_rail(&r->trace, &used);
        *out = (CpStressRange){stated.low, stated.high};
    }
    if (source < 0 || cp_stress_states(n->eval, n->index,
                                       CP_STRESS_SLOT_OUTPUT, n->point)) {
        CpStressRange output = {0, 0};
        const CpStressAsk ask = {n->index, CP_STRESS_SLOT_OUTPUT, n->point,
                                 CP_RAIL_NEED_BOTH};
        good = (bool)(cp_stress_number(n->eval, &r->trace, &ask, &output,
                                       &r->number) && good);
        out->low = output.low > out->low ? output.low : out->low;
        out->high = output.high < out->high ? output.high : out->high;
    }
    return good;
}

static void check_network(Network *n)
{
    if (!cp_stress_case_used(n->eval, n->point)) {
        return;
    }
    static const CpStressCode reasons[2] = {CP_STRESS_CODE_OUTPUT_LOW,
                                            CP_STRESS_CODE_OUTPUT_HIGH};
    const CpStressKey key = {"tolerance", n->declaration->id, "", "",
                             n->point};
    CpStressRange input = {0, 0};
    CpStressRange output = {0, 0};
    CpStressRange limit = {0, 0};
    int source = CP_STRESS_NONE;
    CpStressResult *r = cp_stress_begin(n->eval, &key);
    if (r == NULL) {
        return;
    }
    (void)cp_stress_read(n->eval, &r->trace, n->index);
    bool feedback = (bool)(n->declaration->choice
                           == (unsigned)CP_STRESS_NETWORK_FEEDBACK);
    bool connected = connect(n);
    if (connected && feedback) {
        source = feedback_source(n, &r->trace);
        connected = (bool)(source >= 0);
    }
    if (!connected) {
        cp_stress_finish(r, CP_STRESS_CODE_NOT_CONNECTED);
        return;
    }
    (void)cp_copy(r->limiting.net, sizeof r->limiting.net,
                  cp_stress_net_name(n->eval, feedback ? n->top : n->tap));
    r->trace.assumptions |= (unsigned)CP_STRESS_ASSUME_BIAS;
    check_tap(n, source, &r->trace);
    bool good = network_input(n, &r->trace, &input);
    good = (bool)(network_limit(n, r, source, &limit) && good);
    good = (bool)(good && extremes(n, &r->trace, &input, &output));
    if (!good) {
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    cp_stress_compare_range(r, &output, &limit, CP_DIM_VOLTAGE, reasons);
}

void cp_stress_check_networks(const CpStressEval *e)
{
    const CpStressModel *m = &e->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        for (int point = 0; d->kind == CP_STRESS_DECL_NETWORK
                            && point < CP_OPERATING_COUNT; ++point) {
            Network n = {e, d, (int)i, point, {cp_stress_component(e, d, 0U),
                cp_stress_component(e, d, 1U)}, CP_STRESS_NONE,
                CP_STRESS_NONE};
            check_network(&n);
        }
    }
}
