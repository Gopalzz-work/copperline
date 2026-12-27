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

/* What a rule compares, and thus which copper without a known shape has no effect on it. A zone without a fill is not in
 * this list: for each rule, zone_proof says which proof there is for it. OPEN is a hatched drawing here. */
typedef enum {
    /* Each copper has an effect. */
    TAKES_NONE = 0,
    /* Only copper with a net. A text or another drawing without a net is not in the definition of the
     * rule, and the fill of a zone in the file already goes around it. */
    NETS = TEXT,
    /* The planes and the vias of the nets that it reads. A drawing of another net has no effect on this
     * copper. But a zone of another net can be the plane at a place, or an island in an opening. */
    PLANES = TEXT | OPEN,
    /* The rule itself looks for drawings and for texts, at the place that has an effect and not in all of the area
     * that it reads. */
    LOOKS = PLANES,
    /* The same, but only at a distance that is not larger than the value. */
    NEAREST = PLANES | 128,
    /* The copper of the nets that it reads, from one end to the other one, and nothing beside it. */
    WAYS = PLANES | 256,
    /* No copper: values, marks, and the bodies and the sides of parts. */
    TAKES_ALL = TEXT | OPEN | CUT,
    /* The rule itself looks at each object of each kind: see measure_isolation_known.c. */
    SIDES = TAKES_ALL | 64,
    /* Only the layers that are planes. The rule itself compares the size of each zone without a fill and of all
     * counterbores, so a small one has no effect, also when its net has a name in the answer. */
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
    ANY = UP | DOWN,
    /* The rule itself looks for zones without a fill and hatched drawings, and it gives a value that they cannot change.
     * But a new fill of an old zone can change the value in each direction. */
    SEEN = 4
} Change;

enum {
    WHOLE = -1,
    FIELD = -2,  /* Ten times the thickness of the board: see edge_reach in measure_levels.c. */
    HEIGHTS = 10
};

/* The condition for one rule. more is the effect of copper that is there and that the reader does not know:
 * a zone without a fill, a hatched drawing or a text. less is the effect of copper that is not there, near
 * a counterbore. steps are the shared steps that must be complete for a value. A rule with 0 has only steps of its own, and its file gives no value without them.
 *
 * near is the distance around the objects of the obligation in which a plane or a ground net has an effect.
 * A longer way or a farther copper than the value has no effect on a value in millimetres that this
 * distance has space for. The other rules look only beneath or beside the objects. With WHOLE, copper of the
 * same net has an effect anywhere on the board: the rule follows it, or its definition has all of it. */
typedef struct {
    CpOblRuleId rule;
    Takes takes;
    Change more;
    Change less;
    unsigned steps;
    int32_t near;
} Condition;

