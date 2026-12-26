#include "measure_all.h"
#include <stdio.h>
#include <string.h>
#include "../src/measure_flow.h"

/* One obligation for each rule on the board of ma_board. The objects are those that the circuit
 * recognition gives: see "Objects of the obligations" in docs/circuit-recognition.md. */

#define CRYSTAL "S:Y1 S:C4 S:C5 S:=XI S:=XO"

enum {
    ONE = CP_OBL_SCALE,
    PADS = MA_NO_NET | MA_NO_COPPER /* The rule compares pads or parts, and needs no net. */
};

/* The last column has the cases in which the definition gives a value, so that a wide limit gives
 * PASS. In each other case the result must not be PASS. The comments are the reasons. */
static const MaExample examples[] = {
    /* The two pins have copper, so the straight distance is known. A pin without a net is no
     * ground net. */
    {CP_OBL_DECOUPLING_PIN_DISTANCE, "S:C1.1 V:U1.1 R:=GND", 3 * MM, MA_NO_COPPER},
    {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1.1 V:U1.1 R:=GND", 4 * ONE, 0U},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1.2 R:=GND", 2 * MM, 0U},
    {CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1", 2 * ONE, 0U},
    {CP_OBL_DECOUPLING_VALUE_RATIO, "S:C1.1 S:C3.1 V:U1.1 R:=GND", 200 * ONE, MA_NO_COPPER},
    {CP_OBL_DECOUPLING_VALUE_ORDER, "S1:C1.1 S2:C3.1 V:U1.1 R:=GND", 0, MA_NO_COPPER},
    {CP_OBL_SWITCHING_LOOP_LENGTH, "S:C6.1 S:U2.1 S:U2.2 S:C6.2", 20 * MM, 0U},
    {CP_OBL_SWITCHING_LOOP_LAYERS, "S:C6.1 S:U2.1 S:U2.2 S:C6.2", ONE, 0U},
    {CP_OBL_SWITCHING_NODE_AREA, "S:=SW", 20 * ONE, 0U},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW A:L1 R:=GND", MM, 0U},
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y1.1 V:U1.3 S:Y1.2 V:U1.2", 8 * MM, MA_NO_COPPER},
    {CP_OBL_OSCILLATOR_OTHER_SIDE, "S:Y1 S:C4 S:C5 V:U1", 0, PADS},
    /* The pads of the crystal are copper, also without a net. */
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, CRYSTAL, 2 * MM, MA_NO_NET},
    {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, CRYSTAL " R:=GND", MM, 0U},
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, CRYSTAL " R:=GND", 5 * MM, 0U},
    {CP_OBL_OSCILLATOR_GROUND_GAPS, CRYSTAL " R:=GND", 0, 0U},
    {CP_OBL_OSCILLATOR_SIGNALS_BENEATH, CRYSTAL " R:=GND", 0, 0U},
    {CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, CRYSTAL " R:=GND", MM, 0U},
    {CP_OBL_MATCHING_GROUP_SPREAD, "S:=DP S:=DN S:=CLK", 50 * MM, 0U},
    {CP_OBL_MATCHING_PAIR_SKEW, "S:=DP S:=DN", 5 * MM, 0U},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=DP S:=DN S:=CLK", 2 * ONE, 0U},
    {CP_OBL_MATCHING_LAYERS, "S:=DP S:=DN S:=CLK", 2 * ONE, 0U},
    {CP_OBL_PAIR_WIDTH, "S:=DP S:=DN", 200 * UM, 0U},
    {CP_OBL_PAIR_GAP, "S:=DP S:=DN", 300 * UM, 0U},
    {CP_OBL_PAIR_UNCOUPLED_LENGTH, "S:=DP S:=DN", 20 * MM, 0U},
    {CP_OBL_PAIR_UNPAIRED_VIAS, "S:=DP S:=DN", 0, 0U},
    {CP_OBL_PAIR_SPACING, "S:=DP S:=DN R:=GND", 200 * UM, 0U},
    {CP_OBL_IMPEDANCE_SINGLE, "S:=CLK R:=GND", 90 * ONE, 0U},
    {CP_OBL_IMPEDANCE_DIFFERENTIAL, "S:=DP S:=DN R:=GND", 200 * ONE, 0U},
    {CP_OBL_IMPEDANCE_TRACE_WIDTH, "S:=CLK R:=GND", 250 * UM, 0U},
    {CP_OBL_RETURN_PLANE_CROSSINGS, "S:=CLK R:=GND", ONE, 0U},
    {CP_OBL_RETURN_MISSING_GROUND_VIA, "S:=CLK R:=GND", 2 * ONE, 0U},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=CLK R:=GND", 5 * MM, 0U},
    {CP_OBL_RETURN_UNCONNECTED_COPPER, "", 0, 0U},
    {CP_OBL_RETURN_GROUND_SPLITS, "R:=GND", 0, 0U},
    {CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND", 2 * MM, 0U},
    /* The copper of the empty layers is equal. */
    {CP_OBL_STACKUP_ASYMMETRY, "R:=GND", 2 * ONE, MA_EMPTY | MA_NO_COPPER},
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=CLK", 2 * MM, 0U},
    {CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, "S:=FB", 2 * MM, 0U},
    {CP_OBL_CRITICAL_LAYERS, "S:=CLK", 2 * ONE, 0U},
    {CP_OBL_CRITICAL_SPACING, "S:=CLK R:=GND", 200 * UM, 0U},
    /* "No ring is one gap", but it is not better than a ring with gaps, so it never passes. */
    {CP_OBL_CRITICAL_GUARD_RING_GAPS, "S:=SENS R:=GND", 0, 0U},
    {CP_OBL_CURRENT_COPPER_WIDTH, "S:=VBUS V:J1.1 V:U2.1", 200 * UM, 0U},
    {CP_OBL_CURRENT_VIA_COUNT, "S:=VOUT V:R3.2 V:J2.1", ONE, 0U},
    /* A small net, because this calculation needs the most time. */
    {CP_OBL_CURRENT_VOLTAGE_DROP, "S:=SW V:U2.7 V:L1.1", ONE, 0U},
    {CP_OBL_CURRENT_DENSITY, "S:=VBUS V:J1.1 V:U2.1", 500 * ONE, 0U},
    {CP_OBL_CURRENT_TEMPERATURE, "S:=VBUS V:J1.1 V:U2.1", 100 * ONE, 0U},
    /* "It is 0 without such an area", and "without such a via". */
    {CP_OBL_HEAT_PAD_VIAS, "S:U2.9", 4 * ONE, PADS},
    {CP_OBL_HEAT_PLANE_CONTACT, "S:U2.9", 100 * ONE, PADS},
    /* "Count the pad": its own copper is the area. */
    {CP_OBL_HEAT_COPPER_AREA, "S:U2.9", 5 * ONE, PADS},
    {CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:U2 A:C6 A:C7", 500 * UM, PADS},
    {CP_OBL_HEAT_TEMPERATURE, "S:U2", 100 * ONE, 0U},
    {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.2 V:J1.1", 5 * MM, 0U},
    {CP_OBL_PROTECTION_PATH_ORDER, "S:D1.2 V:J1.1", 0, 0U},
    {CP_OBL_PROTECTION_SIDE_BRANCH, "S:D1.2 V:J1.1", MM, 0U},
    {CP_OBL_PROTECTION_TRACE_WIDTH, "S:D1.2 V:J1.1 R:=GND", 200 * UM, 0U},
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.1 R:=GND", 2 * MM, 0U},
    /* The area of the choke has no copper but that of its pads. */
    {CP_OBL_PROTECTION_FILTER_COUPLING, "S:L2.1 S:L2.2 V:L2.3 V:L2.4", 2 * ONE, PADS},
    {CP_OBL_ISOLATION_CLEARANCE, "S:U3 R:=GND R:=GND_ISO", 5 * MM, MA_NO_COPPER},
    {CP_OBL_ISOLATION_CREEPAGE, "S:U3 R:=GND R:=GND_ISO", 5 * MM, MA_NO_COPPER},
    {CP_OBL_ISOLATION_BRIDGES, "S:U3 R:=GND R:=GND_ISO", 0, MA_NO_COPPER},
    {CP_OBL_SENSE_OFF_PAD_STARTS, "S:R3.1 S:R3.2 V:U2.6 V:U2.5", 2 * ONE, 0U},
    {CP_OBL_SENSE_UNPAIRED_LENGTH, "S:R3.1 S:R3.2 V:U2.6 V:U2.5", 20 * MM, 0U},
    {CP_OBL_SENSE_PARTS_BETWEEN, "S:R3.1 S:R3.2 V:U2.6 V:U2.5", 5 * ONE, 0U},
    {CP_OBL_MECHANICS_LOCK_OFFSET, "S:J1", 10 * UM, PADS},
    {CP_OBL_MECHANICS_HEIGHT, "S:#area", 2 * MM, 0U},
    {CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "", 0, PADS},
    {CP_OBL_MECHANICS_POLARITY, "S:D1", 0, PADS},
    {CP_OBL_MECHANICS_TEST_ACCESS, "S:=SENS", 0, MA_NO_COPPER},
    {CP_OBL_GENERAL_TRACE_LENGTH, "S:=CLK", 60 * MM, 0U},
    {CP_OBL_GENERAL_VIA_COUNT, "S:=CLK", 2 * ONE, 0U},
    {CP_OBL_GENERAL_DISTANCE, "S:U2 A:L1 A:R1", 5 * MM, PADS},
    {CP_OBL_GENERAL_PERSON_CHECK, "", 0, 0U}};

const MaExample *ma_example(CpOblRuleId rule)
{
    for (size_t i = 0U; i < sizeof examples / sizeof examples[0]; ++i) {
        if (examples[i].rule == rule) {
            return &examples[i];
        }
    }
    CHECK(false, cp_obl_rule(rule)->name);
    printf("     This rule needs a row in engine/tests/measure_all.c.\n");
    return NULL;
}

CpOblLimit ma_limit(const MaExample *example, MaLimit kind)
{
    static const int64_t most = INT64_C(1000000000000);
    const CpOblBound bound = cp_obl_rule(example->rule)->bound;
    const bool lower = (bool)(bound == CP_OBL_BOUND_MIN);
    const int64_t wide = lower ? 0 : most;
    const int64_t strict = lower ? most : 0;
    const int64_t other = kind == MA_LIMIT_WIDE ? wide : strict;
    const int64_t value = kind == MA_LIMIT_NORMAL ? example->limit : other;
    CpOblLimit limit;
    memset(&limit, 0, sizeof limit);
    if (kind == MA_LIMIT_NONE) {
        return limit;
    }
    limit.has_min = (bool)(bound != CP_OBL_BOUND_MAX);
    limit.has_max = (bool)(bound != CP_OBL_BOUND_MIN);
    limit.min = lower ? value : 0;
    limit.max = limit.has_max ? value : 0;
    return limit;
}

void ma_inputs(uint32_t number, CpOblRuleId rule)
{
    /* The position is that of J1. */
    static const int64_t values[CP_OBL_INPUT_COUNT] = {
        [CP_OBL_INPUT_CURRENT] = CP_OBL_SCALE, [CP_OBL_INPUT_POWER] = CP_OBL_SCALE / 2,
        [CP_OBL_INPUT_AMBIENT] = (int64_t)40 * CP_OBL_SCALE,
        [CP_OBL_INPUT_POSITION_X] = 16250 * UM, [CP_OBL_INPUT_POSITION_Y] = 24 * MM};
    const unsigned needed = cp_obl_rule(rule)->inputs;
    for (unsigned kind = 0U; kind < (unsigned)CP_OBL_INPUT_COUNT; ++kind) {
        if ((needed & (1U << kind)) != 0U) {
            mt_input(number, (CpOblInputKind)kind, values[kind]);
        }
    }
}

void ma_flow(uint32_t number)
{
    static struct CpMeasureFlow flow;
    mt_work(number)->flow = &flow;
}

CpOblLimit ma_limit_at(const MaExample *example, int64_t value)
{
    CpOblLimit limit = ma_limit(example, MA_LIMIT_WIDE);
    if (limit.has_max) {
        limit.max = value;
    } else {
        limit.min = value;
    }
    return limit;
}

uint32_t ma_add(const MaExample *example, const char *objects, MaLimit kind)
{
    const CpOblLimit limit = ma_limit(example, kind);
    return ma_add_limit(example, objects, &limit);
}

uint32_t ma_add_limit(const MaExample *example, const char *objects, const CpOblLimit *limit)
{
    static CpOblObject list[CP_OBL_OBJECTS_EACH];
    const uint32_t number = mt_obligation_of(example->rule, list, mt_read_objects(objects, list),
                                             limit);
    CHECK(number != 0U, cp_obl_rule(example->rule)->name);
    if (number != 0U) {
        ma_inputs(number, example->rule);
    }
    return number;
}

/* ---- Each result -------------------------------------------------------------------------- */

void ma_print(uint32_t number, const char *where)
{
    const CpOblResult *result = mt_judge(number);
    const CpOblMeasurement *value = &result->measured;
    printf("     %s: %s %s, examined %zu, skipped %zu, value %d %.6f to %.6f, error %.6f\n"
           "     note: %s\n", where, cp_obl_state_name(result->state),
           cp_obl_reason_name(result->reason), value->examined, value->skipped,
           (int)value->has_value, (double)value->low / (double)CP_OBL_SCALE,
           (double)value->high / (double)CP_OBL_SCALE, (double)value->error / (double)CP_OBL_SCALE,
           value->note != NULL ? value->note : "");
}

static bool has_text(const char *text)
{
    return (bool)(text != NULL && text[0] != '\0');
}

/* A note has complete sentences and only letters that each terminal can show. */
static bool is_readable(const char *note)
{
    size_t len = 0U;
    for (; note[len] != '\0'; ++len) {
        if (note[len] < ' ' || note[len] > '~') {
            return false;
        }
    }
    return (bool)(len > 0U && note[len - 1U] == '.');
}

/* PASS needs a complete comparison of at least one object. Without a value, the definition must
 * permit it with none_passes. */
static bool is_good_pass(const CpOblRule *rule, const CpOblMeasurement *value)
{
    const bool complete = (bool)(value->examined > 0U && value->skipped == 0U
                                 && !value->object_missing && !value->absent
                                 && !value->incomplete && !value->estimate
                                 && !value->outside_model && !value->not_applicable);
    const bool none = (bool)(value->none_found && rule->none_passes && !value->has_value);
    return (bool)(complete && (none || (value->has_value && !value->none_found)));
}

/* FAIL needs a named obligation with a limit from a source, and a certain reason. */
static bool is_good_fail(const CpOblResult *result)
{
    const CpOblChoice *choice = &result->choice;
    bool named = false;
    for (size_t i = 0U; i < choice->view_count; ++i) {
        named = (bool)(named || (choice->views[i].used && has_text(choice->views[i].evidence)));
    }
    const bool certain = (bool)(result->reason == CP_OBL_REASON_ABSENT
                                || result->reason == CP_OBL_REASON_ABOVE_MAX
                                || result->reason == CP_OBL_REASON_BELOW_MIN);
    return (bool)(named && certain && result->number != 0U
                  && choice->state == CP_OBL_LIMIT_FOUND && !result->measured.object_missing);
}

/* Each result has the number of the objects that it compared. PASS, FAIL and a value that a
 * person can see come from at least one of them. */
static bool has_good_numbers(const CpOblResult *result)
{
    const CpOblMeasurement *value = &result->measured;
    const bool shown = (bool)(result->state == CP_OBL_PASS || result->state == CP_OBL_FAIL
                              || result->has_value || value->absent);
    const bool range = (bool)(!value->has_value || value->low <= value->high);
    return (bool)((!shown || value->examined > 0U) && range && value->error >= 0
                  && !(value->none_found && (value->has_value || value->absent)));
}

/* Each place says where it is. */
static bool has_good_places(const CpOblMeasurement *value)
{
    for (size_t i = 0U; i < value->place_count; ++i) {
        const CpOblPlace *place = &value->places[i];
        if (!place->has_point && !has_text(place->layer) && !has_text(place->uuid)) {
            return false;
        }
    }
    return (bool)(value->place_count <= (size_t)CP_MEASURE_PLACES);
}

bool ma_is_honest(uint32_t number, const char *where)
{
    const CpOblResult *result = mt_judge(number);
    const CpOblRule *rule = cp_obl_rule(mt_rule(number));
    const CpOblMeasurement *value = &result->measured;
    bool good = has_good_numbers(result);
    if (!cp_measure_has_checker(rule->id)) {
        good = (bool)(!value->ran && result->state == CP_OBL_NOT_CHECKED
                      && result->reason != CP_OBL_REASON_NONE);
    } else if (result->state == CP_OBL_PASS) {
        good = (bool)(good && is_good_pass(rule, value));
    } else if (result->state == CP_OBL_FAIL) {
        good = (bool)(good && is_good_fail(result));
    } else {
        good = (bool)(good && result->reason != CP_OBL_REASON_NONE);
    }
    if (value->ran) {
        good = (bool)(good && has_text(value->note) && is_readable(value->note));
    }
    good = (bool)(good && has_good_places(value));
    if (!good) {
        CHECK(false, rule->name);
        ma_print(number, where);
    }
    return good;
}
