#include "measure_text.h"
#include "measure_work.h"

/* The condition for each result: all copper that can have an effect on the value has a shape that the
 * reader knows exactly.
 *
 * Each measurement keeps a list of all nets and areas that it read, because an edit there makes its
 * answer old. So this list has everything that can have an effect on the value. This file compares it
 * with the objects of the board that have copper without a known shape. If one of them is there, the
 * answer has no value, so it neither passes nor fails. A rule can only take such an object if this file
 * says why the object has no effect on it, or that the rule itself looks for it. A new kind of object, a
 * new rule or a case that nobody thought of thus gives no result. */

/* ---- The objects without a known shape ------------------------------------------------------- */

static void add_strange(CpMeasureStranges *list, const CpMeasureStrange *strange)
{
    if (list->count >= (uint32_t)CP_MEASURE_STRANGES) {
        list->full |= strange->kind;
        return;
    }
    list->list[list->count] = *strange;
    list->count++;
}

static bool on_copper(const CpMeasure *m, CpBoardLayerSet layers)
{
    return cp_board_layer_overlap(layers, cp_measure_layer_set(cp_measure_all_layers(m)));
}

/* Add each net and each part with copper that a counterbore can cut. The depth and the size of a
 * counterbore are not in the index, so it can cut each layer of the hole. */
static void add_cut(CpMeasure *m, const CpMeasureStrange *hole)
{
    CpMeasureStrange cut = *hole;
    for (cut.net = 0U; cut.net < m->index->net_count; ++cut.net) {
        const CpBoardNet *record = &m->index->nets[cut.net];
        bool near = false;
        for (uint32_t i = 0U; !near && i < record->item_count; ++i) {
            CpBoardFacts facts;
            near = (bool)(cp_board_facts(m->index, m->index->net_items[record->first_item + i],
                                         &facts)
                          && cp_board_layer_overlap(facts.layers, hole->layers)
                          && cp_measure_boxes_touch(facts.box, hole->box));
        }
        if (near) {
            add_strange(&m->stranges, &cut);
        }
    }
    cut.net = CP_BOARD_NONE;
    for (cut.part = 0U; cut.part < m->index->counts.footprints; ++cut.part) {
        const CpBoardFootprint *record = &m->index->footprints[cut.part];
        bool near = false;
        for (uint32_t i = 0U; !near && i < record->pad_count; ++i) {
            const CpBoardPad *pad = &m->index->pads[record->first_pad + i];
            near = (bool)(cp_board_layer_overlap(pad->layers, hole->layers)
                          && cp_measure_boxes_touch(pad->box, hole->box));
        }
        if (near) {
            add_strange(&m->stranges, &cut);
        }
    }
}

static void add_holes(CpMeasure *m)
{
    const uint32_t pads = m->index->counts.pads;
    for (uint32_t i = 0U; i < pads + m->index->counts.vias; ++i) {
        const CpBoardRef ref = i < pads ? (CpBoardRef){CP_BOARD_KIND_PAD, i}
                                        : (CpBoardRef){CP_BOARD_KIND_VIA, i - pads};
        CpBoardFacts facts;
        if (cp_measure_is_machined(m->index, ref) && cp_board_facts(m->index, ref, &facts)) {
            const CpMeasureStrange hole = {
                CP_MEASURE_STRANGE_CUT, ref, CP_BOARD_NONE, CP_BOARD_NONE, facts.layers,
                cp_measure_larger_box(facts.box, (int64_t)CP_MEASURE_MACHINED_MORE), false};
            add_strange(&m->stranges, &hole);
            add_cut(m, &hole);
        }
    }
}

/* A pad with a drawing of its own, or a drawing. */
static bool is_hatched(CpMeasure *m, CpBoardRef ref, CpBoardLayer layer)
{
    const CpBoardCopper *copper = ref.kind == CP_BOARD_KIND_PAD
        ? cp_board_copper_at(m->index, ref, layer) : NULL;
    if (ref.kind == CP_BOARD_KIND_PAD && (copper == NULL || copper->primitive_count == 0U)) {
        return false;
    }
    cp_geom_shapes_clear(&m->others);
    return (bool)(cp_geom_board_shapes(m->index, ref, layer, &m->others) != CP_GEOM_OK
                  || m->others.hatched > 0U);
}

