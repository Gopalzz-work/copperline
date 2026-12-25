#include <stdio.h>
#include <string.h>
#include "measure_all.h"
#include "measure_changes.h"

/* Each object that an obligation names is compared, or the check does not pass.
 *
 * The first test names one more object, of each kind and with each role, in the example of each
 * rule. The table below is from the definitions in layout_obligation.h, and not from the code: only
 * for these kinds and roles, a pass is correct. The limit is so wide that each value meets it.
 * The next tests are for parts that are not fitted, and for boards with a known answer. */

enum {
#if defined(MT_SANITIZER)
    OBJECT_STEP = 5, /* This number and the four roles have no common factor. */
#else
    OBJECT_STEP = 1,
#endif
    TEXT = 512
};

/* ---- One more object -------------------------------------------------------------------------- */

/* The kinds that a rule can use, for each role: P a part, p a pin, n a net, t a track, v a via,
 * z a zone, a a rule area, e a net with a pad only, and x a pin without a net. */
typedef struct {
    CpOblRuleId first;
    CpOblRuleId last;
    const char *subject;
    const char *serves;
    const char *reference; /* For one more net than the example has. */
    const char *away;
} Uses;

#define ANY_KIND "Ppntvzaex"

static const Uses uses[] = {
    {CP_OBL_DECOUPLING_PIN_DISTANCE, CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "Pp", "p", "", ""},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, CP_OBL_DECOUPLING_THIN_CONNECTION, "Pp", ANY_KIND, "", ""},
    {CP_OBL_DECOUPLING_VALUE_RATIO, CP_OBL_DECOUPLING_VALUE_ORDER, "Pp", "", "", ""},
    {CP_OBL_SWITCHING_LOOP_LENGTH, CP_OBL_SWITCHING_LOOP_LAYERS, "", ANY_KIND, "", ""},
    /* The area of a node is all its copper, also a pad alone. */
    {CP_OBL_SWITCHING_NODE_AREA, CP_OBL_SWITCHING_NODE_AREA, "pntvze", ANY_KIND, "", ""},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "", ANY_KIND, "",
     "Ppntvze"},
    /* A resistor can be between the crystal and the chip. The nets of the crystal have no side. */
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, CP_OBL_OSCILLATOR_CHIP_DISTANCE, "p", "", "", ""},
    {CP_OBL_OSCILLATOR_OTHER_SIDE, CP_OBL_OSCILLATOR_OTHER_SIDE, ANY_KIND, "Ppx", "", ""},
    /* "The pads of the parts and the traces, vias and filled copper of the nets." */
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "Ppntvzx",
     ANY_KIND, "", ""},
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, "Ppntvzx",
     ANY_KIND, "", "Ppx"},
    {CP_OBL_OSCILLATOR_GROUND_GAPS, CP_OBL_OSCILLATOR_GROUND_GAPS, "Ppntvzx", ANY_KIND, "", ""},
    {CP_OBL_OSCILLATOR_SIGNALS_BENEATH, CP_OBL_OSCILLATOR_SIGNAL_DISTANCE, "Ppntvzx", ANY_KIND,
     "", "ne"},
    /* "Each net of the obligation, but not a net with the role REFERENCE, is one member." */
    {CP_OBL_MATCHING_GROUP_SPREAD, CP_OBL_MATCHING_GROUP_SPREAD, "Ppntvz", ANY_KIND, "ne", ""},
    {CP_OBL_MATCHING_PAIR_SKEW, CP_OBL_MATCHING_PAIR_SKEW, "", ANY_KIND, "ne", ""},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, CP_OBL_MATCHING_LAYERS, "Ppntvz", ANY_KIND, "ne", ""},
    {CP_OBL_PAIR_WIDTH, CP_OBL_PAIR_UNPAIRED_VIAS, "", ANY_KIND, "ne", ""},
    {CP_OBL_PAIR_SPACING, CP_OBL_PAIR_SPACING, "", ANY_KIND, "ne", "ne"},
    {CP_OBL_IMPEDANCE_SINGLE, CP_OBL_IMPEDANCE_SINGLE, "pntvz", ANY_KIND, "ne", ""},
    {CP_OBL_IMPEDANCE_DIFFERENTIAL, CP_OBL_IMPEDANCE_DIFFERENTIAL, "", ANY_KIND, "ne", ""},
    {CP_OBL_IMPEDANCE_TRACE_WIDTH, CP_OBL_RETURN_GROUND_VIA_DISTANCE, "pntvz", ANY_KIND, "ne",
     ""},
    /* These are for the complete board. */
    {CP_OBL_RETURN_UNCONNECTED_COPPER, CP_OBL_STACKUP_ASYMMETRY, "", ANY_KIND, "ne", ""},
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, CP_OBL_CRITICAL_LAYERS, "pntvz", ANY_KIND, "", ""},
    {CP_OBL_CRITICAL_SPACING, CP_OBL_CRITICAL_SPACING, "pntvze", ANY_KIND, "ne", "ne"},
    {CP_OBL_CRITICAL_GUARD_RING_GAPS, CP_OBL_CRITICAL_GUARD_RING_GAPS, "pntvze", ANY_KIND, "",
     ""},
    {CP_OBL_CURRENT_COPPER_WIDTH, CP_OBL_CURRENT_TEMPERATURE, "n", "n", "", ""},
    {CP_OBL_HEAT_PAD_VIAS, CP_OBL_HEAT_PLANE_CONTACT, "px", ANY_KIND, "", ""},
    {CP_OBL_HEAT_COPPER_AREA, CP_OBL_HEAT_COPPER_AREA, "Ppx", ANY_KIND, "", ""},
    {CP_OBL_HEAT_SENSITIVE_DISTANCE, CP_OBL_HEAT_SENSITIVE_DISTANCE, "Ppx", ANY_KIND, "", "Ppx"},
    {CP_OBL_HEAT_TEMPERATURE, CP_OBL_PROTECTION_TRACE_WIDTH, "", "", "", ""},
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "Pp", ANY_KIND,
     "", ""},
    {CP_OBL_PROTECTION_FILTER_COUPLING, CP_OBL_PROTECTION_FILTER_COUPLING, "", "", "", ""},
    {CP_OBL_ISOLATION_CLEARANCE, CP_OBL_ISOLATION_BRIDGES, "", ANY_KIND, "", ""},
    {CP_OBL_SENSE_OFF_PAD_STARTS, CP_OBL_SENSE_PARTS_BETWEEN, "", "", "", ""},
    {CP_OBL_MECHANICS_LOCK_OFFSET, CP_OBL_MECHANICS_LOCK_OFFSET, "", ANY_KIND, "", ""},
    {CP_OBL_MECHANICS_HEIGHT, CP_OBL_MECHANICS_HEIGHT, "a", ANY_KIND, "", ""},
    {CP_OBL_MECHANICS_COURTYARD_OVERLAPS, CP_OBL_MECHANICS_POLARITY, "Ppx", ANY_KIND, "", ""},
    {CP_OBL_MECHANICS_TEST_ACCESS, CP_OBL_MECHANICS_TEST_ACCESS, "Ppntvze", ANY_KIND, "", ""},
    {CP_OBL_GENERAL_TRACE_LENGTH, CP_OBL_GENERAL_VIA_COUNT, "Ppntvz", ANY_KIND, "", ""},
    {CP_OBL_GENERAL_DISTANCE, CP_OBL_GENERAL_DISTANCE, "Ppntvzex", "Ppntvzex", "Ppntvzex",
     "Ppntvzex"},
    {CP_OBL_GENERAL_PERSON_CHECK, CP_OBL_GENERAL_PERSON_CHECK, "", "", "", ""}};

