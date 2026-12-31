#include "measure_isolation.h"
#include "measure_text.h"
#include "measure_work.h"

/* The condition for each result: it is the same for each possible form of the copper that the reader does
 * not know exactly.
 *
 * Each measurement keeps a list of all nets and areas that it read, because an edit there makes its
 * answer old. So this list has everything that can have an effect on the value. This file compares it
 * with the objects of the board that have copper without a known shape. If one of them is there, the
 * check does not pass. It fails only if the other copper cannot repair the fault: the table says for each
 * rule in which directions more copper and less copper can change the value. A rule can only take such an
 * object if this file says why the object has no effect on it, or that the rule itself looks for it. A new
 * kind of object, a new rule or a case that nobody thought of thus gives no result. */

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
                cp_measure_larger_box(facts.box, (int64_t)CP_MEASURE_MACHINED_MORE), false, false};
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
    bool open = false;
    for (uint32_t i = 0U; !open && i < m->index->copper_count; ++i) {
        open = (bool)(cp_board_layer_has(layers, (CpBoardLayer)i)
                      && is_hatched(m, ref, (CpBoardLayer)i));
    }
    return open;
}

static void add_open(CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    if (cp_board_facts(m->index, ref, &facts) && on_copper(m, facts.layers)
        && is_open(m, ref, facts.layers)) {
        const CpMeasureStrange open = {CP_MEASURE_STRANGE_OPEN, ref, facts.net, CP_BOARD_NONE,
                                       facts.layers, facts.box, false, false};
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
                cp_measure_layer_set(1U << label->layer), cp_measure_text_box(index, label), false, false};
            add_strange(&m->stranges, &text);
        }
    }
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        const CpBoardOther *other = &index->others[i];
        if (cp_measure_has_copper(index, other)) {
            const CpMeasureStrange object = {
                CP_MEASURE_STRANGE_TEXT, {CP_BOARD_KIND_OTHER, i}, CP_BOARD_NONE, CP_BOARD_NONE,
                cp_measure_layer_set(1U << other->layer), all, false, false};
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
    /* The planes, the vias and the ways of the nets that it reads. A drawing of another net has no effect on this
     * copper, or the rule itself looks for drawings at the place that has an effect. */
    PLANES = TEXT | OPEN,
    /* No copper: values, marks, and the bodies and the sides of parts. */
    TAKES_ALL = TEXT | OPEN | CUT,
    /* The rule itself looks at each object of each kind: see measure_isolation_known.c. */
    SIDES = TAKES_ALL | 64,
    /* Only the layers that are planes. The rule itself compares the size of all counterbores, so a small one has no
     * effect, also when its net has a name in the answer. */
    LAYERS_ONLY = TAKES_ALL | 8,
    /* Only pads. A zone or a drawing has no effect, also when its net has a name in the answer. */
    PADS = TEXT | 32,
    /* Only the vias of a net that is completely routed. Other copper is no via, also when it has the same net.
     * But a counterbore can divide the net. */
    COUNTS = PLANES | 16
} Takes;

/* The directions in which other copper can change a value. */
typedef enum {
    NO = 0,   /* Not at all. For a distance, the rule itself does not use an object that it does not know. A
               * length is that of KiCad: it comes from the tracks and the vias, and not from a zone. */
    UP = 1,   /* Only to a larger value. */
    DOWN = 2, /* Only to a smaller value. */
    ANY = UP | DOWN
} Change;

/* Why the filled copper of a zone never has an effect on a rule. */
static const char values[] = "The rule uses only the values and the nets of parts.";
static const char inputs[] = "The rule uses only the inputs of the obligation.";
/* A pad can lose its copper on a layer, and a fill gives it back. A body can have the copper of its pads. So a board with
 * such a pad also needs the statement for these two reasons. */
static const char bodies[] = "The rule uses only the outlines, the sides, the heights and the marks of parts.";
static const char pads[] = "The rule uses only the pads of parts.";
/* The rule depends on filled copper, planes, connections through copper or the rings of vias. It needs the statement that
 * KiCad filled all zones of this board. */
#define FILLS NULL