static const Condition conditions[] = {
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, NETS, DOWN, UP, (unsigned)ROUTED | (unsigned)EDGE, WHOLE},
    {CP_OBL_CRITICAL_GUARD_RING_GAPS, NETS, ANY, ANY, (unsigned)ROUTED, WHOLE},
    {CP_OBL_CRITICAL_LAYERS, NETS, UP, DOWN, (unsigned)ROUTED, WHOLE},
    {CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, NETS, DOWN, UP, (unsigned)ROUTED | (unsigned)EDGE, WHOLE},
    {CP_OBL_CRITICAL_SPACING, NEAREST, DOWN, UP, (unsigned)ROUTED | (unsigned)NEAR, 0},
    {CP_OBL_CURRENT_COPPER_WIDTH, NETS, UP, DOWN, (unsigned)COPPER, WHOLE},
    {CP_OBL_CURRENT_DENSITY, NETS, ANY, ANY, (unsigned)COPPER, WHOLE},
    /* The value is the temperature of the air, and copper has no effect on it. */
    {CP_OBL_CURRENT_TEMPERATURE, NETS, NO, NO, 0U, WHOLE},
    {CP_OBL_CURRENT_VOLTAGE_DROP, NETS, DOWN, UP, (unsigned)COPPER, WHOLE},
    {CP_OBL_CURRENT_VIA_COUNT, NETS, ANY, ANY, (unsigned)COPPER, WHOLE},
    {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, PLANES, ANY, ANY, (unsigned)LOOP | (unsigned)COPPER, WHOLE},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, WAYS, ANY, ANY, (unsigned)LAYERS | (unsigned)COPPER, 10},
    {CP_OBL_DECOUPLING_PIN_DISTANCE, NETS, DOWN, UP, (unsigned)NEAR, WHOLE},
    {CP_OBL_DECOUPLING_THIN_CONNECTION, NETS, ANY, ANY, 0U, WHOLE},
    {CP_OBL_DECOUPLING_VALUE_ORDER, TAKES_ALL, NO, NO, (unsigned)NEAR, WHOLE},
    {CP_OBL_DECOUPLING_VALUE_RATIO, TAKES_ALL, NO, NO, 0U, WHOLE},
    {CP_OBL_GENERAL_DISTANCE, NETS, NO, UP, 0U, WHOLE},
    {CP_OBL_GENERAL_TRACE_LENGTH, NETS, NO, ANY, (unsigned)ROUTED, WHOLE},
    {CP_OBL_GENERAL_VIA_COUNT, COUNTS, NO, NO, (unsigned)ROUTED, WHOLE},
    {CP_OBL_HEAT_COPPER_AREA, NETS, UP, DOWN, 0U, WHOLE},
    {CP_OBL_HEAT_PAD_VIAS, NETS, UP, DOWN, 0U, WHOLE},
    {CP_OBL_HEAT_PLANE_CONTACT, NETS, UP, ANY, 0U, WHOLE},
    {CP_OBL_HEAT_SENSITIVE_DISTANCE, TAKES_ALL, NO, NO, (unsigned)PART, WHOLE},
    {CP_OBL_HEAT_TEMPERATURE, NETS, NO, NO, 0U, WHOLE},
    {CP_OBL_IMPEDANCE_DIFFERENTIAL, LOOKS, ANY, ANY,
     (unsigned)ROUTED | (unsigned)PLANE | (unsigned)LAYERS | (unsigned)PAIR, FIELD},
    {CP_OBL_IMPEDANCE_SINGLE, LOOKS, ANY, ANY,
     (unsigned)ROUTED | (unsigned)PLANE | (unsigned)LAYERS, FIELD},
    {CP_OBL_IMPEDANCE_TRACE_WIDTH, NETS, NO, ANY, (unsigned)ROUTED, FIELD},
    {CP_OBL_ISOLATION_BRIDGES, SIDES, ANY, ANY, 0U, WHOLE},
    {CP_OBL_ISOLATION_CLEARANCE, SIDES, DOWN, UP, 0U, WHOLE},
    {CP_OBL_ISOLATION_CREEPAGE, SIDES, DOWN, ANY, (unsigned)EDGE, WHOLE},
    {CP_OBL_MATCHING_GROUP_SPREAD, NETS, NO, ANY, (unsigned)ROUTED, WHOLE},
    {CP_OBL_MATCHING_LAYERS, NETS, UP, DOWN, (unsigned)ROUTED, WHOLE},
    {CP_OBL_MATCHING_PAIR_SKEW, NETS, NO, ANY, (unsigned)ROUTED, WHOLE},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, COUNTS, NO, NO, (unsigned)ROUTED, WHOLE},
    {CP_OBL_MECHANICS_COURTYARD_OVERLAPS, TAKES_ALL, NO, NO, 0U, WHOLE},
    {CP_OBL_MECHANICS_HEIGHT, TAKES_ALL, NO, NO, 0U, WHOLE},
    {CP_OBL_MECHANICS_LOCK_OFFSET, TAKES_ALL, NO, NO, 0U, WHOLE},
    {CP_OBL_MECHANICS_POLARITY, TAKES_ALL, NO, NO, 0U, WHOLE},
    {CP_OBL_MECHANICS_TEST_ACCESS, PADS, DOWN, UP, 0U, WHOLE},
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, NETS, DOWN, UP, (unsigned)EDGE, 0},
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, PADS, DOWN, UP, (unsigned)NEAR, 10},
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, NETS, DOWN, UP, 0U, 0},
    {CP_OBL_OSCILLATOR_GROUND_GAPS, PLANES, ANY, ANY, (unsigned)COPPER, 5},
    {CP_OBL_OSCILLATOR_OTHER_SIDE, TAKES_ALL, NO, NO, 0U, WHOLE},
    {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, PLANES, ANY, ANY, (unsigned)PLANE | (unsigned)COPPER, 10},
    {CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, NETS, ANY, ANY, 0U, 0},
    {CP_OBL_OSCILLATOR_SIGNALS_BENEATH, NETS, ANY, ANY, 0U, 5},
    {CP_OBL_PAIR_GAP, NETS, ANY, ANY, (unsigned)ROUTED | (unsigned)PAIR, WHOLE},
    {CP_OBL_PAIR_SPACING, NEAREST, DOWN, UP, (unsigned)ROUTED | (unsigned)NEAR, 0},
    {CP_OBL_PAIR_UNCOUPLED_LENGTH, NETS, ANY, ANY, (unsigned)ROUTED, WHOLE},
    {CP_OBL_PAIR_UNPAIRED_VIAS, COUNTS, NO, NO, (unsigned)ROUTED, WHOLE},
    {CP_OBL_PAIR_WIDTH, NETS, NO, ANY, (unsigned)ROUTED, WHOLE},
    {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, WAYS, SEEN, UP, 0U, WHOLE},
    {CP_OBL_PROTECTION_FILTER_COUPLING, LOOKS, ANY, ANY, (unsigned)PART, WHOLE},
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, WAYS, ANY, ANY, (unsigned)LAYERS | (unsigned)COPPER, 10},
    {CP_OBL_PROTECTION_PATH_ORDER, WAYS, ANY, ANY, (unsigned)ROUTED, WHOLE},
    {CP_OBL_PROTECTION_SIDE_BRANCH, WAYS, ANY, ANY, (unsigned)ROUTED, WHOLE},
    {CP_OBL_PROTECTION_TRACE_WIDTH, WAYS, UP, DOWN, (unsigned)LAYERS | (unsigned)COPPER, WHOLE},
    {CP_OBL_RETURN_GROUND_SPLITS, NETS, ANY, ANY, (unsigned)LAYERS | (unsigned)COPPER, WHOLE},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, PLANES, ANY, ANY, (unsigned)ROUTED | (unsigned)LAYERS, WHOLE},
    {CP_OBL_RETURN_MISSING_GROUND_VIA, PLANES, ANY, ANY, (unsigned)ROUTED | (unsigned)LAYERS, WHOLE},
    {CP_OBL_RETURN_PLANE_CROSSINGS, PLANES, ANY, ANY,
     (unsigned)ROUTED | (unsigned)PLANE | (unsigned)LAYERS, FIELD},
    {CP_OBL_RETURN_UNCONNECTED_COPPER, NETS, UP, ANY, 0U, WHOLE},
    {CP_OBL_SENSE_OFF_PAD_STARTS, NETS, ANY, ANY, 0U, WHOLE},
    {CP_OBL_SENSE_PARTS_BETWEEN, NETS, ANY, ANY, 0U, WHOLE},
    {CP_OBL_SENSE_UNPAIRED_LENGTH, NETS, ANY, ANY, 0U, WHOLE},
    {CP_OBL_STACKUP_ASYMMETRY, LAYERS_ONLY, ANY, ANY, 0U, WHOLE},
    {CP_OBL_STACKUP_PLANE_DISTANCE, LAYERS_ONLY, ANY, ANY, (unsigned)LAYERS, WHOLE},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, PLANES, ANY, ANY, (unsigned)ROUTED | (unsigned)PLANE, 10},
    {CP_OBL_SWITCHING_LOOP_LAYERS, NETS, ANY, ANY, (unsigned)COPPER, 20},
    {CP_OBL_SWITCHING_LOOP_LENGTH, NETS, ANY, ANY, (unsigned)COPPER, 20},
    {CP_OBL_SWITCHING_NODE_AREA, NETS, UP, DOWN, (unsigned)ROUTED, WHOLE}};

