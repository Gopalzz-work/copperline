#include "pcb_eval.h"
#include "text.h"

/* The limits of the process, the classification of each net, the obligations
 * and the order of the evaluation. */

/* Process */

static void check_limit(const CpPcbEval *e, CpPcbLimitKind kind)
{
    int64_t minimum = 0;
    CpPcbResult *r = cp_pcb_begin(e, CP_PCB_RESULT_LIMIT, "process",
                                  cp_pcb_limit_name(kind), "");
    if (r == NULL) {
        return;
    }
    r->index = (int)kind;
    if (cp_pcb_process_limit(e, &r->trace, kind, &minimum)) {
        r->minimum = minimum;
        r->by_process = minimum;
        r->basis = CP_PCB_BASIS_PROCESS;
        r->maximum = e->model->limits[kind].has_max
            ? e->model->limits[kind].max : (int64_t)CP_PCB_NONE;
    }
    cp_pcb_finish(e, r, CP_PCB_CODE_NONE);
}

/* A preference has an effect on the defaults of the router only. */
static void check_preference(const CpPcbEval *e, CpPcbLimitKind kind)
{
    const CpPcbPreference *preference = &e->model->preferences[kind];
    const CpPcbLimit *limit = &e->model->limits[kind];
    int64_t minimum = 0;
    if (!preference->stated) {
        return;
    }
    CpPcbResult *r = cp_pcb_begin(e, CP_PCB_RESULT_PREFERENCE, "preference",
                                  cp_pcb_limit_name(kind), "");
    if (r == NULL) {
        return;
    }
    r->index = (int)kind;
    r->preferred = preference->value;
    cp_pcb_use(e, &r->trace, preference->item);
    bool good = cp_pcb_process_limit(e, &r->trace, kind, &minimum);
    good = (bool)(good && preference->value >= minimum
                  && (!limit->has_max || preference->value <= limit->max));
    cp_pcb_finish(e, r, good ? CP_PCB_CODE_NONE
                             : CP_PCB_CODE_PREFERENCE_OUTSIDE_PROCESS);
}

int64_t cp_pcb_via_hole(const CpPcbModel *model)
{
    const CpPcbPreference *hole = &model->preferences[CP_PCB_LIMIT_HOLE_SIZE];
    return hole->stated ? hole->value
                        : model->limits[CP_PCB_LIMIT_HOLE_SIZE].min;
}

/* The default via: a hole with an annular ring on each side. */
static void check_via(const CpPcbEval *e)
{
    int64_t hole = 0;
    int64_t ring = 0;
    int64_t diameter = 0;
    const CpPcbPreference *preferred =
        &e->model->preferences[CP_PCB_LIMIT_VIA_DIAMETER];
    const CpPcbPreference *size =
        &e->model->preferences[CP_PCB_LIMIT_HOLE_SIZE];
    const CpPcbLimit *limit = &e->model->limits[CP_PCB_LIMIT_VIA_DIAMETER];
    CpPcbResult *r = cp_pcb_begin(e, CP_PCB_RESULT_VIA, "via", "default", "");
    if (r == NULL) {
        return;
    }
    bool good = cp_pcb_process_limit(e, &r->trace, CP_PCB_LIMIT_HOLE_SIZE,
                                     &hole);
    good = (bool)(cp_pcb_process_limit(e, &r->trace, CP_PCB_LIMIT_ANNULAR_WIDTH,
                                       &ring) && good);
    good = (bool)(cp_pcb_process_limit(e, &r->trace, CP_PCB_LIMIT_VIA_DIAMETER,
                                       &diameter) && good);
    if (size->stated) {
        cp_pcb_use(e, &r->trace, size->item);
    }
    if (preferred->stated) {
        cp_pcb_use(e, &r->trace, preferred->item);
        r->preferred = preferred->value;
    }
    CpPcbCode reason = CP_PCB_CODE_NONE;
    if (good) {
        int64_t needed = cp_pcb_via_hole(e->model) + 2 * ring;
        r->by_process = needed > diameter ? needed : diameter;
        r->minimum = r->by_process;
        r->basis = CP_PCB_BASIS_PROCESS;
        r->maximum = limit->has_max ? limit->max : (int64_t)CP_PCB_NONE;
        reason = cp_pcb_compare(r);
        reason = reason == CP_PCB_CODE_PREFERRED_BELOW_MINIMUM
            ? CP_PCB_CODE_VIA_CONFLICT : reason;
    }
    cp_pcb_finish(e, r, reason);
}

/* Nets */

/* A net without a pin has no copper. */
static void check_net(const CpPcbEval *e, size_t net)
{
    const CpCircuitNet *item = &e->rail->facts.graph.nets[net];
    if (item->pin_count == 0U) {
        return;
    }
    CpPcbResult *r = cp_pcb_begin(e, CP_PCB_RESULT_NET, "net", item->name, "");
    if (r == NULL) {
        return;
    }
    r->index = (int)net;
    r->net = (int)net;
    int owner = e->check->class_of[net];
    if (owner < 0) {
        cp_pcb_block(&r->trace, CP_PCB_CODE_UNCLASSIFIED_NET, item->name);
    } else {
        r->other = owner;
        cp_pcb_use(e, &r->trace, e->model->classes[owner].item);
    }
    cp_pcb_finish(e, r, CP_PCB_CODE_NONE);
}

/* Obligations. The engine records them, and it does not close them. */
static void check_obligation(const CpPcbEval *e, size_t index)
{
    const CpPcbObligation *o = &e->model->obligations[index];
    CpPcbResult *r = cp_pcb_begin(e, CP_PCB_RESULT_OBLIGATION, "obligation",
                                  e->model->items[o->item].id, "");
    if (r == NULL) {
        return;
    }
    r->index = (int)index;
    cp_pcb_use(e, &r->trace, o->item);
    for (size_t i = 0U; i < (size_t)CP_PCB_LIMIT_KINDS; ++i) {
        if (o->limits[i].stated) {
            (void)cp_pcb_need(e, &r->trace, o->item, &o->limits[i],
                              cp_pcb_quantity_name((CpPcbObligationLimit)i),
                              CP_PCB_CODE_MISSING_EVIDENCE);
        }
    }
    cp_pcb_finish(e, r, CP_PCB_CODE_NONE);
}

void cp_pcb_evaluate(CpPcbRun *run)
{
    if (run == NULL) {
        return;
    }
    CpPcbCheck *check = &run->check;
    const CpPcbEval eval = {&run->model, &run->rail, check};
    check->result_count = 0U;
    check->overflow = false;
    cp_zero_bytes(&check->counts, sizeof check->counts);
    cp_pcb_find_voltages(&eval);
    for (int i = 0; i < CP_PCB_LIMIT_COUNT; ++i) {
        check_limit(&eval, (CpPcbLimitKind)i);
    }
    for (int i = 0; i < CP_PCB_LIMIT_COUNT; ++i) {
        check_preference(&eval, (CpPcbLimitKind)i);
    }
    check_via(&eval);
    for (size_t i = 0U; i < run->rail.facts.graph.net_count; ++i) {
        check_net(&eval, i);
    }
    cp_pcb_check_widths(&eval);
    cp_pcb_check_spacing(&eval);
    for (size_t i = 0U; i < run->model.obligation_count; ++i) {
        check_obligation(&eval, i);
    }
    check->complete = (bool)(!check->overflow
                             && check->counts.not_checked == 0U);
    check->ok = (bool)(check->complete && check->counts.fail == 0U);
}
