#include <stdio.h>
#include <string.h>
#include "measure_changes.h"
#include "measure_truth.h"

/* A part that is not fitted, copper that is far away, and the order of the file.
 *
 * "fitted": a part that is not fitted is only the copper of its pads. The board is compared with two boards: one
 * has copper shapes and vias in place of the pads, and on the other one the part and its pads are gone.
 *
 * "far_1" and "far_2": more copper far from all parts and traces has no effect on a rule that names a part or a net. Some
 * of this copper is copper that the engine cannot know. The objects of this board are also in another order. */

enum {
#if defined(MT_SANITIZER)
    LEAST = 1,
    FAR_BOARDS = 6,
#elif !defined(NDEBUG)
    LEAST = 1,
    FAR_BOARDS = 24,
#else
    LEAST = 2,
    FAR_BOARDS = 48,
#endif
    PARTS = 4, /* The rules are in so many groups, one for each start of the program. */
    REPORTS = 40
};

static TrCounts counts;
static unsigned reports;

static void report(const char *what, CpOblRuleId rule, const TrAnswer *one, const TrAnswer *two)
{
    CHECK(false, cp_obl_rule(rule)->name);
    reports++;
    if (reports <= (unsigned)REPORTS) {
        printf("     %s\n", what);
        tr_print("this board ", one);
        tr_print("other board", two);
    }
}

/* ---- Parts that are not fitted ----------------------------------------------------------------- */

static const char *const parts[] = {
    "U1", "C1", "C2", "C3", "Y1", "C4", "C5", "J1", "D1", "U2", "C6", "L1", "R1", "R2", "R3", "C7", "J2", "R4",
    "U3", "J3", "L2", "TP1"};

/* A part that has an effect on the value of a rule, but the obligation does not name it. The part is so far
 * from its place on the board. For each other rule of this board, the obligation names all parts that the
 * rule uses. Routes with more parts are in test_measure_library.c. */
typedef struct {
    CpOblRuleId rule;
    const char *part;
    CpBoardPoint by;
} Used;

static const Used used[] = {
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, "J1", {0, 0}},
    {CP_OBL_PROTECTION_SIDE_BRANCH, "U2", {0, 0}},
    {CP_OBL_PROTECTION_PATH_ORDER, "U2", {0, 0}},
    {CP_OBL_ISOLATION_CREEPAGE, "J3", {0, 0}},
    {CP_OBL_ISOLATION_BRIDGES, "U1", {0, 0}},
    {CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "C2", {-5 * MM, 0}},
    {CP_OBL_MECHANICS_HEIGHT, "C3", {30 * MM, 20 * MM}},     /* It is higher, and goes to the area. */
    {CP_OBL_MECHANICS_TEST_ACCESS, "C3", {10 * MM, 46500 * UM}}}; /* It goes to the test pad. */

static const Used *used_by(CpOblRuleId rule)
{
    for (size_t i = 0U; i < sizeof used / sizeof used[0]; ++i) {
        if (used[i].rule == rule) {
            return &used[i];
        }
    }
    return NULL;
}

enum { FITTED = 0, UNFITTED = 1, COPPER = 2, GONE = 3, BOARDS = 4 };

/* These rules measure traces between pads. The pads stay in the file, so a trace ends at them and has its
 * fan-out there, and copper at them is connected. A copper shape in their place is no pad: it makes the length and
 * the impedance of a trace unknown. */
static bool ends_at_pads(CpOblRuleId rule)
{
    const CpOblFamily family = cp_obl_rule(rule)->family;
    return (bool)(family == CP_OBL_FAMILY_MATCHING || family == CP_OBL_FAMILY_PAIR
                  || family == CP_OBL_FAMILY_IMPEDANCE || rule == CP_OBL_CRITICAL_SPACING
                  || rule == CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE || rule == CP_OBL_CRITICAL_RESET_EDGE_DISTANCE
                  || rule == CP_OBL_RETURN_PLANE_CROSSINGS || rule == CP_OBL_RETURN_UNCONNECTED_COPPER
                  || rule == CP_OBL_OSCILLATOR_SIGNAL_DISTANCE || rule == CP_OBL_SWITCHING_FEEDBACK_DISTANCE);
}