/* The condition for one rule. more is the effect of copper that is there and that the reader does not know:
 * a hatched drawing or a text. less is the effect of copper that is not there, near a counterbore. steps are the shared
 * steps that must be complete for a value. A rule with 0 has only steps of its own, and its file gives no value without
 * them. no_fills is the reason why the rule does not depend on fills, or FILLS if it does. In doubt it does.
 *
 * A rule follows its nets, or a plane, as far as they go. So copper of the same net has an effect at each distance: it
 * can connect the copper near the objects to a plane. */
typedef struct {
    CpOblRuleId rule;
    Takes takes;
    Change more;
    Change less;
    unsigned steps;
    const char *no_fills;
} Condition;

/* Each rule with a checker has one row. A new rule without a row does not compile. */
static const Condition conditions[] = {
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, NETS, DOWN, UP, (unsigned)ROUTED | (unsigned)EDGE, FILLS},
    {CP_OBL_CRITICAL_GUARD_RING_GAPS, NETS, ANY, ANY, (unsigned)ROUTED, FILLS},
    {CP_OBL_CRITICAL_LAYERS, NETS, UP, DOWN, (unsigned)ROUTED, FILLS},
    {CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, NETS, DOWN, UP, (unsigned)ROUTED | (unsigned)EDGE, FILLS},
    {CP_OBL_CRITICAL_SPACING, PLANES, DOWN, UP, (unsigned)ROUTED | (unsigned)NEAR, FILLS},
    {CP_OBL_CURRENT_COPPER_WIDTH, NETS, UP, DOWN, (unsigned)COPPER, FILLS},
    {CP_OBL_CURRENT_DENSITY, NETS, ANY, ANY, (unsigned)COPPER, FILLS},
    /* The value is the temperature of the air, and copper has no effect on it. */
    {CP_OBL_CURRENT_TEMPERATURE, NETS, NO, NO, 0U, inputs},
    {CP_OBL_CURRENT_VOLTAGE_DROP, NETS, DOWN, UP, (unsigned)COPPER, FILLS},
    {CP_OBL_CURRENT_VIA_COUNT, NETS, ANY, ANY, (unsigned)COPPER, FILLS},
    {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, PLANES, ANY, ANY, (unsigned)LOOP | (unsigned)COPPER, FILLS},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, PLANES, ANY, ANY, (unsigned)LAYERS | (unsigned)COPPER, FILLS},
    {CP_OBL_DECOUPLING_PIN_DISTANCE, NETS, DOWN, UP, (unsigned)NEAR, pads},
    {CP_OBL_DECOUPLING_THIN_CONNECTION, NETS, ANY, ANY, 0U, FILLS},
    {CP_OBL_DECOUPLING_VALUE_ORDER, PADS, ANY, ANY, (unsigned)NEAR, pads},
    {CP_OBL_DECOUPLING_VALUE_RATIO, TAKES_ALL, NO, NO, 0U, values},
    {CP_OBL_GENERAL_DISTANCE, NETS, NO, UP, 0U, FILLS},
    {CP_OBL_GENERAL_TRACE_LENGTH, NETS, NO, ANY, (unsigned)ROUTED, FILLS},
    {CP_OBL_GENERAL_VIA_COUNT, COUNTS, NO, NO, (unsigned)ROUTED, FILLS},
    {CP_OBL_HEAT_COPPER_AREA, NETS, UP, DOWN, 0U, FILLS},
    {CP_OBL_HEAT_PAD_VIAS, NETS, UP, DOWN, 0U, FILLS},
    {CP_OBL_HEAT_PLANE_CONTACT, NETS, UP, ANY, 0U, FILLS},
    {CP_OBL_HEAT_SENSITIVE_DISTANCE, TAKES_ALL, NO, NO, (unsigned)PART, bodies},
    {CP_OBL_HEAT_TEMPERATURE, NETS, NO, NO, 0U, inputs},
    {CP_OBL_IMPEDANCE_DIFFERENTIAL, PLANES, ANY, ANY,
     (unsigned)ROUTED | (unsigned)PLANE | (unsigned)LAYERS | (unsigned)PAIR, FILLS},
    {CP_OBL_IMPEDANCE_SINGLE, PLANES, ANY, ANY,
     (unsigned)ROUTED | (unsigned)PLANE | (unsigned)LAYERS, FILLS},
    {CP_OBL_IMPEDANCE_TRACE_WIDTH, NETS, NO, ANY, (unsigned)ROUTED, FILLS},
    {CP_OBL_ISOLATION_BRIDGES, SIDES, ANY, ANY, 0U, FILLS},
    {CP_OBL_ISOLATION_CLEARANCE, SIDES, DOWN, UP, 0U, FILLS},
    {CP_OBL_ISOLATION_CREEPAGE, SIDES, DOWN, ANY, (unsigned)EDGE, FILLS},
    {CP_OBL_MATCHING_GROUP_SPREAD, NETS, NO, ANY, (unsigned)ROUTED, FILLS},
    {CP_OBL_MATCHING_LAYERS, NETS, UP, DOWN, (unsigned)ROUTED, FILLS},
    {CP_OBL_MATCHING_PAIR_SKEW, NETS, NO, ANY, (unsigned)ROUTED, FILLS},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, COUNTS, NO, NO, (unsigned)ROUTED, FILLS},
    {CP_OBL_MECHANICS_COURTYARD_OVERLAPS, TAKES_ALL, NO, NO, 0U, bodies},
    {CP_OBL_MECHANICS_HEIGHT, TAKES_ALL, NO, NO, 0U, bodies},
    {CP_OBL_MECHANICS_LOCK_OFFSET, TAKES_ALL, NO, NO, 0U, bodies},
    {CP_OBL_MECHANICS_POLARITY, TAKES_ALL, NO, NO, 0U, bodies},
    {CP_OBL_MECHANICS_TEST_ACCESS, PADS, DOWN, UP, 0U, FILLS},
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, NETS, DOWN, UP, (unsigned)EDGE, FILLS},
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, PADS, DOWN, UP, (unsigned)NEAR, pads},
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, NETS, DOWN, UP, 0U, FILLS},
    {CP_OBL_OSCILLATOR_GROUND_GAPS, PLANES, ANY, ANY, (unsigned)COPPER, FILLS},
    {CP_OBL_OSCILLATOR_OTHER_SIDE, TAKES_ALL, NO, NO, 0U, bodies},
    {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, PLANES, ANY, ANY, (unsigned)PLANE | (unsigned)COPPER, FILLS},
    {CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, NETS, ANY, ANY, 0U, FILLS},
    {CP_OBL_OSCILLATOR_SIGNALS_BENEATH, NETS, ANY, ANY, 0U, FILLS},
    {CP_OBL_PAIR_GAP, NETS, ANY, ANY, (unsigned)ROUTED | (unsigned)PAIR, FILLS},
    {CP_OBL_PAIR_SPACING, PLANES, DOWN, UP, (unsigned)ROUTED | (unsigned)NEAR, FILLS},
    {CP_OBL_PAIR_UNCOUPLED_LENGTH, NETS, ANY, ANY, (unsigned)ROUTED, FILLS},
    {CP_OBL_PAIR_UNPAIRED_VIAS, COUNTS, NO, NO, (unsigned)ROUTED, FILLS},
    {CP_OBL_PAIR_WIDTH, NETS, NO, ANY, (unsigned)ROUTED, FILLS},
    {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, PLANES, NO, UP, 0U, FILLS},
    {CP_OBL_PROTECTION_FILTER_COUPLING, PLANES, ANY, ANY, (unsigned)PART, FILLS},
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, PLANES, ANY, ANY, (unsigned)LAYERS | (unsigned)COPPER, FILLS},
    {CP_OBL_PROTECTION_PATH_ORDER, PLANES, ANY, ANY, (unsigned)ROUTED, FILLS},
    {CP_OBL_PROTECTION_SIDE_BRANCH, PLANES, ANY, ANY, (unsigned)ROUTED, FILLS},
    {CP_OBL_PROTECTION_TRACE_WIDTH, PLANES, UP, DOWN, (unsigned)LAYERS | (unsigned)COPPER, FILLS},
    {CP_OBL_RETURN_GROUND_SPLITS, NETS, ANY, ANY, (unsigned)LAYERS | (unsigned)COPPER, FILLS},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, PLANES, ANY, ANY, (unsigned)ROUTED | (unsigned)LAYERS, FILLS},
    {CP_OBL_RETURN_MISSING_GROUND_VIA, PLANES, ANY, ANY, (unsigned)ROUTED | (unsigned)LAYERS, FILLS},
    {CP_OBL_RETURN_PLANE_CROSSINGS, PLANES, ANY, ANY,
     (unsigned)ROUTED | (unsigned)PLANE | (unsigned)LAYERS, FILLS},
    {CP_OBL_RETURN_UNCONNECTED_COPPER, NETS, UP, ANY, 0U, FILLS},
    {CP_OBL_SENSE_OFF_PAD_STARTS, NETS, ANY, ANY, 0U, FILLS},
    {CP_OBL_SENSE_PARTS_BETWEEN, NETS, ANY, ANY, 0U, FILLS},
    {CP_OBL_SENSE_UNPAIRED_LENGTH, NETS, ANY, ANY, 0U, FILLS},
    {CP_OBL_STACKUP_ASYMMETRY, LAYERS_ONLY, ANY, ANY, 0U, FILLS},
    {CP_OBL_STACKUP_PLANE_DISTANCE, LAYERS_ONLY, ANY, ANY, (unsigned)LAYERS, FILLS},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, PLANES, ANY, ANY, (unsigned)ROUTED | (unsigned)PLANE, FILLS},
    {CP_OBL_SWITCHING_LOOP_LAYERS, NETS, ANY, ANY, (unsigned)COPPER, FILLS},
    {CP_OBL_SWITCHING_LOOP_LENGTH, NETS, ANY, ANY, (unsigned)COPPER, FILLS},
    {CP_OBL_SWITCHING_NODE_AREA, NETS, UP, DOWN, (unsigned)ROUTED, FILLS}};
