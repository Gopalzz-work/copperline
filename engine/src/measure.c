#include "measure.h"
#include "measure_return.h"
#include "measure_work.h"
#include "text.h"

static const CpOblRuleId checkers[] = {
    CP_OBL_DECOUPLING_PIN_DISTANCE,
    CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
    CP_OBL_DECOUPLING_OWN_GROUND_VIA,
    CP_OBL_DECOUPLING_THIN_CONNECTION,
    CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
    CP_OBL_PROTECTION_PATH_ORDER,
    CP_OBL_PROTECTION_SIDE_BRANCH,
    CP_OBL_PROTECTION_TRACE_WIDTH,
    CP_OBL_PROTECTION_GROUND_VIA_DISTANCE,
    CP_OBL_PROTECTION_FILTER_COUPLING,
    CP_OBL_OSCILLATOR_CHIP_DISTANCE,
    CP_OBL_OSCILLATOR_OTHER_SIDE,
    CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE,
    CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
    CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE,
    CP_OBL_OSCILLATOR_GROUND_GAPS,
    CP_OBL_OSCILLATOR_SIGNALS_BENEATH,
    CP_OBL_OSCILLATOR_SIGNAL_DISTANCE,
    CP_OBL_ISOLATION_CLEARANCE,
    CP_OBL_ISOLATION_CREEPAGE,
    CP_OBL_ISOLATION_BRIDGES,
    CP_OBL_MECHANICS_LOCK_OFFSET,
    CP_OBL_MECHANICS_HEIGHT,
    CP_OBL_MECHANICS_COURTYARD_OVERLAPS,
    CP_OBL_MECHANICS_POLARITY,
    CP_OBL_MECHANICS_TEST_ACCESS,
    CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE,
    CP_OBL_CRITICAL_RESET_EDGE_DISTANCE,
    CP_OBL_CRITICAL_LAYERS,
    CP_OBL_CRITICAL_SPACING,
    CP_OBL_DECOUPLING_VALUE_RATIO,
    CP_OBL_DECOUPLING_VALUE_ORDER,
    CP_OBL_SWITCHING_LOOP_LENGTH,
    CP_OBL_SWITCHING_LOOP_LAYERS,
    CP_OBL_SWITCHING_NODE_AREA,
    CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
    CP_OBL_CRITICAL_GUARD_RING_GAPS,
    CP_OBL_STACKUP_PLANE_DISTANCE,
    CP_OBL_STACKUP_ASYMMETRY,
    CP_OBL_RETURN_UNCONNECTED_COPPER,
    CP_OBL_RETURN_PLANE_CROSSINGS,
    CP_OBL_RETURN_MISSING_GROUND_VIA,
    CP_OBL_RETURN_GROUND_VIA_DISTANCE,
    CP_OBL_RETURN_GROUND_SPLITS,
    CP_OBL_CURRENT_COPPER_WIDTH,
    CP_OBL_CURRENT_VIA_COUNT,
    CP_OBL_IMPEDANCE_SINGLE,
    CP_OBL_IMPEDANCE_DIFFERENTIAL,
    CP_OBL_IMPEDANCE_TRACE_WIDTH,
    CP_OBL_MATCHING_GROUP_SPREAD,
    CP_OBL_MATCHING_PAIR_SKEW,
    CP_OBL_MATCHING_VIA_DIFFERENCE,
    CP_OBL_MATCHING_LAYERS,
    CP_OBL_PAIR_WIDTH,
    CP_OBL_PAIR_GAP,
    CP_OBL_PAIR_UNCOUPLED_LENGTH,
    CP_OBL_PAIR_UNPAIRED_VIAS,
    CP_OBL_PAIR_SPACING,
    CP_OBL_SENSE_OFF_PAD_STARTS,
    CP_OBL_SENSE_UNPAIRED_LENGTH,
    CP_OBL_SENSE_PARTS_BETWEEN,
    CP_OBL_GENERAL_TRACE_LENGTH,
    CP_OBL_GENERAL_VIA_COUNT,
    CP_OBL_GENERAL_DISTANCE,
    CP_OBL_CURRENT_VOLTAGE_DROP,
    CP_OBL_CURRENT_DENSITY,
    CP_OBL_CURRENT_TEMPERATURE,
    CP_OBL_HEAT_PAD_VIAS,
    CP_OBL_HEAT_PLANE_CONTACT,
    CP_OBL_HEAT_COPPER_AREA,
    CP_OBL_HEAT_SENSITIVE_DISTANCE,
    CP_OBL_HEAT_TEMPERATURE
};