static bool is_open(CpMeasure *m, CpBoardRef ref, CpBoardLayerSet layers)
{
    if (ref.kind == CP_BOARD_KIND_ZONE) {
        const CpBoardZone *zone = &m->index->zones[ref.index];
        return (bool)(!zone->rule_area && zone->fill_count == 0U);
    }
    bool open = false;
    for (uint32_t i = 0U; !open && i < m->index->copper_count; ++i) {
        open = (bool)(cp_board_layer_has(layers, (CpBoardLayer)i)
                      && is_hatched(m, ref, (CpBoardLayer)i));
    }
    return open;
}

/* A zone without a fill, and a hatched drawing. */
static void add_open(CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    if (cp_board_facts(m->index, ref, &facts) && on_copper(m, facts.layers)
        && is_open(m, ref, facts.layers)) {
        const CpMeasureStrange open = {CP_MEASURE_STRANGE_OPEN, ref, facts.net, CP_BOARD_NONE,
                                       facts.layers, facts.box, false};
        add_strange(&m->stranges, &open);
    }
}

/* A text, a barcode, a table, a dimension or an image on a copper layer. */
static void add_texts(CpMeasure *m)
{
    const CpBoardIndex *index = m->index;
    const CpBoardBox all = {{INT32_MIN, INT32_MIN}, {INT32_MAX, INT32_MAX}};
    for (uint32_t i = 0U; i < index->counts.labels; ++i) {
        const CpBoardLabel *label = &index->labels[i];
        if (!label->hidden && label->layer < (CpBoardLayer)index->copper_count) {
            const CpMeasureStrange text = {
                CP_MEASURE_STRANGE_TEXT, {CP_BOARD_KIND_LABEL, i}, CP_BOARD_NONE, CP_BOARD_NONE,
                cp_measure_layer_set(1U << label->layer), cp_measure_text_box(index, label), false};
            add_strange(&m->stranges, &text);
        }
    }
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        const CpBoardOther *other = &index->others[i];
        if (cp_measure_has_copper(index, other)) {
            const CpMeasureStrange object = {
                CP_MEASURE_STRANGE_TEXT, {CP_BOARD_KIND_OTHER, i}, CP_BOARD_NONE, CP_BOARD_NONE,
                cp_measure_layer_set(1U << other->layer), all, false};
            add_strange(&m->stranges, &object);
        }
    }
}

/* The same for each order of the file. */
static uint64_t hash_of(const CpMeasure *m, const CpMeasureStrange *strange)
{
    uint64_t hash = cp_measure_mixed(strange->kind, strange->net == CP_BOARD_NONE ? 0U
        : cp_measure_net_name(m->index, strange->net));
    hash = cp_measure_mixed(hash, strange->part == CP_BOARD_NONE ? 0U
        : cp_measure_part_name(m->index, strange->part));
    hash = cp_measure_mixed(hash, strange->layers.bits[0]);
    hash = cp_measure_mixed(hash, (uint32_t)strange->box.min.x);
    hash = cp_measure_mixed(hash, (uint32_t)strange->box.min.y);
    hash = cp_measure_mixed(hash, (uint32_t)strange->box.max.x);
    return cp_measure_mixed(hash, (uint32_t)strange->box.max.y);
}

void cp_measure_read_stranges(CpMeasure *m)
{
    uint64_t hash = 0U;
    m->stranges.count = 0U;
    m->stranges.full = 0U;
    add_holes(m);
    for (uint32_t i = 0U; i < m->index->counts.zones; ++i) {
        add_open(m, (CpBoardRef){CP_BOARD_KIND_ZONE, i});
    }
    for (uint32_t i = 0U; i < m->index->counts.shapes; ++i) {
        add_open(m, (CpBoardRef){CP_BOARD_KIND_SHAPE, i});
    }
    for (uint32_t i = 0U; i < m->index->counts.pads; ++i) {
        add_open(m, (CpBoardRef){CP_BOARD_KIND_PAD, i});
    }
    add_texts(m);
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        hash += hash_of(m, &m->stranges.list[i]);
    }
    if (hash != m->stranges.hash) {
        /* An answer does not name these objects in its list. Each answer before this round is old. */
        m->history.start = m->history.round;
        m->stranges.hash = hash;
    }
}

/* ---- What each rule can take ------------------------------------------------------------------ */