_Static_assert(sizeof conditions / sizeof conditions[0] == (size_t)CP_OBL_RULE_COUNT - 1U,
               "Each rule but the check of a person has a row in the table.");

/* The condition of a rule. A rule that is not in the list can take nothing and has no result. */
static Condition condition_of(CpOblRuleId rule)
{
    Condition found = {rule, TAKES_NONE, ANY, ANY, UINT32_MAX, FILLS};
    for (size_t i = 0U; i < sizeof conditions / sizeof conditions[0]; ++i) {
        found = conditions[i].rule == rule ? conditions[i] : found;
    }
    return found;
}

bool cp_measure_has_checker(CpOblRuleId rule)
{
    bool found = false;
    for (size_t i = 0U; !found && i < sizeof conditions / sizeof conditions[0]; ++i) {
        found = (bool)(conditions[i].rule == rule);
    }
    return found;
}

const char *cp_measure_no_fills(CpOblRuleId rule)
{
    return condition_of(rule).no_fills;
}

bool cp_measure_fills_known(const CpMeasure *m, CpOblRuleId rule)
{
    const char *reason = condition_of(rule).no_fills;
    return (bool)(m->fills_known
                  || (reason != NULL && ((reason != pads && reason != bodies) || !m->pads_change)));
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

void cp_measure_reads_strange(CpMeasure *m, uint32_t net, CpBoardLayerSet layers, CpBoardBox box)
{
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        CpMeasureStrange *strange = &m->stranges.list[i];
        const bool here = (bool)(cp_board_layer_overlap(layers, strange->layers) && cp_measure_boxes_touch(box, strange->box));
        strange->read = (bool)(strange->read || (here && (net == CP_BOARD_NONE || strange->net == net)));
        strange->named = (bool)(strange->named || (here && net != CP_BOARD_NONE && strange->net == net));
    }
}

