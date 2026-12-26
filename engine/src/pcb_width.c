#include "pcb_eval.h"
#include "pcb_math.h"
#include "rail_eval.h"
#include "rail_math.h"
#include "text.h"

/* The least track width of each class on each of its layers. The width must be
 * sufficient for the temperature rise, the voltage drop and the process. */

typedef struct {
    const CpPcbEval *eval;
    const CpPcbClass *class;
    size_t index;
    size_t layer;
    CpPcbResult *result;
} Width;

/* Current */

typedef struct {
    int net;
    const char *kind; /* rail or return */
    int point;
    int mode;
} Supply;

static void take_current(Width *w, int64_t current, int net, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *source)
{
    CpPcbResult *r = w->result;
    if (current > r->current) {
        r->current = current;
        r->net = net;
        r->source[0] = '\0';
        (void)cp_copy(r->source, sizeof r->source, source);
    }
}

static const CpRailResult *rail_result(const CpRailCheck *check,
                                       const char *id)
{
    for (size_t i = 0U; i < check->result_count; ++i) {
        if (cp_text_is(check->results[i].id, id)) {
            return &check->results[i];
        }
    }
    return NULL;
}

/* The demand of one rail or return in one case and mode. The rail check gives
 * it, and it must be inside the capacity there. */
static int64_t demand_of(Width *w, const Supply *s, char id[CP_PCB_ID_CAP])
{
    const CpRailRun *rail = w->eval->rail;
    CpText text;
    cp_text_init(&text, id, (size_t)CP_PCB_ID_CAP);
    cp_text_add(&text, s->kind);
    cp_text_char(&text, ':');
    cp_text_add(&text, rail->facts.graph.nets[s->net].name);
    cp_text_char(&text, '/');
    cp_text_add(&text, cp_operating_point_name((CpOperatingPoint)s->point));
    cp_text_char(&text, '/');
    cp_text_add(&text, cp_rail_slot_name((CpRailSlot)s->mode));
    const CpRailResult *found = rail_result(&rail->check, id);
    if (found == NULL || found->state != CP_EVIDENCE_PASS || !found->measured) {
        cp_pcb_block(&w->result->trace, CP_PCB_CODE_RAIL_NOT_VERIFIED, id);
        return CP_PCB_NONE;
    }
    return found->value;
}

static bool is_fitted(const CpRailFacts *f, const CpRailDeclaration *d)
{
    int at = cp_rail_component(f, cp_rail_name(f, &d->components, 0U));
    return (bool)(at >= 0 && f->components[at].fitted);
}

/* The net that a fitted switching converter supplies, if the converter takes its
 * power from a rail of the same return. */
static int converter_output(const CpRailFacts *f, int source, int ret) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRailDeclaration *d = &f->model.items[source];
    if (d->kind != CP_RAIL_DECL_SOURCE
        || d->choice != (unsigned)CP_RAIL_SWITCHING || !is_fitted(f, d)) {
        return CP_PCB_NONE;
    }
    int in = cp_rail_of_pin(f, cp_rail_first_pin(f, source, &d->inputs, 0U));
    int out = cp_rail_of_pin(f, cp_rail_first_pin(f, source, &d->pins, 0U));
    if (in < 0 || out < 0 || cp_pcb_return_of(f, in) != ret
        || cp_pcb_return_of(f, out) != ret) {
        return CP_PCB_NONE;
    }
    return cp_circuit_find_net(&f->graph, f->model.items[out].id);
}

/* The rail check gives the current that comes into a return from outside. A
 * converter on the board can supply more current than it takes, and that
 * current flows in the return between the load and the converter. Each other
 * source takes at least the current that it supplies. The sum is thus not less
 * than the current in any part of the return. */
static int64_t add_converters(Width *w, const Supply *s, int64_t sum)
{
    const CpRailFacts *f = &w->eval->rail->facts;
    char id[CP_PCB_ID_CAP] = {0};
    for (size_t i = 0U; i < f->model.count && sum >= 0; ++i) {
        const Supply out = {converter_output(f, (int)i, f->nets[s->net].ret),
                            "rail", s->point, s->mode};
        if (out.net < 0) {
            continue;
        }
        int64_t demand = demand_of(w, &out, id);
        w->result->trace.assumptions |= (unsigned)CP_PCB_ASSUME_CONVERTER;
        if (demand < 0) {
            sum = CP_PCB_NONE;
        } else if (!cp_rail_add(sum, demand, &sum)) {
            cp_pcb_block(&w->result->trace, CP_PCB_CODE_OVERFLOW, id);
            sum = CP_PCB_NONE;
        }
    }
    return sum;
}