enum {
    CUT = CP_MEASURE_STRANGE_CUT,
    OPEN = CP_MEASURE_STRANGE_OPEN,
    TEXT = CP_MEASURE_STRANGE_TEXT,
    ROUTED = CP_MEASURE_STEP_ROUTED,
    NEAR = CP_MEASURE_STEP_NEAR,
    EDGE = CP_MEASURE_STEP_EDGE,
    PLANE = CP_MEASURE_STEP_PLANE,
    LAYERS = CP_MEASURE_STEP_LAYERS,
    PAIR = CP_MEASURE_STEP_PAIR,
    LOOP = CP_MEASURE_STEP_LOOP,
    PART = CP_MEASURE_STEP_PART,
    COPPER = CP_MEASURE_STEP_COPPER
};

/* What a rule compares, and thus which copper without a known shape has no effect on it. */
typedef enum {
    /* Each copper has an effect. */
    TAKES_NONE = 0,
    /* Only copper with a net. A text or another drawing without a net is not in the definition of the
     * rule, and the fill of a zone in the file already goes around it. */
    NETS = TEXT,
    /* The planes and the vias of the nets that it names. A zone of another net has no effect on this
     * copper, and cp_measure_reads_copper looks at the zones of the named nets. */
    PLANES = TEXT | OPEN,
    /* The rule itself looks for zones without a fill and for texts, at the place that has an effect and
     * not in all of the area that it reads. */
    LOOKS = PLANES,
    /* No copper: values, marks, and the bodies and the sides of parts. */
    TAKES_ALL = TEXT | OPEN | CUT
} Takes;

/* The condition for one rule. steps are the shared steps that must be complete for a value. A rule with
 * 0 has only steps of its own, and its file gives no value without them. */
typedef struct {
    CpOblRuleId rule;
    Takes takes;
    unsigned steps;
} Condition;