/* The measurement read the copper at this object. An object of a net or a part that the measurement read
 * always has an effect. In the areas that it read, the rule can take some kinds. */
static bool has_effect(const CpMeasure *m, const CpMeasureStrange *strange, Takes takes)
{
    if (((unsigned)takes & (unsigned)TAKES_ALL) == (unsigned)TAKES_ALL || (takes == COUNTS && strange->kind != (unsigned)CUT)
        || (takes == PADS && strange->ref.kind != CP_BOARD_KIND_PAD && strange->kind != (unsigned)CUT)) {
        return false;
    }
    return (bool)((strange->read && (strange->kind & (unsigned)takes) == 0U) || strange->named || has_name(m, strange));
}

bool cp_measure_open_near(const CpMeasure *m, uint32_t layer, CpBoardBox box)
{
    bool near = (bool)((m->stranges.full & (unsigned)OPEN) != 0U);
    for (uint32_t i = 0U; !near && i < m->stranges.count; ++i) {
        const CpMeasureStrange *strange = &m->stranges.list[i];
        near = (bool)(strange->kind == (unsigned)OPEN
                      && cp_board_layer_has(strange->layers, (CpBoardLayer)layer)
                      && cp_measure_boxes_touch(strange->box, box));
    }
    return near;
}

/* The kinds of all copper without a known shape that can have an effect on this answer. */
static unsigned kinds_of_answer(const CpMeasure *m, Takes takes)
{
    unsigned kinds = m->stranges.full & ~(unsigned)takes;
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        const CpMeasureStrange *strange = &m->stranges.list[i];
        kinds |= has_effect(m, strange, takes) ? strange->kind : 0U;
    }
    return kinds | m->unknown;
}