static void mode_current(Width *w, const Supply *s)
{
    char id[CP_PCB_ID_CAP] = {0};
    int64_t current = demand_of(w, s, id);
    if (w->eval->rail->facts.nets[s->net].ret >= 0) {
        current = add_converters(w, s, current);
    }
    take_current(w, current, s->net, id);
}

static void supply_current(Width *w, Supply *s)
{
    const unsigned cases = w->eval->rail->facts.model.cases;
    for (s->point = 0; s->point < CP_OPERATING_COUNT; ++s->point) {
        const bool used = (bool)((cases & (1U << (unsigned)s->point)) != 0U);
        for (s->mode = 0; used && s->mode < CP_RAIL_MODE_COUNT; ++s->mode) {
            mode_current(w, s);
        }
    }
}

static void net_current(Width *w, int net)
{
    const CpRailNet *item = &w->eval->rail->facts.nets[net];
    int position = cp_pcb_return_position(&w->eval->rail->facts, item->ret);
    if (position >= 0) {
        cp_pcb_merge(&w->result->trace,
                     &w->eval->check->returns[position].trace);
    }
    if (item->rail >= 0 || item->ret >= 0) {
        Supply s = {net, item->rail >= 0 ? "rail" : "return", 0, 0};
        supply_current(w, &s);
        return;
    }
    if (cp_pcb_need(w->eval, &w->result->trace, w->class->item,
                    &w->class->current, "current",
                    CP_PCB_CODE_MISSING_CURRENT)) {
        take_current(w, w->class->current.high, net, "");
    }
}

/* A return can join more nets. The rail check names the first one. */
static int first_net(const CpPcbEval *e, int net)
{
    int ret = e->rail->facts.nets[net].ret;
    return ret < 0 ? net
                   : cp_circuit_find_net(&e->rail->facts.graph,
                                         e->rail->facts.model.items[ret].id);
}

static bool find_current(Width *w)
{
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_NETS; ++i) {
        if (w->eval->check->class_of[i] == (int)w->index) {
            net_current(w, first_net(w->eval, (int)i));
        }
    }
    w->result->trace.assumptions |= (unsigned)CP_PCB_ASSUME_ONE_TRACK
        | (unsigned)CP_PCB_ASSUME_LARGEST_CURRENT;
    return (bool)(w->result->trace.blocker_count == 0U
                  && w->result->current >= 0);
}

/* Heating */

static const CpPcbMethod *find_method(const CpPcbModel *m, size_t layer)
{
    for (size_t i = 0U; i < m->method_count; ++i) {
        if (m->methods[i].layer == (int)layer) {
            return &m->methods[i];
        }
    }
    return NULL;
}

static bool in_range(const CpPcbMethod *m, int64_t current, int64_t rise) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(current <= m->current_max && rise >= m->rise_min
                  && rise <= m->rise_max);
}

static void width_by_heating(Width *w, int64_t thickness)
{
    const CpPcbEval *e = w->eval;
    CpPcbTrace *trace = &w->result->trace;
    const CpPcbMethod *method = find_method(e->model, w->layer);
    bool rise = cp_pcb_need(e, trace, w->class->item, &w->class->rise,
                            "temperature_rise", CP_PCB_CODE_MISSING_RISE);
    if (method == NULL) {
        cp_pcb_block(trace, CP_PCB_CODE_MISSING_METHOD,
                     cp_pcb_layer_name(w->layer));
        return;
    }
    cp_pcb_use(e, trace, method->item);
    if (!rise) {
        return;
    }
    int64_t width = 0;
    if (!in_range(method, w->result->current, w->class->rise.high)
        || !cp_pcb_width_for_current(method, w->result->current,
                                     w->class->rise.high, thickness, &width)
        || width > method->width_max) {
        cp_pcb_block_item(e, trace, CP_PCB_CODE_OUTSIDE_METHOD, method->item,
                          e->model->items[w->class->item].id);
        return;
    }
    w->result->by_heating = width;
}

/* Voltage drop */