/* The condition of a rule. A rule that is not in the list can take nothing and has no result. */
static Condition condition_of(CpOblRuleId rule)
{
    static const Condition conditions[] = {
        {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, NETS, (unsigned)ROUTED | (unsigned)EDGE},
        {CP_OBL_CRITICAL_GUARD_RING_GAPS, NETS, (unsigned)ROUTED},
        {CP_OBL_CRITICAL_LAYERS, NETS, (unsigned)ROUTED},
        {CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, NETS, (unsigned)ROUTED | (unsigned)EDGE},
        {CP_OBL_CRITICAL_SPACING, LOOKS, (unsigned)ROUTED | (unsigned)NEAR},
        {CP_OBL_CURRENT_COPPER_WIDTH, NETS, (unsigned)COPPER},
        {CP_OBL_CURRENT_DENSITY, NETS, (unsigned)COPPER},
        {CP_OBL_CURRENT_TEMPERATURE, NETS, (unsigned)COPPER},
        {CP_OBL_CURRENT_VOLTAGE_DROP, NETS, (unsigned)COPPER},
        {CP_OBL_CURRENT_VIA_COUNT, NETS, (unsigned)COPPER},
        {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, PLANES, (unsigned)LOOP | (unsigned)COPPER},
        {CP_OBL_DECOUPLING_OWN_GROUND_VIA, PLANES, (unsigned)LAYERS | (unsigned)COPPER},
        {CP_OBL_DECOUPLING_PIN_DISTANCE, NETS, (unsigned)NEAR},
        {CP_OBL_DECOUPLING_THIN_CONNECTION, NETS, 0U},
        {CP_OBL_DECOUPLING_VALUE_ORDER, TAKES_ALL, (unsigned)NEAR},
        {CP_OBL_DECOUPLING_VALUE_RATIO, TAKES_ALL, 0U},
        {CP_OBL_GENERAL_DISTANCE, NETS, 0U},
        {CP_OBL_GENERAL_TRACE_LENGTH, NETS, (unsigned)ROUTED},
        {CP_OBL_GENERAL_VIA_COUNT, NETS, (unsigned)ROUTED},
        {CP_OBL_HEAT_COPPER_AREA, NETS, 0U},
        {CP_OBL_HEAT_PAD_VIAS, NETS, 0U},
        {CP_OBL_HEAT_PLANE_CONTACT, NETS, 0U},
        {CP_OBL_HEAT_SENSITIVE_DISTANCE, TAKES_ALL, (unsigned)PART},
        {CP_OBL_HEAT_TEMPERATURE, NETS, 0U},
        {CP_OBL_IMPEDANCE_DIFFERENTIAL, LOOKS,
         (unsigned)ROUTED | (unsigned)PLANE | (unsigned)LAYERS | (unsigned)PAIR},
        {CP_OBL_IMPEDANCE_SINGLE, LOOKS, (unsigned)ROUTED | (unsigned)PLANE | (unsigned)LAYERS},
        {CP_OBL_IMPEDANCE_TRACE_WIDTH, NETS, (unsigned)ROUTED},
        {CP_OBL_ISOLATION_BRIDGES, LOOKS, 0U},
        {CP_OBL_ISOLATION_CLEARANCE, TAKES_NONE, 0U},
        {CP_OBL_ISOLATION_CREEPAGE, TAKES_NONE, (unsigned)EDGE},
        {CP_OBL_MATCHING_GROUP_SPREAD, NETS, (unsigned)ROUTED},
        {CP_OBL_MATCHING_LAYERS, NETS, (unsigned)ROUTED},
        {CP_OBL_MATCHING_PAIR_SKEW, NETS, (unsigned)ROUTED},
        {CP_OBL_MATCHING_VIA_DIFFERENCE, NETS, (unsigned)ROUTED},
        {CP_OBL_MECHANICS_COURTYARD_OVERLAPS, TAKES_ALL, 0U},
        {CP_OBL_MECHANICS_HEIGHT, TAKES_ALL, 0U},
        {CP_OBL_MECHANICS_LOCK_OFFSET, TAKES_ALL, 0U},
        {CP_OBL_MECHANICS_POLARITY, TAKES_ALL, 0U},
        {CP_OBL_MECHANICS_TEST_ACCESS, NETS, 0U},
        {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, NETS, (unsigned)EDGE},
        {CP_OBL_OSCILLATOR_CHIP_DISTANCE, NETS, (unsigned)NEAR},
        {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, NETS, 0U},
        {CP_OBL_OSCILLATOR_GROUND_GAPS, PLANES, (unsigned)COPPER},
        {CP_OBL_OSCILLATOR_OTHER_SIDE, TAKES_ALL, 0U},
        {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, PLANES, (unsigned)PLANE | (unsigned)COPPER},
        {CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, NETS, 0U},
        {CP_OBL_OSCILLATOR_SIGNALS_BENEATH, NETS, 0U},
        {CP_OBL_PAIR_GAP, NETS, (unsigned)ROUTED | (unsigned)PAIR},
        {CP_OBL_PAIR_SPACING, LOOKS, (unsigned)ROUTED | (unsigned)NEAR},
        {CP_OBL_PAIR_UNCOUPLED_LENGTH, NETS, (unsigned)ROUTED},
        {CP_OBL_PAIR_UNPAIRED_VIAS, NETS, (unsigned)ROUTED},
        {CP_OBL_PAIR_WIDTH, NETS, (unsigned)ROUTED},
        {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, NETS, 0U},
        {CP_OBL_PROTECTION_FILTER_COUPLING, LOOKS, (unsigned)PART},
        {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, NETS, (unsigned)LAYERS | (unsigned)COPPER},
        {CP_OBL_PROTECTION_PATH_ORDER, NETS, (unsigned)ROUTED},
        {CP_OBL_PROTECTION_SIDE_BRANCH, NETS, (unsigned)ROUTED},
        {CP_OBL_PROTECTION_TRACE_WIDTH, NETS, (unsigned)COPPER},
        {CP_OBL_RETURN_GROUND_SPLITS, NETS, (unsigned)LAYERS | (unsigned)COPPER},
        {CP_OBL_RETURN_GROUND_VIA_DISTANCE, PLANES, (unsigned)ROUTED | (unsigned)LAYERS},
        {CP_OBL_RETURN_MISSING_GROUND_VIA, PLANES, (unsigned)ROUTED | (unsigned)LAYERS},
        {CP_OBL_RETURN_PLANE_CROSSINGS, PLANES,
         (unsigned)ROUTED | (unsigned)PLANE | (unsigned)LAYERS},
        {CP_OBL_RETURN_UNCONNECTED_COPPER, NETS, 0U},
        {CP_OBL_SENSE_OFF_PAD_STARTS, NETS, 0U},
        {CP_OBL_SENSE_PARTS_BETWEEN, NETS, 0U},
        {CP_OBL_SENSE_UNPAIRED_LENGTH, NETS, 0U},
        {CP_OBL_STACKUP_ASYMMETRY, LOOKS, 0U},
        {CP_OBL_STACKUP_PLANE_DISTANCE, LOOKS, (unsigned)LAYERS},
        {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, PLANES, (unsigned)ROUTED | (unsigned)PLANE},
        {CP_OBL_SWITCHING_LOOP_LAYERS, NETS, (unsigned)COPPER},
        {CP_OBL_SWITCHING_LOOP_LENGTH, NETS, (unsigned)COPPER},
        {CP_OBL_SWITCHING_NODE_AREA, NETS, (unsigned)ROUTED}};
    Condition found = {rule, TAKES_NONE, UINT32_MAX};
    for (size_t i = 0U; i < sizeof conditions / sizeof conditions[0]; ++i) {
        found = conditions[i].rule == rule ? conditions[i] : found;
    }
    return found;
}