typedef struct {
    char kind;
    const char *name;
} Object;

/* Objects that no example has. */
static const Object objects[] = {{'P', "C2"}, {'p', "R4.2"}, {'n', "=OPTO"}, {'t', "-t46"},
                                 {'v', "@v18"}, {'z', "#zone1"}, {'a', "#area"}, {'e', "=EN"},
                                 {'x', "R5.1"}};

static bool is_allowed(CpOblRuleId rule, char role, char kind)
{
    const char *kinds = NULL;
    for (size_t i = 0U; i < sizeof uses / sizeof uses[0]; ++i) {
        if (rule >= uses[i].first && rule <= uses[i].last) {
            const char *const all[4] = {uses[i].subject, uses[i].serves, uses[i].reference,
                                        uses[i].away};
            const size_t place = role == 'S' ? 0U : role == 'V' ? 1U : role == 'R' ? 2U : 3U;
            kinds = all[place];
        }
    }
    CHECK(kinds != NULL, "the table has each rule");
    return (bool)(kinds != NULL && strchr(kinds, kind) != NULL);
}

static uint32_t add_objects(CpOblRuleId rule, const char *text)
{
    static CpOblObject list[CP_OBL_OBJECTS_EACH];
    const CpOblLimit limit = ma_limit(ma_example(rule), MA_LIMIT_WIDE);
    const uint32_t number = mt_obligation_of(rule, list, mt_read_objects(text, list), &limit);
    if (number != 0U) {
        ma_inputs(number, rule);
        if (rule == CP_OBL_CURRENT_VOLTAGE_DROP) {
            ma_flow(number);
        }
    }
    return number;
}