/* These rules compare bodies, so the pads have no effect. */
static bool compares_bodies(CpOblRuleId rule)
{
    return (bool)(rule == CP_OBL_MECHANICS_COURTYARD_OVERLAPS || rule == CP_OBL_MECHANICS_HEIGHT
                  || rule == CP_OBL_MECHANICS_TEST_ACCESS);
}

/* The copper of the pads has an effect on these rules, so the result can be another one if this copper goes
 * away with the part. No other rule can see the pads. */
static bool sees_pads(CpOblRuleId rule)
{
    return (bool)((ends_at_pads(rule) && rule != CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE
                   && rule != CP_OBL_CRITICAL_RESET_EDGE_DISTANCE && rule != CP_OBL_RETURN_PLANE_CROSSINGS)
                  || rule == CP_OBL_CRITICAL_GUARD_RING_GAPS || rule == CP_OBL_DECOUPLING_LOOP_INDUCTANCE
                  || rule == CP_OBL_HEAT_PLANE_CONTACT || rule == CP_OBL_SWITCHING_NODE_AREA);
}

/* These rules measure the copper of a net or of a barrier: a named part only says which. */
static bool names_copper(CpOblRuleId rule)
{
    const CpOblFamily family = cp_obl_rule(rule)->family;
    return (bool)(family == CP_OBL_FAMILY_MATCHING || family == CP_OBL_FAMILY_PAIR
                  || family == CP_OBL_FAMILY_IMPEDANCE || family == CP_OBL_FAMILY_RETURN
                  || family == CP_OBL_FAMILY_STACKUP || family == CP_OBL_FAMILY_CRITICAL
                  || family == CP_OBL_FAMILY_ISOLATION || rule == CP_OBL_MECHANICS_TEST_ACCESS
                  || rule == CP_OBL_GENERAL_TRACE_LENGTH || rule == CP_OBL_GENERAL_VIA_COUNT);
}

/* The boards: the part is there, it is not fitted, its pads are copper shapes and vias, and it is gone. */
static bool open_boards(MaBoard *board, const char *part, uint32_t number, TrAnswers answers[BOARDS])
{
    bool good = true;
    for (int i = 0; good && i < (int)BOARDS; ++i) {
        board->only_pads = i == (int)COPPER ? part : NULL;
        board->gone_part = i == (int)GONE ? part : NULL;
        ma_board(board);
        good = (bool)((i != (int)UNFITTED || mc_not_fitted(part)) && tr_open(&answers[i], number));
    }
    return good;
}

static void compare(const char *what, CpOblRuleId rule, const TrAnswer *own, const TrAnswer *other)
{
    if (!tr_is_equal(own, other) || own->state != other->state) {
        report(what, rule, own, other);
    }
}

/* The obligation names the part. */
static void check_named(const char *what, CpOblRuleId rule, const TrAnswers answers[BOARDS])
{
    const TrAnswer *own = &answers[UNFITTED].rules[rule];
    if (names_copper(rule)) {
        compare(what, rule, own, &answers[FITTED].rules[rule]);
    } else if (own->state == CP_OBL_PASS || tr_can_pass(own) || tr_differs(own, &answers[FITTED].rules[rule])) {
        report(what, rule, own, &answers[FITTED].rules[rule]);
    } else {
        /* The result needs this part. A fault of another part stays: see test_measure_left_out.c. */
    }
}