/* ---- The comparison ---------------------------------------------------------------------------- */

static bool has_name(const CpMeasure *m, const CpMeasureStrange *strange)
{
    const CpMeasureNeeds *needs = &m->answer->needs;
    if (strange->part != CP_BOARD_NONE) {
        return cp_measure_needs_net(needs, cp_measure_part_name(m->index, strange->part));
    }
    if (strange->net == CP_BOARD_NONE) {
        return false;
    }
    if (cp_measure_needs_net(needs, cp_measure_net_name(m->index, strange->net))) {
        return true;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        if (cp_board_layer_has(strange->layers, layer)
            && cp_measure_needs_net(needs, cp_measure_layer_name(m->index, strange->net, layer))) {
            return true;
        }
    }
    return false;
}

void cp_measure_reads_strange(CpMeasure *m, CpBoardLayerSet layers, CpBoardBox box)
{
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        CpMeasureStrange *strange = &m->stranges.list[i];
        strange->read = (bool)(strange->read
                               || (cp_board_layer_overlap(layers, strange->layers)
                                   && cp_measure_boxes_touch(box, strange->box)));
    }
}

/* The measurement read the copper at this object. */
static bool has_effect(const CpMeasure *m, const CpMeasureStrange *strange)
{
    return (bool)(strange->read || (m->answer->needs.reads & (unsigned)CP_MEASURE_READ_ALL) != 0U
                  || has_name(m, strange));
}

/* The kinds of all objects that can have an effect on this answer. */
static unsigned kinds_of_answer(const CpMeasure *m)
{
    unsigned kinds = m->stranges.full;
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        const CpMeasureStrange *strange = &m->stranges.list[i];
        kinds |= has_effect(m, strange) ? strange->kind : 0U;
    }
    return kinds;
}

void cp_measure_prove(CpMeasure *m, CpOblRuleId rule)
{
    const Condition condition = condition_of(rule);
    const CpOblMeasurement *value = &m->answer->value;
    const unsigned kinds = kinds_of_answer(m) & ~(unsigned)condition.takes;
    /* Less copper can only make a distance larger, so a value below a minimum is no proof. */
    if ((kinds & (unsigned)CUT) != 0U
        && (!value->incomplete || cp_obl_rule(rule)->bound == CP_OBL_BOUND_MIN)) {
        cp_measure_give_up(m, "A counterbore or a countersink is near the copper of this check. Its size "
                              "and depth are not known, so the copper there is not known.");
    }
    if ((value->has_value || value->none_found) && !value->incomplete && value->skipped == 0U
        && value->examined > 0U && (condition.steps & ~m->shown) != 0U) {
        cp_measure_incomplete(m, "A step of this check has no result, so its value is not proven.");
    }
    if (kinds == 0U || value->incomplete) {
        return;
    }
    cp_measure_incomplete(m, (kinds & (unsigned)OPEN) != 0U
        ? "A zone without a fill or a hatched drawing can have an effect on this check."
        : "A text or another drawing on copper can have an effect on this check. Its shape is not "
          "known.");
}

void cp_measure_prove_start(CpMeasure *m)
{
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        m->stranges.list[i].read = false;
    }
}