/* The set refuses some objects itself, and then there is no result. */
static bool passes(CpOblRuleId rule, const char *text)
{
    const uint32_t number = add_objects(rule, text);
    return (bool)(number != 0U && mt_judge_only(number)->state == CP_OBL_PASS);
}

/* Return the number of objects that the rule did not refuse. */
static size_t add_each(CpOblRuleId rule, const char *example)
{
    size_t compared = 0U;
    for (size_t i = 0U; i < 4U * (sizeof objects / sizeof objects[0]);
         i += (size_t)OBJECT_STEP) {
        const char role = "SVRA"[i % 4U];
        const Object *object = &objects[i / 4U];
        char text[TEXT];
        (void)snprintf(text, sizeof text, "%s%s%c:%s", example, example[0] != '\0' ? " " : "",
                       role, object->name);
        const bool passed = passes(rule, text);
        /* The first reference net of an obligation is its ground net. */
        const bool ground = (bool)(role == 'R' && object->name[0] == '='
                                   && strstr(example, "R:=") == NULL);
        compared += passed ? 1U : 0U;
        if (passed && !ground && !is_allowed(rule, role, object->kind)) {
            CHECK(false, cp_obl_rule(rule)->name);
            printf("     %s passes with %s\n", cp_obl_rule(rule)->name, text);
        }
    }
    return compared;
}

static void test_one_more(void)
{
    const MaBoard board = {.layers = 4U, .features = MA_NO_NET_PADS | MA_RULE_AREAS};
    size_t compared = 0U;
    size_t rules = 0U;
    mt_board();
    ma_board(&board);
    CHECK(mt_open(), "the board of all rules");
    mt_measure_once();
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const MaExample *example = ma_example((CpOblRuleId)id);
        if (example != NULL && passes((CpOblRuleId)id, example->objects)) {
            rules++;
            compared += add_each((CpOblRuleId)id, example->objects);
        }
    }
    /* The voltage drop and the temperatures have only a lower limit, a person does the last check,
     * and the board has a mark without a courtyard. */
    CHECK(rules == (size_t)CP_OBL_RULE_COUNT - 5U, "the examples pass");
    printf("     compared %zu\n", compared);
    CHECK(compared >= 700U / (size_t)OBJECT_STEP, "the rules compare the objects that they can use");
}

/* ---- Parts that are not fitted ------------------------------------------------------------- */

/* An IC and a connector keep their obligations, but not in a loop: see
 * docs/circuit-recognition.md. */
static bool can_be_missing(CpOblRuleId rule, const char *part)
{
    const CpOblFamily family = cp_obl_rule(rule)->family;
    const bool loop = (bool)(rule == CP_OBL_SWITCHING_LOOP_LENGTH
                             || rule == CP_OBL_SWITCHING_LOOP_LAYERS);
    const bool circuit = (bool)(family == CP_OBL_FAMILY_DECOUPLING
        || family == CP_OBL_FAMILY_SWITCHING || family == CP_OBL_FAMILY_OSCILLATOR
        || family == CP_OBL_FAMILY_CURRENT || family == CP_OBL_FAMILY_HEAT
        || family == CP_OBL_FAMILY_PROTECTION || family == CP_OBL_FAMILY_SENSE);
    return (bool)(!circuit || (!loop && (part[0] == 'U' || part[0] == 'J')));
}