static void check_rules(const char *what, const char *part, const TrAnswers answers[BOARDS])
{
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const CpOblRuleId rule = (CpOblRuleId)id;
        const TrAnswer *own = &answers[UNFITTED].rules[id];
        const bool target = (bool)(part[0] == 'T' && rule == CP_OBL_MECHANICS_TEST_ACCESS);
        if (tr_names(rule, part)) {
            check_named(what, rule, answers);
            continue;
        }
        compare(what, rule, own, &answers[ends_at_pads(rule) || target ? (int)FITTED
                                          : compares_bodies(rule)      ? (int)GONE
                                                                       : (int)COPPER].rules[id]);
        if (!sees_pads(rule) && !target) {
            compare(what, rule, own, &answers[GONE].rules[id]);
        }
        counts.effects[id] += tr_is_equal(own, &answers[FITTED].rules[id]) ? 0U : 1U;
        counts.results[id] += tr_decides(own) ? 1U : 0U;
    }
}

static void run_fitted(uint32_t number, CpOblRuleId focus)
{
    static TrAnswers answers[BOARDS];
    uint32_t seed = number * 7919U + 31U;
    MaBoard board;
    char what[96];
    tr_board(&seed, &board);
    const char *part = parts[tr_below(&seed, (uint32_t)(sizeof parts / sizeof parts[0]))];
    const Used *own_part = used_by(focus);
    if (own_part != NULL && number < (uint32_t)CP_OBL_RULE_COUNT) {
        const MaBoard plain = {.layers = 4U, .other_facts = true, .moved = own_part->part, .by = own_part->by};
        part = own_part->part;
        board = plain;
    }
    (void)snprintf(what, sizeof what, "board %u without %s", (unsigned)number, part);
    if (open_boards(&board, part, number, answers)) {
        check_rules(what, part, answers);
    }
}

/* ---- Copper that is far away -------------------------------------------------------------------- */

enum { COUNTERSUNK_HOLE = 8, SAME_COPPER = 99 };

static const char *const far_names[] = {
    "a trace with two pads", "a text", "a zone without a fill of a new net", "a ground via with a counterbore",
    "a part on the ground net", "a zone without a fill of the ground net", "a net tie", "a high part",
    "a hole with a countersink", "a zone without a fill of VDD", "a hatched shape", "a text on the other side"};

static void far_pad(const char *name, double x, double y, const char *net, const char *more)
{
    mt_add("(footprint \"T:Far\" (layer \"F.Cu\") (uuid %s) (at %.3f %.3f)%s\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.Fab\") (uuid %s_r))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"%s\") (uuid %s_1)))\n",
           name, x, y, more, name, name, net, name);
}

static void far_zone(double x, double y, const char *net)
{
    mt_add("(zone (net \"%s\") (layer \"F.Cu\") (uuid farz) (hatch edge 0.5)\n"
           "(connect_pads yes (clearance 0.2)) (min_thickness 0.2) (fill yes)\n"
           "(polygon (pts (xy %.3f %.3f) (xy %.3f %.3f) (xy %.3f %.3f) (xy %.3f %.3f))))\n", net, x, y,
           x + 3.0, y, x + 3.0, y + 2.0, x, y + 2.0);
}

static void far_text(double x, double y, const char *layer)
{
    mt_add("(gr_text \"Far\" (at %.3f %.3f) (layer \"%s\") (uuid fart)\n"
           "(effects (font (size 1 1) (thickness 0.15))))\n", x, y, layer);
}

static void far_track(double x, double y, const char *net)
{
    const CpBoardPoint from = {(int32_t)(x * 1000.0) * UM, (int32_t)(y * 1000.0) * UM};
    const CpBoardPoint to = {from.x + 4 * MM, from.y};
    mt_track("F.Cu", from, to, 200 * UM, net);
}

