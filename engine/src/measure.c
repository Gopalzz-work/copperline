#include "measure.h"
#include "measure_return.h"
#include "measure_work.h"
#include "text.h"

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
    measure->fill_memory = measure->memory;
    measure->fill_memory.vertices = measure->fill_vertices;
    measure->fill_memory.vertex_capacity = (uint32_t)CP_MEASURE_FILL_VERTICES;
    measure->fill_memory.triangles = measure->fill_triangles;
    measure->fill_memory.triangle_capacity = 2U * (uint32_t)CP_MEASURE_FILL_VERTICES;
    measure->holes.mesh = NULL;
    measure->fill_holes.mesh = NULL;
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
    cp_measure_copper_start(measure);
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

/* The file says that a zone gives this via or pad its copper on a layer. KiCad changes this only when it fills the zones,
 * also after somebody deleted the zone. */
static bool has_ring_of_zone(CpBoardUnused unused, CpBoardLayerSet zones)
{
    return (bool)(unused != CP_BOARD_UNUSED_ALWAYS && (zones.bits[0] | zones.bits[1]) != 0U);
}

/* KiCad can put copper into a zone, and a rule area without copper pour changes it. Without one of them on a copper layer,
 * and without the ring of an earlier zone, no fill can be old. */
static bool needs_fill(const CpBoardIndex *index)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < index->counts.vias; ++i) {
        found = has_ring_of_zone(index->vias[i].unused, index->vias[i].zone_layers);
    }
    for (uint32_t i = 0U; !found && i < index->counts.pads; ++i) {
        found = has_ring_of_zone(index->pads[i].unused, index->pads[i].zone_layers);
    }
    for (uint32_t i = 0U; !found && i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        const bool counts = (bool)(!zone->rule_area || (zone->keepout & (unsigned)CP_BOARD_KEEPOUT_COPPER) != 0U);
        for (uint32_t k = 0U; !found && counts && k < index->copper_count; ++k) {
            found = cp_board_layer_has(zone->layers, (CpBoardLayer)k);
        }
    }
    return found;
}

/* KiCad removes the copper of such a pad on a layer without a connection, and a fill gives it back. If the ends of the hole
 * keep it, a layer between them has the same copper, or the pad has another copper there. */
static bool has_changing_pad(const CpBoardIndex *index)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < index->counts.pads; ++i) {
        const CpBoardPad *pad = &index->pads[i];
        found = (bool)(pad->unused == CP_BOARD_UNUSED_REMOVE_ALL
                       || (pad->unused == CP_BOARD_UNUSED_KEEP_ENDS && pad->copper_count > 1U));
    }
    return found;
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
    measure->fills_known = (bool)((revision->filled != 0U && revision->filled == revision->hash) || !needs_fill(index));
    measure->pads_change = has_changing_pad(index);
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
    cp_measure_read_unfitted(measure);
    return true;
}

/* ---- One obligation -------------------------------------------------------- */

/* The rule depends on filled copper, and nobody said that the fills are those of this board. */
static bool is_estimate(const CpMeasure *measure)
{
    return (bool)(cp_measure_has_checker(measure->item->rule) && !cp_measure_fills_known(measure, measure->item->rule));
}

void cp_measure_answer_start(CpMeasure *measure)
{
    CpMeasureAnswer *answer = measure->answer;
    cp_measure_zero(answer, sizeof *answer);
    answer->number = measure->item->number;
    answer->basis = cp_obl_basis(measure->set, measure->item);
    answer->fills_known = cp_measure_fills_known(measure, measure->item->rule);
    answer->heights = measure->revision.heights;
    answer->value.basis = answer->basis;
    answer->value.board_hash = measure->revision.hash;
    answer->facts.board_hash = measure->revision.hash;
    cp_measure_needs_start(&answer->needs, &measure->history);
    cp_measure_prove_start(measure, measure->item->rule);
    cp_text_init(&measure->note, answer->note, sizeof answer->note);
    measure->full = false;
    measure->fills_again = false;
    measure->alone = false;
    measure->unchecked = false;
    measure->quiet = false;
    measure->no_value = false;
    measure->fix.count = 0U; /* A measurement without a fix reads the board as it is. */
    if (is_estimate(measure)) {
        cp_measure_say(measure, "The fills are possibly not current. Fill all zones in KiCad, then measure again. "
                                "An estimate is only for the copper in the file now.");
    }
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
    measure->before.value = measure->answer->value;
    measure->before.facts = measure->answer->facts;
    measure->before.note = measure->note.len;
    cp_measure_account_start(measure);
    if (cp_measure_leave_unfitted(measure)) {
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

/* The only place for a result with fills that are not current. The rule used the copper in the file, so its value is an
 * estimate. All else that the rule wrote goes away: the answer is that of before the rule, with the estimate. So nothing
 * from an old fill has the name of a fact, also not the height of a plane, a place or a sentence of the note. */
static void keep_estimate(CpMeasure *measure)
{
    CpMeasureAnswer *answer = measure->answer;
    const CpOblEstimate estimate = {answer->value.has_value, answer->value.has_value ? answer->value.low : 0,
                                    answer->value.has_value ? answer->value.high : 0};
    answer->value = measure->before.value;
    answer->facts = measure->before.facts;
    answer->value.old_fills = estimate;
    answer->value.needs_fill = true;
    answer->value.incomplete = true;
    measure->note.len = measure->before.note;
    measure->note.data[measure->note.len] = '\0';
    measure->note.failed = false;
}

static void finish_answer(CpMeasure *measure)
{
    CpMeasureAnswer *answer = measure->answer;
    CpOblMeasurement *value = &answer->value;
    if (measure->full) {
        cp_measure_give_up(measure, "The copper is too large for the memory of this check.");
    }
    if (measure->no_value) {
        /* An object that is absent now is possibly there with the copper that is not known. */
        value->has_value = false;
        value->absent = false;
    }
    if (is_estimate(measure)) {
        keep_estimate(measure);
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
                  && answer->fills_known == cp_measure_fills_known(measure, item->rule)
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
