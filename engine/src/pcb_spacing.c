#include "pcb_eval.h"
#include "rail_math.h"
#include "text.h"

/* The clearance and the creepage between each two classes, from the largest
 * voltage difference of their nets. */

/* Voltages */

static void take_voltage(CpPcbVoltage *v, int64_t low, int64_t high) // NOLINT(bugprone-easily-swappable-parameters)
{
    v->low = low < v->low ? low : v->low;
    v->high = high > v->high ? high : v->high;
}

static void block_rail(CpPcbVoltage *v, const char *kind, const char *net, // NOLINT(bugprone-easily-swappable-parameters)
                       int point)
{
    char subject[CP_PCB_ID_CAP] = {0};
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, kind);
    cp_text_char(&text, ':');
    cp_text_add(&text, net);
    if (point >= 0) {
        cp_text_char(&text, '/');
        cp_text_add(&text, cp_operating_point_name((CpOperatingPoint)point));
        cp_text_add(&text, "/voltage");
    }
    cp_pcb_block(&v->trace, CP_PCB_CODE_RAIL_NOT_VERIFIED, subject);
}

static void rail_voltage(const CpPcbEval *e, const char *net, CpPcbVoltage *v)
{
    const CpRailCheck *check = &e->rail->check;
    size_t at = 0U;
    while (at < check->rail_count && !cp_text_is(check->rails[at], net)) {
        at++;
    }
    for (int point = 0; point < CP_OPERATING_COUNT; ++point) {
        if ((e->rail->facts.model.cases & (1U << (unsigned)point)) == 0U) {
            continue;
        }
        const CpRailFigure *figure = at < check->rail_count
            ? &check->figures[at][point].voltage : NULL;
        if (figure == NULL || !figure->done
            || figure->trace.blocker_count > 0U) {
            block_rail(v, "rail", net, point);
        } else {
            take_voltage(v, figure->low, figure->high);
        }
    }
}

static void signal_voltage(const CpPcbEval *e, const CpPcbClass *c,
                           CpPcbVoltage *v)
{
    if (!c->voltage.has_low) {
        cp_pcb_block_item(e, &v->trace, CP_PCB_CODE_MISSING_VOLTAGE, c->item,
                          "voltage");
    } else if (cp_pcb_need(e, &v->trace, c->item, &c->voltage, "voltage",
                           CP_PCB_CODE_MISSING_VOLTAGE)) {
        take_voltage(v, c->voltage.low, c->voltage.high);
    }
}

static void return_voltage(const CpPcbEval *e, int item, CpPcbVoltage *v)
{
    const CpRailDeclaration *ret = &e->rail->facts.model.items[item];
    v->trace.assumptions |= (unsigned)CP_PCB_ASSUME_RETURN_ZERO;
    if (ret->review != CP_RAIL_REVIEW_CURRENT) {
        block_rail(v, "return", ret->id, CP_PCB_NONE);
    }
}

static void find_voltage(const CpPcbEval *e, size_t net, size_t owner) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRailNet *item = &e->rail->facts.nets[net];
    CpPcbVoltage *v = &e->check->voltages[net];
    if (item->rail >= 0) {
        rail_voltage(e, e->rail->facts.graph.nets[net].name, v);
    } else if (item->ret >= 0) {
        return_voltage(e, item->ret, v);
    } else {
        signal_voltage(e, &e->model->classes[owner], v);
    }
    v->known = (bool)(v->trace.blocker_count == 0U);
}

/* Each range starts with 0 V, because each net can be without power. */
void cp_pcb_find_voltages(const CpPcbEval *e)
{
    for (size_t i = 0U; i < e->rail->facts.graph.net_count; ++i) {
        int owner = e->check->class_of[i];
        cp_zero_bytes(&e->check->voltages[i], sizeof e->check->voltages[i]);
        if (owner >= 0) {
            find_voltage(e, i, (size_t)owner);
        }
    }
}

/* Pairs */

typedef struct {
    const CpPcbEval *eval;
    size_t left;
    size_t right;
    size_t count; /* The pairs of nets. */
} Pair;

static void compare_nets(const Pair *p, CpPcbResult *r, size_t a, size_t b) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpPcbVoltage *left = &p->eval->check->voltages[a];
    const CpPcbVoltage *right = &p->eval->check->voltages[b];
    int64_t up = 0;
    int64_t down = 0;
    if (!left->known || !right->known) {
        return;
    }
    if (!cp_rail_subtract(left->high, right->low, &up)
        || !cp_rail_subtract(right->high, left->low, &down)) {
        cp_pcb_block(&r->trace, CP_PCB_CODE_OVERFLOW, r->id);
        return;
    }
    int64_t difference = up > down ? up : down;
    if (difference > r->difference) {
        r->difference = difference;
        r->net = (int)a;
        r->other_net = (int)b;
    }
}

static bool in_class(const Pair *p, size_t net, size_t owner) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(p->eval->check->class_of[net] == (int)owner);
}

/* Two nets of one class are a pair one time. */
static void compare_with(Pair *p, CpPcbResult *r, size_t net)
{
    size_t count = p->eval->rail->facts.graph.net_count;
    for (size_t k = p->left == p->right ? net + 1U : 0U; k < count; ++k) {
        if (in_class(p, k, p->right)) {
            p->count++;
            compare_nets(p, r, net, k);
        }
    }
}