void cp_measure_init(CpMeasure *measure)
{
    measure->index = NULL;
    measure->revision.groove = 0;
    measure->copper_count = 0U;
    measure->stack_round = 0U;
    measure->outline_round = 0U;
    measure->chains.round = 0U;
    measure->chains.unfitted = false;
    measure->net_kind_count = 0U;
    measure->stranges.count = 0U;
    measure->stranges.hash = 0U;
    cp_measure_zero(measure->net_kinds, sizeof measure->net_kinds);
    cp_measure_clear(measure->copper_of, sizeof measure->copper_of / sizeof measure->copper_of[0]);
    cp_measure_zero(&measure->memory, sizeof measure->memory);
    measure->memory.vertices = measure->vertices;
    measure->memory.vertex_capacity = (uint32_t)CP_MEASURE_VERTICES;
    measure->memory.triangles = measure->triangles;
    measure->memory.triangle_capacity = 2U * (uint32_t)CP_MEASURE_VERTICES;
    measure->memory.lines = measure->lines;
    measure->memory.line_capacity = (uint32_t)CP_MEASURE_VERTICES;
    measure->memory.steps = measure->steps;
    measure->memory.step_capacity = 2U * (uint32_t)CP_MEASURE_VERTICES;
    measure->holes.mesh = NULL;
    cp_measure_join_forget(&measure->join);
    for (size_t i = 0U; i < sizeof measure->field.lines / sizeof measure->field.lines[0]; ++i) {
        measure->field.lines[i].used = false;
    }
    measure->room_count = 0U;
    measure->last_mark = 0U;
    measure->fan.limited = false;
    measure->fan.count = 0U;
    cp_measure_clear(measure->net_marks, sizeof measure->net_marks / sizeof measure->net_marks[0]);
    measure->fix.count = 0U;
    measure->parts_moved = false;
    measure->trial_on = false;
    measure->trial_kept = false;
    cp_measure_copper_reset(measure);
    cp_measure_history_start(&measure->history);
    const CpGeomShapes shapes = {
        .shapes = measure->shape_store, .shape_capacity = (uint32_t)CP_MEASURE_SHAPES,
        .points = measure->point_store, .point_capacity = (uint32_t)CP_MEASURE_POINTS};
    const CpGeomShapes others = {
        .shapes = measure->other_store, .shape_capacity = (uint32_t)CP_MEASURE_SHAPES,
        .points = measure->other_points, .point_capacity = (uint32_t)CP_MEASURE_POINTS};
    const CpGeomShapes walls = {
        .shapes = measure->field.shape_store, .shape_capacity = (uint32_t)CP_MEASURE_WALLS,
        .points = measure->field.point_store,
        .point_capacity = (uint32_t)CP_MEASURE_WALL_POINTS};
    measure->field.shapes = walls;
    measure->shapes = shapes;
    measure->others = others;
    for (size_t i = 0U; i < (size_t)CP_MEASURE_ANSWERS; ++i) {
        measure->answers[i].number = 0U;
    }
}

/* ---- The board ------------------------------------------------------------- */

static bool changed_since(const CpMeasure *measure, unsigned bit, uint32_t round)
{
    return (bool)(round == 0U || round < measure->history.start
                  || measure->history.reads[bit] > round);
}

static void read_layers(CpMeasure *measure, const CpBoardIndex *index)
{
    enum { STACK_BIT = 0, EDGE_BIT = 1 };
    if (changed_since(measure, (unsigned)STACK_BIT, measure->stack_round)) {
        cp_measure_stack_read(&measure->stack, index);
        for (uint32_t i = 0U; i < index->copper_count; ++i) {
            (void)cp_board_text_copy(index, index->layers[i].name, measure->layer_names[i],
                                     sizeof measure->layer_names[i]);
        }
    }
    if (changed_since(measure, (unsigned)EDGE_BIT, measure->outline_round)
        || !cp_measure_outline_follow(&measure->outline, index)) {
        cp_measure_outline_read(&measure->outline, index);
    }
    measure->stack_round = measure->history.round;
    measure->outline_round = measure->history.round;
    const bool around = cp_measure_outline_is_around(&measure->outline, index);
    if (around != measure->outline.around) {
        /* The parts moved and not the edge, so no answer has this change in its list. */
        measure->history.start = measure->history.round;
        measure->outline.around = around;
    }
}