/* The change can bring a value from outside of the limits to a place inside. */
static bool can_repair(const Condition *condition, unsigned change)
{
    const CpOblBound bound = cp_obl_rule(condition->rule)->bound;
    if (bound == CP_OBL_BOUND_MIN) {
        return (bool)((change & (unsigned)UP) != 0U);
    }
    return bound == CP_OBL_BOUND_MAX ? (bool)((change & (unsigned)DOWN) != 0U) : (bool)(change != 0U);
}

/* The directions in which the unknown copper of these kinds can change the value. */
static unsigned change_of(const Condition *condition, unsigned kinds)
{
    unsigned change = (kinds & ((unsigned)OPEN | (unsigned)TEXT)) != 0U
        ? (unsigned)condition->more : (unsigned)NO;
    change |= (kinds & (unsigned)CUT) != 0U ? (unsigned)condition->less : (unsigned)NO;
    return change;
}

static void say_kinds(CpMeasure *m, unsigned kinds)
{
    if ((kinds & (unsigned)CUT) != 0U) {
        cp_measure_say(m, "A counterbore or a countersink can cut copper of this check. Its size and depth "
                          "are not known, so the copper there is not known.");
    } else if ((kinds & (unsigned)OPEN) != 0U) {
        cp_measure_say(m, "A hatched drawing can have an effect on this check.");
    } else {
        cp_measure_say(m, "A text or another drawing on copper can have an effect on this check. Its shape "
                          "is not known.");
    }
    cp_measure_say(m, "Such an object in a net of this check also counts far away.");
}

/* All steps of the rule are complete. */
static bool has_steps(const CpMeasure *m, const Condition *condition)
{
    return (bool)((condition->steps & ~(m->shown & ~m->missed)) == 0U);
}

void cp_measure_prove(CpMeasure *m, CpOblRuleId rule)
{
    const Condition condition = condition_of(rule);
    const CpOblMeasurement *value = &m->answer->value;
    const unsigned kinds = kinds_of_answer(m, condition.takes);
    const bool said = value->incomplete;
    if ((value->has_value || value->none_found) && !value->incomplete && value->skipped == 0U
        && value->examined > 0U && !has_steps(m, &condition)) {
        cp_measure_incomplete(m, "A step of this check has no result, so its value is not proven.");
    }
    if (kinds == 0U) {
        return;
    }
    if (!said) {
        say_kinds(m, kinds);
    }
    if (can_repair(&condition, change_of(&condition, kinds))) {
        cp_measure_give_up(m, "");
    } else {
        cp_measure_incomplete(m, "");
    }
}

void cp_measure_prove_start(CpMeasure *m, CpOblRuleId rule)
{
    m->shown = 0U;
    m->missed = 0U;
    m->unknown = 0U;
    m->unread = condition_of(rule).takes == COUNTS ? (unsigned)OPEN : 0U;
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        m->stranges.list[i].read = false;
        m->stranges.list[i].named = false;
    }
}