/* The condition of a rule. A rule that is not in the list can take nothing and has no result. */
static Condition condition_of(CpOblRuleId rule)
{
    Condition found = {rule, TAKES_NONE, ANY, ANY, UINT32_MAX, WHOLE};
    for (size_t i = 0U; i < sizeof conditions / sizeof conditions[0]; ++i) {
        found = conditions[i].rule == rule ? conditions[i] : found;
    }
    return found;
}

/* The proof for a zone without a fill. A rule with another value has no proof: see measure_unfilled.c. */
static CpMeasureZoneProof zone_proof(Takes takes)
{
    switch (takes) {
    case NETS:
        return CP_MEASURE_ZONE_NETS;
    case WAYS:
        return CP_MEASURE_ZONE_NAMES;
    case NEAREST:
        return CP_MEASURE_ZONE_DISTANCE;
    case SIDES:
        return CP_MEASURE_ZONE_SIDES;
    case LAYERS_ONLY:
        return CP_MEASURE_ZONE_LAYERS;
    case TAKES_ALL:
    case PADS:
    case COUNTS:
        return CP_MEASURE_ZONE_NOTHING;
    case TAKES_NONE:
    case PLANES:
    default:
        return CP_MEASURE_ZONE_COUNTS;
    }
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
    return (bool)(cp_measure_in_reach(m, strange)
                  && ((strange->read && (strange->kind & (unsigned)takes) == 0U) || has_name(m, strange)));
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

/* The kinds of all copper without a known shape that can have an effect on this answer. zone is true if one of them
 * is a zone without a fill. */
static unsigned kinds_of_answer(CpMeasure *m, Takes takes, bool *zone)
{
    const CpMeasureZoneProof proof = zone_proof(takes);
    unsigned kinds = m->stranges.full & ~(unsigned)takes;
    kinds |= proof != CP_MEASURE_ZONE_NOTHING ? m->stranges.full & (unsigned)OPEN : 0U;
    *zone = cp_measure_zones_count(m, proof);
    kinds |= *zone ? (unsigned)OPEN : 0U;
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        const CpMeasureStrange *strange = &m->stranges.list[i];
        kinds |= !cp_measure_is_unfilled(strange) && has_effect(m, strange, takes) ? strange->kind : 0U;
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

/* With whole, the rule follows its nets on the complete board, so this object can be far from its objects. */
static void say_kinds(CpMeasure *m, unsigned kinds, bool whole)
{
    if ((kinds & (unsigned)CUT) != 0U) {
        cp_measure_say(m, "A counterbore or a countersink can cut copper of this check. Its size and depth "
                          "are not known, so the copper there is not known.");
    } else if ((kinds & (unsigned)OPEN) != 0U) {
        cp_measure_say(m, "A zone without a fill or a hatched drawing can have an effect on this check.");
    } else {
        cp_measure_say(m, "A text or another drawing on copper can have an effect on this check. Its shape "
                          "is not known.");
    }
    if (whole) {
        cp_measure_say(m, "This check uses its nets on the complete board, so such an object also counts far away.");
    }
}

/* The file can mark a zone as filled that has no copper. KiCad writes this if the zone has no space for copper, but
 * other programs write it for a zone that nobody filled, so it proves nothing. The note says what to do. */
static void say_empty(CpMeasure *m, bool zone)
{
    bool found = zone;
    for (uint32_t i = 0U; (m->unknown & (unsigned)OPEN) != 0U && !found && i < m->stranges.count; ++i) {
        found = cp_measure_is_unfilled(&m->stranges.list[i]);
    }
    if (found) {
        cp_measure_say(m, "Fill the zones in KiCad first. If KiCad filled a zone and it has no copper, there is no space for it. Remove this zone.");
    }
}

/* All steps of the rule are complete. */
static bool has_steps(const CpMeasure *m, const Condition *condition)
{
    return (bool)((condition->steps & ~(m->shown & ~m->missed)) == 0U);
}

/* A net, a pin, a via or a piece of copper is only the name of the trace for these rules. The other rules with a
 * distance measure from the named copper itself. */
static bool follows_nets(CpOblRuleId rule)
{
    return (bool)(cp_obl_rule(rule)->family == CP_OBL_FAMILY_IMPEDANCE || rule == CP_OBL_CRITICAL_SPACING
                  || rule == CP_OBL_PAIR_SPACING || rule == CP_OBL_RETURN_PLANE_CROSSINGS
                  || rule == CP_OBL_SWITCHING_FEEDBACK_DISTANCE);
}

void cp_measure_prove_area(CpMeasure *m, CpOblRuleId rule)
{
    const int32_t near = condition_of(rule).near;
    const uint32_t count = m->stack.copper_count;
    CpMeasureReach reach = {.nets = follows_nets(rule),
                            .near = near >= 0 ? (int64_t)near * CP_OBL_SCALE : -1};
    if (near == (int32_t)FIELD && count > 1U) {
        reach.near = (int64_t)HEIGHTS * cp_measure_stack_between(&m->stack, 0U, count - 1U);
    }
    cp_measure_reach_start(m, &reach);
    m->unread = condition_of(rule).takes == COUNTS ? (unsigned)OPEN : 0U;
}

/* A value in millimetres shows how far away copper can have an effect. Without a value, this is not known. */
static void check_area(CpMeasure *m, const Condition *condition)
{
    const CpOblMeasurement *value = &m->answer->value;
    const bool length = (bool)(cp_obl_rule(condition->rule)->quantity == CP_OBL_LENGTH);
    /* If a rule found nothing, it looked only between its objects, and all these places are in the area. */
    m->reach.to_value = (bool)(m->reach.set && condition->near > 0 && length && value->has_value && !value->absent);
    if (value->absent || (condition->near > 0 && !value->has_value && !value->none_found)) {
        m->reach.set = false;
    } else if (condition->near > 0 && length) {
        cp_measure_reach_to(m, value->high + value->error);
    } else {
        /* The rule looks only beneath or beside its objects, or it knows the length itself. */
    }
}

void cp_measure_prove(CpMeasure *m, CpOblRuleId rule)
{
    const Condition condition = condition_of(rule);
    check_area(m, &condition);
    const CpOblMeasurement *value = &m->answer->value;
    bool zone = false;
    const unsigned kinds = kinds_of_answer(m, condition.takes, &zone);
    const bool said = value->incomplete;
    if ((value->has_value || value->none_found) && !value->incomplete && value->skipped == 0U
        && value->examined > 0U && !has_steps(m, &condition)) {
        cp_measure_incomplete(m, "A step of this check has no result, so its value is not proven.");
    }
    if (kinds == 0U) {
        return;
    }
    if (!said) {
        say_kinds(m, kinds, (bool)(condition.near == (int32_t)WHOLE));
    }
    if ((kinds & (unsigned)OPEN) != 0U) {
        say_empty(m, zone);
    }
    if (can_repair(&condition, change_of(&condition, kinds))) {
        cp_measure_give_up(m, "");
    } else {
        cp_measure_incomplete(m, "");
    }
}

/* The fill of the zones is older than the last edit, so there can be more copper or less copper. */
bool cp_measure_old_fill_repairs(CpOblRuleId rule)
{
    const Condition condition = condition_of(rule);
    if (condition.more == NO && condition.less == NO) {
        return false; /* No copper has an effect. */
    }
    /* A new fill has more copper at one place and less copper at another one. */
    return can_repair(&condition, condition.more == SEEN ? (unsigned)ANY
                                                         : (unsigned)condition.more | (unsigned)condition.less);
}

void cp_measure_prove_start(CpMeasure *m)
{
    m->shown = 0U;
    m->missed = 0U;
    m->unknown = 0U;
    m->unread = 0U;
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        m->stranges.list[i].read = false;
        m->stranges.list[i].named = false;
    }
}