bool cp_measure_board(CpMeasure *measure, const CpBoardIndex *index,
                      const CpMeasureRevision *revision, CpError *error)
{
    if (index->net_count > (uint32_t)CP_MEASURE_NETS
        || index->counts.footprints > (uint32_t)CP_MEASURE_PARTS
        || index->copper_count > (uint32_t)CP_GEOM_MAX_LAYERS) {
        measure->index = NULL;
        cp_error_set(error, CP_STATUS_INPUT, "input", "limit_exceeded",
                     "The board has too many nets, parts or copper layers to measure.",
                     "Use a board with at most 65536 nets, 16384 parts and 32 copper layers.");
        return false;
    }
    const bool same_groove = (bool)(measure->revision.groove == revision->groove);
    measure->index = index;
    measure->revision = *revision;
    cp_measure_history_read(&measure->history, index);
    if (!same_groove) {
        /* The board does not have this setting. Each answer before this round is then old. */
        measure->history.start = measure->history.round;
    }
    read_layers(measure, index);
    cp_measure_read_parts(measure);
    cp_measure_read_fills(measure);
    cp_measure_copper_round(measure);
    cp_measure_read_stranges(measure);
    cp_measure_find_new_zones(measure);
    cp_measure_read_unfitted(measure);
    return true;
}

/* ---- One obligation -------------------------------------------------------- */

bool cp_measure_has_checker(CpOblRuleId rule)
{
    for (size_t i = 0U; i < sizeof checkers / sizeof checkers[0]; ++i) {
        if (checkers[i] == rule) {
            return true;
        }
    }
    return false;
}

void cp_measure_answer_start(CpMeasure *measure)
{
    CpMeasureAnswer *answer = measure->answer;
    cp_measure_zero(answer, sizeof *answer);
    answer->number = measure->item->number;
    answer->basis = cp_obl_basis(measure->set, measure->item);
    answer->fills_old = measure->revision.fills_old;
    answer->heights = measure->revision.heights;
    answer->value.basis = answer->basis;
    answer->value.board_hash = measure->revision.hash;
    answer->facts.board_hash = measure->revision.hash;
    cp_measure_needs_start(&answer->needs, &measure->history);
    cp_measure_prove_start(measure);
    cp_text_init(&measure->note, answer->note, sizeof answer->note);
    measure->full = false;
    measure->alone = false;
    measure->unchecked = false;
    measure->quiet = false;
    measure->no_value = false;
    measure->fix.count = 0U; /* A measurement without a fix reads the board as it is. */
}

/* The outline and the stackup, for the fit of a limit. */
static void read_facts(CpMeasure *measure)
{
    CpOblBoardFacts *facts = &measure->answer->facts;
    const CpMeasureOutline *outline = &measure->outline;
    cp_measure_reads(measure, (unsigned)CP_MEASURE_READ_STACK | (unsigned)CP_MEASURE_READ_EDGE);
    facts->stackup_hash = measure->stack.hash;
    facts->copper_layers = measure->stack.copper_count;
    facts->has_outline = (bool)(outline->complete && outline->around && outline->list.shape_count > 0U);
    if (facts->has_outline) {
        facts->width = (int64_t)outline->box.max.x - outline->box.min.x;
        facts->height = (int64_t)outline->box.max.y - outline->box.min.y;
    }
}

static void run_family(CpMeasure *measure, const CpOblRule *rule)
{
    switch (rule->family) {
    case CP_OBL_FAMILY_DECOUPLING:
        cp_measure_decoupling(measure, rule->id);
        break;
    case CP_OBL_FAMILY_SWITCHING:
        cp_measure_switching(measure, rule->id);
        break;
    case CP_OBL_FAMILY_OSCILLATOR:
        cp_measure_oscillator(measure, rule->id);
        break;
    case CP_OBL_FAMILY_MATCHING:
        cp_measure_matching(measure, rule->id);
        break;
    case CP_OBL_FAMILY_PAIR:
        cp_measure_pair(measure, rule->id);
        break;
    case CP_OBL_FAMILY_IMPEDANCE:
        cp_measure_impedance(measure, rule->id);
        break;
    case CP_OBL_FAMILY_RETURN:
        cp_measure_return(measure, rule->id);
        break;
    case CP_OBL_FAMILY_STACKUP:
        cp_measure_stackup(measure, rule->id);
        break;
    case CP_OBL_FAMILY_CRITICAL:
        cp_measure_critical(measure, rule->id);
        break;
    case CP_OBL_FAMILY_CURRENT:
        cp_measure_current(measure, rule->id);
        break;
    case CP_OBL_FAMILY_HEAT:
        cp_measure_heat(measure, rule->id);
        break;
    case CP_OBL_FAMILY_PROTECTION:
        cp_measure_protection(measure, rule->id);
        break;
    case CP_OBL_FAMILY_ISOLATION:
        cp_measure_isolation(measure, rule->id);
        break;
    case CP_OBL_FAMILY_SENSE:
        cp_measure_sense(measure, rule->id);
        break;
    case CP_OBL_FAMILY_MECHANICS:
        cp_measure_mechanics(measure, rule->id);
        break;
    case CP_OBL_FAMILY_GENERAL:
        cp_measure_general(measure, rule->id);
        break;
    case CP_OBL_FAMILY_COUNT:
    default:
        measure->answer->value.ran = false;
        break;
    }
}