static void add_far(unsigned kind, double x, double y)
{
    switch (kind) {
    case 0U:
        far_pad("TP91", x, y, "FAR", "");
        far_pad("TP92", x + 4.0, y, "FAR", "");
        far_track(x, y, "FAR");
        break;
    case 1U:
        far_text(x, y, "F.Cu");
        break;
    case 2U:
        far_zone(x, y, "FAR");
        break;
    case 3U:
        mt_add("(via (at %.3f %.3f) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
               " (front_post_machining counterbore (size 1) (depth 0.2)) (net \"GND\") (uuid farv))\n", x, y);
        break;
    case 4U:
        far_pad("R91", x, y, "GND", "");
        break;
    case 5U:
        far_zone(x, y, "GND");
        break;
    case 6U:
        mt_add("(footprint \"NetTie:NetTie-2_SMD_Pad0.5mm\" (layer \"F.Cu\") (uuid NT91) (at %.3f %.3f)\n"
               "(net_tie_pad_groups \"1, 2\")\n"
               "(fp_poly (pts (xy -0.5 -0.25) (xy 0.5 -0.25) (xy 0.5 0.25) (xy -0.5 0.25))\n"
               " (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\") (uuid NT91_p))\n"
               "(pad \"1\" smd circle (at -0.5 0) (size 0.5 0.5) (layers \"F.Cu\") (net \"FAR\") (uuid NT91_1))\n"
               "(pad \"2\" smd circle (at 0.5 0) (size 0.5 0.5) (layers \"F.Cu\") (net \"FAR2\")"
               " (uuid NT91_2)))\n", x, y);
        break;
    case 7U:
        far_pad("L91", x, y, "FAR", "\n(property \"Height\" \"99 mm\" (at 0 0) (layer \"F.Fab\") (uuid L91_h))");
        break;
    case 8U:
        mt_add("(footprint \"T:Hole\" (layer \"F.Cu\") (uuid H91) (at %.3f %.3f)\n"
               "(pad \"\" np_thru_hole circle (at 0 0) (size 2 2) (drill 2) (layers \"*.Cu\" \"*.Mask\")\n"
               " (front_post_machining countersink (size 4) (angle 90)) (uuid H91_1)))\n", x, y);
        break;
    case 9U:
        far_zone(x, y, "VDD");
        break;
    case 10U:
        mt_add("(gr_rect (start %.3f %.3f) (end %.3f %.3f) (stroke (width 0.1) (type solid)) (fill hatch)"
               " (layer \"F.Cu\") (net \"FAR\") (uuid farh))\n", x, y, x + 2.0, y + 2.0);
        break;
    default:
        far_text(x, y, "B.Cu");
        break;
    }
}

/* The definition of these rules has all copper or all parts of the board. */
static bool has_all_of_board(CpOblRuleId rule)
{
    return (bool)(rule == CP_OBL_RETURN_UNCONNECTED_COPPER || rule == CP_OBL_MECHANICS_COURTYARD_OVERLAPS
                  || rule == CP_OBL_RETURN_GROUND_SPLITS || rule == CP_OBL_STACKUP_ASYMMETRY
                  || rule == CP_OBL_STACKUP_PLANE_DISTANCE);
}

/* These rules follow the ground copper over the complete board, so unknown copper of the ground has an effect
 * from each place: the result is NOT CHECKED. See "Proven values" in docs/layout-measurements.md. */
static bool follows_ground(CpOblRuleId rule)
{
    return (bool)(rule == CP_OBL_RETURN_MISSING_GROUND_VIA || rule == CP_OBL_RETURN_GROUND_VIA_DISTANCE
                  || rule == CP_OBL_PROTECTION_TRACE_WIDTH || rule == CP_OBL_HEAT_PLANE_CONTACT
                  || rule == CP_OBL_HEAT_PAD_VIAS || rule == CP_OBL_HEAT_COPPER_AREA
                  || rule == CP_OBL_CRITICAL_GUARD_RING_GAPS);
}

/* Unknown copper has an effect here, also from far away. If the other board has no via for a ground pin, the new copper
 * can be the missing connection. A hole through the fill of a barrier zone is an edge of this copper. */