static void width_by_drop(Width *w, int64_t thickness)
{
    const CpPcbEval *e = w->eval;
    const CpPcbClass *c = w->class;
    CpPcbTrace *trace = &w->result->trace;
    if (c->drop.absent[0] != '\0') {
        trace->assumptions |= (unsigned)CP_PCB_ASSUME_NO_DROP;
        return;
    }
    const CpPcbNumber *ambient = &e->model->environment.ambient;
    cp_pcb_use(e, trace, e->model->copper.item);
    cp_pcb_use(e, trace, e->model->environment.item);
    trace->assumptions |= (unsigned)CP_PCB_ASSUME_LENGTH
        | (unsigned)CP_PCB_ASSUME_OWN_BUDGET;
    bool good = cp_pcb_need(e, trace, c->item, &c->drop, "voltage_drop",
                            CP_PCB_CODE_MISSING_DROP);
    good = (bool)(cp_pcb_need(e, trace, c->item, &c->length, "length",
                              CP_PCB_CODE_MISSING_LENGTH) && good);
    good = (bool)(cp_pcb_need(e, trace, e->model->environment.item, ambient,
                              "ambient", CP_PCB_CODE_MISSING_AMBIENT) && good);
    if (!good || !c->rise.has_high) {
        return;
    }
    CpPcbDrop drop = {w->result->current, c->length.high, thickness,
                      c->drop.high, 0};
    int64_t width = 0;
    if (!cp_rail_add(ambient->high, c->rise.high, &drop.temperature)
        || !cp_pcb_width_for_drop(&e->model->copper, &drop, &width)) {
        cp_pcb_block_item(e, trace, CP_PCB_CODE_OVERFLOW, c->item,
                          "voltage_drop");
        return;
    }
    w->result->by_drop = width;
}

/* Bounds */

static int64_t least(int64_t left, int64_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (left < 0 || right < 0) {
        return left < 0 ? right : left;
    }
    return left < right ? left : right;
}

static void set_bounds(Width *w)
{
    CpPcbResult *r = w->result;
    const CpPcbLimit *process =
        &w->eval->model->limits[CP_PCB_LIMIT_TRACK_WIDTH];
    r->minimum = r->by_process;
    r->basis = CP_PCB_BASIS_PROCESS;
    if (r->by_heating > r->minimum) {
        r->minimum = r->by_heating;
        r->basis = CP_PCB_BASIS_HEATING;
    }
    if (r->by_drop > r->minimum) {
        r->minimum = r->by_drop;
        r->basis = CP_PCB_BASIS_DROP;
    }
    r->maximum = least(w->class->width.has_max ? w->class->width.max
                                               : (int64_t)CP_PCB_NONE,
                       process->has_max ? process->max
                                        : (int64_t)CP_PCB_NONE);
    r->preferred = w->class->width.has_preferred ? w->class->width.preferred
                                                 : (int64_t)CP_PCB_NONE;
}

static void check_width(Width *w)
{
    const CpPcbEval *e = w->eval;
    CpPcbTrace *trace = &w->result->trace;
    const CpPcbLayer *layer = &e->model->layers[w->layer];
    int64_t minimum = 0;
    w->result->index = (int)w->index;
    w->result->other = (int)w->layer;
    cp_pcb_use(e, trace, w->class->item);
    bool current = find_current(w);
    if (!layer->stated) {
        cp_pcb_block(trace, CP_PCB_CODE_MISSING_THICKNESS,
                     cp_pcb_layer_name(w->layer));
    } else {
        cp_pcb_use(e, trace, layer->item);
        if (current) {
            width_by_heating(w, layer->thickness);
            width_by_drop(w, layer->thickness);
        }
    }
    if (cp_pcb_process_limit(e, trace, CP_PCB_LIMIT_TRACK_WIDTH, &minimum)) {
        w->result->by_process = minimum;
    }
    set_bounds(w);
    cp_pcb_finish(e, w->result, cp_pcb_compare(w->result));
}

/* The class does not permit tracks and zones on this layer. */
static void check_other_layer(const CpPcbEval *e, size_t index, size_t layer) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpPcbClass *c = &e->model->classes[index];
    CpPcbResult *r = cp_pcb_begin(e, CP_PCB_RESULT_LAYER, "no_routing",
                                  e->model->items[c->item].id,
                                  cp_pcb_layer_name(layer));
    if (r != NULL) {
        r->index = (int)index;
        r->other = (int)layer;
        cp_pcb_use(e, &r->trace, c->item);
        cp_pcb_finish(e, r, CP_PCB_CODE_NONE);
    }
}

static void check_layer(const CpPcbEval *e, size_t index, size_t layer) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpPcbClass *c = &e->model->classes[index];
    if (!c->layers[layer]) {
        check_other_layer(e, index, layer);
        return;
    }
    Width w = {e, c, index, layer,
        cp_pcb_begin(e, CP_PCB_RESULT_WIDTH, "width",
                     e->model->items[c->item].id, cp_pcb_layer_name(layer))};
    if (w.result != NULL) {
        check_width(&w);
    }
}

void cp_pcb_check_widths(const CpPcbEval *e)
{
    for (size_t i = 0U; i < e->model->class_count; ++i) {
        for (size_t layer = 0U; layer < (size_t)CP_PCB_LAYER_COUNT; ++layer) {
            check_layer(e, i, layer);
        }
    }
}