/* The subject or what it serves is this part or one of its pins. */
static bool names_part(const char *objects_of, const char *part)
{
    const size_t len = strlen(part);
    for (const char *at = strstr(objects_of, part); at != NULL; at = strstr(at + 1, part)) {
        const bool role = (bool)(at >= objects_of + 2 && at[-1] == ':' && at[-2] != 'A');
        if (role && (at[len] == '\0' || at[len] == '.' || at[len] == ' ')) {
            return true;
        }
    }
    return false;
}

static void test_not_fitted(void)
{
    static const char *const parts[] = {"C1", "C3", "C4", "C5", "C6", "Y1", "D1", "R3", "L1",
                                        "L2", "U1", "U2", "J1", "J2"};
    const MaBoard board = {.layers = 4U};
    size_t named = 0U;
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        mt_board();
        ma_board(&board);
        CHECK(mc_not_fitted(parts[i]) && mt_open(), parts[i]);
        mt_measure_once();
        for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
            const CpOblRuleId rule = (CpOblRuleId)id;
            const MaExample *example = ma_example(rule);
            if (example == NULL || !names_part(example->objects, parts[i])
                || can_be_missing(rule, parts[i])) {
                continue;
            }
            named++;
            CHECK(!passes(rule, example->objects), cp_obl_rule(rule)->name);
        }
    }
    CHECK(named >= 30U, "the examples name the parts");
}

/* ---- Boards with a known answer --------------------------------------------------------------- */

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)(x * MM), (int32_t)(y * MM)};
    return point;
}

static void track(const char *net, CpBoardPoint from, CpBoardPoint to, double width)
{
    mt_track("F.Cu", from, to, (int32_t)(width * MM), net);
}

static void expect_open(uint32_t item, const char *note)
{
    const CpOblState state = mt_judge(item)->state;
    CHECK(state == CP_OBL_NOT_CHECKED && mt_note_has(item, note), note);
    if (state != CP_OBL_NOT_CHECKED || !mt_note_has(item, note)) {
        ma_print(item, "a known answer");
    }
}

/* The supply goes from J1 through the fuse to U1 with 0.15 mm, and only the ground with 0.8 mm is on
 * both parts. So the obligation for J1 needs an answer for VIN_RAW too. */
static void test_supply_with_fuse(void)
{
    mt_board();
    mt_two_pads("J1", "In", at(10, 20), 0, "VIN_RAW", "GND");
    mt_two_pads("F1", "2A", at(20, 10), 0, "VIN_RAW", "VIN");
    mt_two_pads("U1", "Load", at(40, 20), 0, "GND", "VIN");
    track("VIN_RAW", at(9.2, 20), at(9.2, 10), 0.15);
    track("VIN_RAW", at(9.2, 10), at(19.2, 10), 0.15);
    track("VIN", at(20.8, 10), at(40.8, 10), 0.15);
    track("VIN", at(40.8, 10), at(40.8, 20), 0.15);
    track("GND", at(10.8, 20), at(39.2, 20), 0.8);
    CHECK(mt_open(), "a supply with a fuse");
    static const CpOblRuleId rules[2] = {CP_OBL_CURRENT_COPPER_WIDTH, CP_OBL_CURRENT_DENSITY};
    for (size_t i = 0U; i < 2U; ++i) {
        const uint32_t item = mt_obligation(rules[i], "S:J1 V:U1", i == 0U ? MM / 2 : -1,
                                            i == 0U ? -1 : 500 * (int64_t)CP_OBL_SCALE);
        ma_inputs(item, rules[i]);
        expect_open(item, "is the only pin on VIN_RAW");
        const uint32_t net = mt_obligation(rules[i], "S:=GND V:J1 V:U1", i == 0U ? MM / 2 : -1,
                                           i == 0U ? -1 : 500 * (int64_t)CP_OBL_SCALE);
        ma_inputs(net, rules[i]);
        CHECK(mt_judge(net)->state == CP_OBL_PASS, "the named net has its path");
    }
}

/* D1 protects two lines. The way of the second one has a resistor, and the obligation names only one
 * pin of the connector. No rule can say that both lines are good. */