static bool can_be_open(CpOblRuleId rule, unsigned kind, const TrAnswer *other)
{
    const bool ground = (bool)(rule == CP_OBL_PROTECTION_GROUND_VIA_DISTANCE
                               || rule == CP_OBL_DECOUPLING_OWN_GROUND_VIA);
    return (bool)(follows_ground(rule) || (ground && other->bad[0] == INT64_MAX)
                  || (rule == CP_OBL_ISOLATION_CREEPAGE && kind == (unsigned)COUNTERSUNK_HOLE));
}

/* kind is the number of the new copper, or SAME_COPPER for a board that must be equal. */
static void compare_equal(const char *what, const TrAnswers *own, const TrAnswers *other, unsigned kind)
{
    const bool all = (bool)(kind == (unsigned)SAME_COPPER);
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const TrAnswer *one = &own->rules[id];
        const TrAnswer *two = &other->rules[id];
        const bool open = (bool)(!all && one->state == CP_OBL_NOT_CHECKED && can_be_open((CpOblRuleId)id, kind, two));
        if ((all || !has_all_of_board((CpOblRuleId)id)) && !open
            && (!tr_is_equal(one, two) || one->state != two->state)) {
            report(what, (CpOblRuleId)id, one, two);
        }
    }
}

static void run_far(uint32_t number)
{
    static TrAnswers answers[3];
    uint32_t seed = number * 7919U + 47U;
    MaBoard board;
    char what[128];
    tr_board(&seed, &board);
    board.features = 0U; /* They are in the area for the new copper. */
    const unsigned kind = number % (unsigned)(sizeof far_names / sizeof far_names[0]);
    const double x = (double)tr_from(&seed, 42000, 68000) / 1000.0;
    const double y = (double)tr_from(&seed, 50000, 74000) / 1000.0;
    ma_board(&board);
    if (!tr_open(&answers[0], number)) {
        return;
    }
    ma_board(&board);
    mt_shuffle(number);
    (void)snprintf(what, sizeof what, "board %u in another order", (unsigned)number);
    if (tr_open(&answers[1], number)) {
        compare_equal(what, &answers[1], &answers[0], (unsigned)SAME_COPPER);
    }
    ma_board(&board);
    add_far(kind, x, y);
    mt_shuffle(number + 1U);
    (void)snprintf(what, sizeof what, "board %u with %s at %.3f %.3f", (unsigned)number, far_names[kind], x, y);
    if (tr_open(&answers[2], number)) {
        compare_equal(what, &answers[2], &answers[0], kind);
    }
}

/* ---- The tests --------------------------------------------------------------------------------------- */

static void start(void)
{
    mt_board();
    ma_board(&(MaBoard){.layers = 4U});
    CHECK(mt_open(), "open the first board");
    tr_start();
}

/* The seeds are fixed, so a failure is the same on each computer. The comparisons are true for each seed. The check of the
 * effects is only true for the seeds here: with other seeds, a rule can need more boards. */
void test_measure_fitted(unsigned part)
{
    start();
    for (uint32_t id = part; id < (uint32_t)CP_OBL_RULE_COUNT; id += (uint32_t)PARTS * (uint32_t)MT_EACH) {
        for (uint32_t i = 0U; i < (uint32_t)LEAST; ++i) {
            run_fitted(i * (uint32_t)CP_OBL_RULE_COUNT + id, (CpOblRuleId)id);
        }
        printf("     %-34s %3u effects, %3u results\n", cp_obl_rule((CpOblRuleId)id)->name,
               counts.effects[id], counts.results[id]);
        CHECK(used_by((CpOblRuleId)id) == NULL || counts.effects[id] > 0U, "the part has an effect on the rule");
    }
}

/* Each of the two groups has half of the boards. */
void test_measure_far(unsigned part)
{
    start();
    for (uint32_t i = part; i < (uint32_t)FAR_BOARDS; i += 2U) {
        run_far(i);
    }
}