static void find_difference(Pair *p, CpPcbResult *r)
{
    size_t count = p->eval->rail->facts.graph.net_count;
    for (size_t i = 0U; i < count; ++i) {
        if (in_class(p, i, p->left)) {
            compare_with(p, r, i);
        }
        if (in_class(p, i, p->left) || in_class(p, i, p->right)) {
            cp_pcb_merge(&r->trace, &p->eval->check->voltages[i].trace);
        }
    }
    r->trace.assumptions |= (unsigned)CP_PCB_ASSUME_INDEPENDENT;
}

/* The distance for the voltage difference: the first row that covers it. */
static void find_distance(const Pair *p, CpPcbResult *r, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *member)
{
    const CpPcbEval *e = p->eval;
    const CpPcbModel *m = e->model;
    const CpPcbTable *table = NULL;
    for (size_t i = 0U; i < m->table_count; ++i) {
        if (cp_text_is(m->items[m->tables[i].item].id, name)) {
            table = &m->tables[i];
        }
    }
    cp_pcb_use(e, &r->trace, m->environment.item);
    r->trace.assumptions |= (unsigned)CP_PCB_ASSUME_CONDITION;
    if (table == NULL) {
        cp_pcb_block_item(e, &r->trace, CP_PCB_CODE_MISSING_TABLE,
                          m->environment.item, member);
        return;
    }
    cp_pcb_use(e, &r->trace, table->item);
    if (!cp_text_is(table->condition, m->environment.condition)) {
        cp_pcb_block_item(e, &r->trace, CP_PCB_CODE_OTHER_CONDITION,
                          table->item, "");
        return;
    }
    for (size_t i = 0U; i < table->rows.count; ++i) {
        const CpPcbRow *row = &m->rows[table->rows.start + i];
        if (r->difference >= 0 && row->up_to >= r->difference) {
            r->by_voltage = row->distance;
            return;
        }
    }
    if (r->difference >= 0) {
        cp_pcb_block_item(e, &r->trace, CP_PCB_CODE_OUTSIDE_TABLE, table->item,
                          "");
    }
}

static void use_classes(const Pair *p, CpPcbResult *r)
{
    r->index = (int)p->left;
    r->other = (int)p->right;
    cp_pcb_use(p->eval, &r->trace, p->eval->model->classes[p->left].item);
    cp_pcb_use(p->eval, &r->trace, p->eval->model->classes[p->right].item);
}

static CpPcbResult *begin_pair(const Pair *p, CpPcbResultKind kind,
                               const char *prefix)
{
    const CpPcbModel *m = p->eval->model;
    return cp_pcb_begin(p->eval, kind, prefix,
                        m->items[m->classes[p->left].item].id,
                        m->items[m->classes[p->right].item].id);
}

/* The upper bound of each of the two classes applies. A preferred clearance is
 * the default inside one class only. */
static void set_bounds(const Pair *p, CpPcbResult *r)
{
    const CpPcbBounds *left = &p->eval->model->classes[p->left].clearance;
    const CpPcbBounds *right = &p->eval->model->classes[p->right].clearance;
    r->minimum = r->by_process;
    r->basis = CP_PCB_BASIS_PROCESS;
    if (r->by_voltage > r->minimum) {
        r->minimum = r->by_voltage;
        r->basis = CP_PCB_BASIS_VOLTAGE;
    }
    if (left->has_max) {
        r->maximum = left->max;
    }
    if (right->has_max && (r->maximum < 0 || right->max < r->maximum)) {
        r->maximum = right->max;
    }
    if (p->left == p->right && left->has_preferred) {
        r->preferred = left->preferred;
    }
}

static void check_clearance(Pair *p)
{
    const CpPcbEval *e = p->eval;
    int64_t minimum = 0;
    CpPcbResult *r = begin_pair(p, CP_PCB_RESULT_CLEARANCE, "clearance");
    if (r == NULL) {
        return;
    }
    use_classes(p, r);
    p->count = 0U;
    find_difference(p, r);
    /* A class with one net has the clearance of the process only. */
    if (p->count > 0U) {
        find_distance(p, r, e->model->environment.clearance,
                      "clearance_table");
    }
    if (e->model->environment.no_creepage[0] != '\0') {
        cp_pcb_use(e, &r->trace, e->model->environment.item);
        r->trace.assumptions |= (unsigned)CP_PCB_ASSUME_NO_CREEPAGE;
    }
    if (cp_pcb_process_limit(e, &r->trace, CP_PCB_LIMIT_CLEARANCE, &minimum)) {
        r->by_process = minimum;
    }
    set_bounds(p, r);
    cp_pcb_finish(e, r, cp_pcb_compare(r));
}

static void check_creepage(Pair *p)
{
    const CpPcbEval *e = p->eval;
    if (e->model->environment.creepage[0] == '\0' || p->count == 0U) {
        return;
    }
    CpPcbResult *r = begin_pair(p, CP_PCB_RESULT_CREEPAGE, "creepage");
    if (r == NULL) {
        return;
    }
    use_classes(p, r);
    find_difference(p, r);
    find_distance(p, r, e->model->environment.creepage, "creepage/table");
    r->minimum = r->by_voltage;
    r->basis = CP_PCB_BASIS_VOLTAGE;
    cp_pcb_finish(e, r, CP_PCB_CODE_NONE);
}

void cp_pcb_check_spacing(const CpPcbEval *e)
{
    for (size_t i = 0U; i < e->model->class_count; ++i) {
        for (size_t k = i; k < e->model->class_count; ++k) {
            Pair p = {e, i, k, 0U};
            check_clearance(&p);
            check_creepage(&p);
        }
    }
}