static void test_second_line(void)
{
    static const CpOblRuleId rules[] = {
        CP_OBL_PROTECTION_CONNECTOR_DISTANCE, CP_OBL_PROTECTION_PATH_ORDER,
        CP_OBL_PROTECTION_SIDE_BRANCH, CP_OBL_PROTECTION_TRACE_WIDTH};
    mt_board();
    mt_two_pads("J1", "USB", at(10, 20), 90, "A", "B");
    mt_add("(footprint \"T:SOT\" (layer \"F.Cu\") (uuid D1) (at 20 20)\n"
           "(property \"Reference\" \"D1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0.8) (size 0.6 0.6) (layers \"F.Cu\") (net \"A\")"
           " (uuid D1_1))\n"
           "(pad \"3\" smd rect (at 0 -0.8) (size 0.6 0.6) (layers \"F.Cu\") (net \"FAR\")"
           " (uuid D1_3))\n"
           "(pad \"2\" smd rect (at 2 0) (size 0.6 0.6) (layers \"F.Cu\") (net \"GND\")"
           " (uuid D1_2)))\n");
    mt_two_pads("U1", "Chip", at(30, 20), 90, "A", "FAR");
    mt_two_pads("C1", "1u", at(40, 20), 0, "GND", "GND");
    track("A", at(10, 20.8), at(30, 20.8), 0.3);
    track("FAR", at(20, 19.2), at(30, 19.2), 0.3);
    track("GND", at(22, 20), at(22, 30), 0.3);
    track("GND", at(22, 30), at(39.2, 30), 0.3);
    track("GND", at(39.2, 30), at(39.2, 20), 0.3);
    track("GND", at(39.2, 20), at(40.8, 20), 0.3);
    mt_via("ground", at(22, 25), "GND");
    mt_plane("GND", "In1.Cu", (CpBoardBox){at(1, 1), at(99, 79)}, NULL, 0U);
    CHECK(mt_open(), "a protection part with two lines");
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        const MaExample *example = ma_example(rules[i]);
        static const char *const both[] = {"S:D1.1 S:D1.3 V:J1 R:=GND", "S:D1 V:J1.1 R:=GND"};
        for (size_t k = 0U; k < 2U; ++k) {
            const uint32_t item = ma_add(example, both[k], MA_LIMIT_WIDE);
            expect_open(item, "D1.3 has no pin of the connector on its net.");
        }
        const uint32_t one = ma_add(example, "S:D1.1 V:J1.1 R:=GND", MA_LIMIT_WIDE);
        if (mt_judge(one)->state != CP_OBL_PASS) {
            CHECK(false, "the first line alone");
            ma_print(one, example->objects);
        }
    }
}

/* A pin without a net, a net without a trace, and one capacitor alone. */
static void test_nothing_to_compare(void)
{
    mt_board();
    mt_two_pads("U1", "Chip", at(20, 20), 0, "VDD", "GND");
    mt_two_pads("C1", "100n", at(25, 20), 0, "VDD", "GND");
    mt_two_pads("R1", "0", at(30, 20), 0, "", "ALONE");
    track("VDD", at(19.2, 20), at(24.2, 20), 0.2);
    CHECK(mt_open(), "objects that no rule can compare");
    const uint32_t order = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                         "S1:C1.1 V:U1.1 R:=GND", -1, 0);
    expect_open(order, "The order needs at least two capacitors.");
    expect_open(mt_obligation(CP_OBL_MECHANICS_TEST_ACCESS, "S:=VDD S:R1.1", -1, 5 * MM),
                "This check did not compare R1.1.");
    expect_open(mt_obligation(CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "S:=VDD", -1, 0),
                "This check did not compare VDD.");
    expect_open(mt_obligation(CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, "S:=VDD S:=ALONE", MM, -1),
                "ALONE has no trace.");
    /* The note names some of the objects and counts the others. */
    expect_open(mt_obligation(CP_OBL_MECHANICS_COURTYARD_OVERLAPS,
                              "S:=VDD S:=GND S:=ALONE A:=VDD A:=GND A:=ALONE", -1, 0),
                " and 2 other objects.");
}

void test_measure_account(void)
{
    test_one_more();
    test_not_fitted();
    test_supply_with_fuse();
    test_second_line();
    test_nothing_to_compare();
}