static void run_checker(CpMeasure *measure, const CpObligation *item)
{
    const CpOblRule *rule = cp_obl_rule(item->rule);
    if (rule == NULL || !cp_measure_has_checker(item->rule)) {
        return;
    }
    measure->answer->value.ran = true;
    read_facts(measure);
    cp_measure_load_objects(measure);
    cp_measure_account_start(measure);
    if (cp_measure_leave_unfitted(measure)) {
        cp_measure_prove_area(measure, rule->id);
        run_family(measure, rule);
        cp_measure_account(measure);
        cp_measure_prove(measure, rule->id);
    }
    cp_measure_say_left_out(measure);
}

/* No answer is silent: each one says at least how much it compared. */
static void say_something(CpMeasure *measure)
{
    const size_t examined = measure->answer->value.examined;
    if (measure->note.len > 0U || !measure->answer->value.ran) {
        return;
    }
    if (examined == 0U) {
        cp_measure_say(measure, "The board has nothing that this check can compare.");
    } else {
        cp_measure_say(measure, "The check compared ");
        cp_measure_say_count(measure, examined, "object");
        cp_measure_say(measure, ".");
    }
}

/* A note that is too long ends after a complete sentence and says that there is more. */
static void end_note(CpMeasure *measure)
{
    static const char more[] = " This note has no space for the rest.";
    CpText *note = &measure->note;
    size_t len = note->cap - sizeof more;
    if (!note->failed || len >= note->len) {
        return;
    }
    while (len > 0U && !(note->data[len - 1U] == '.' && note->data[len] == ' ')) {
        len--;
    }
    /* One long sentence has no such place. */
    note->len = len > 0U ? len : note->cap - sizeof more;
    note->data[note->len] = '\0';
    note->failed = false;
    cp_text_add(note, more);
}

static void finish_answer(CpMeasure *measure)
{
    CpMeasureAnswer *answer = measure->answer;
    CpOblMeasurement *value = &answer->value;
    if (measure->full) {
        cp_measure_give_up(measure, "The copper is too large for the memory of this check.");
    }
    if (answer->fills && measure->revision.fills_old) {
        cp_measure_incomplete(measure, "Fill the zones in KiCad again first.");
        if (measure->stranges.newer) {
            cp_measure_say(measure, "A zone without a fill is above the copper of another zone. If it stays without copper "
                                    "after the fill, remove it.");
        }
        measure->no_value = (bool)(measure->no_value || cp_measure_old_fill_repairs(measure->item->rule));
    }
    if (measure->no_value) {
        /* An object that is absent now is possibly there with the copper that is not known. */
        value->has_value = false;
        value->absent = false;
    }
    say_something(measure);
    end_note(measure);
    value->places = value->place_count > 0U ? answer->places : NULL;
    value->note = measure->note.len > 0U ? answer->note : NULL;
}

static bool is_current(const CpMeasure *measure, const CpMeasureAnswer *answer,
                       const CpObligation *item, uint64_t basis)
{
    return (bool)(answer->number == item->number && answer->basis == basis
                  && (!answer->fills || answer->fills_old == measure->revision.fills_old)
                  && (!answer->vias || answer->heights == measure->revision.heights)
                  && cp_measure_needs_same(&answer->needs, &measure->history));
}

bool cp_measure_is_current(const CpMeasure *measure, const CpOblSet *set,
                           const CpObligation *item)
{
    const size_t place = (size_t)(item - set->items);
    return (bool)(measure->index != NULL && place < (size_t)CP_MEASURE_ANSWERS
                  && is_current(measure, &measure->answers[place], item,
                                cp_obl_basis(set, item)));
}

const CpMeasureAnswer *cp_measure_obligation(CpMeasure *measure, const CpOblSet *set,
                                             const CpObligation *item)
{
    const size_t place = (size_t)(item - set->items);
    const uint64_t basis = cp_obl_basis(set, item);
    if (place >= (size_t)CP_MEASURE_ANSWERS || measure->index == NULL) {
        return NULL;
    }
    CpMeasureAnswer *answer = &measure->answers[place];
    if (is_current(measure, answer, item, basis)) {
        answer->value.board_hash = measure->revision.hash;
        answer->facts.board_hash = measure->revision.hash;
        return answer;
    }
    measure->set = set;
    measure->item = item;
    measure->answer = answer;
    /* The memory can be full of the copper of other nets, so try a second time with
     * all of it. */
    for (int attempt = 0; attempt < 2; ++attempt) {
        cp_measure_answer_start(measure);
        run_checker(measure, item);
        if (!measure->full) {
            break;
        }
        cp_measure_copper_reset(measure);
    }
    finish_answer(measure);
    return answer;
}
