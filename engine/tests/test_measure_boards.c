#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_all.h"
#include "measure_changes.h"

/* Boards with an answer that a person calculated from the definition. Each board comes from a review: the first
 * program gave another answer. A part is there, or it is not fitted, or it is gone and its traces are still
 * there. */

enum { THERE = 0, UNFITTED = 1, GONE = 2, KINDS = 3 };

static const char *const kinds[KINDS] = {"fitted", "not fitted", "gone"};

static CpBoardPoint at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return point;
}

static const CpBoardBox FULL = {{MM, MM}, {99 * MM, 79 * MM}};

static void expect(uint32_t item, CpOblState state, const char *label, int kind)
{
    char text[96];
    (void)snprintf(text, sizeof text, "%s, %s", label, kinds[kind]);
    if (mt_judge(item)->state != state) {
        CHECK(false, text);
        ma_print(item, text);
    }
}

/* Open the board with the part "NAME" as it is, not fitted, or after somebody left it out. */
static void open_with(const char *name, int kind)
{
    CHECK((kind != (int)UNFITTED || mc_not_fitted(name)) && mt_open(), name);
}

/* ---- Parts that are not fitted ----------------------------------------------------------------------- */

/* R2 is in series on a sense line, and R3 is a second place for it. C9 is between the two lines. */
static void test_sense_places(void)
{
    static const char *const names[] = {"R3", "C9"};
    mt_board();
    for (int i = 0; i < 2 * (int)KINDS; ++i) {
        const int kind = i % (int)KINDS;
        const char *name = names[i / (int)KINDS];
        mt_again();
        mt_two_pads("R1", "10m", at(10, 20), 90, "IN", "OUT"); /* Pads at (10, 20.8) and (10, 19.2). */
        mt_track("F.Cu", at(10, 20.8), at(20, 20.8), 200 * UM, "IN");
        mt_two_pads("R2", "10", at(20.8, 20.8), 0, "IN", "FILT");
        mt_track("F.Cu", at(21.6, 20.8), at(30, 20.8), 200 * UM, "FILT");
        mt_track("F.Cu", at(10, 19.2), at(30, 19.2), 200 * UM, "OUT");
        mt_two_pads("U1", "Amp", at(30, 20), 90, "FILT", "OUT");
        if (i < (int)KINDS) {
            mt_track("F.Cu", at(20, 20.8), at(20, 24), 200 * UM, "IN");
            mt_track("F.Cu", at(21.6, 20.8), at(21.6, 24), 200 * UM, "FILT");
        }
        if (kind != (int)GONE) {
            mt_two_pads(name, "10", i < (int)KINDS ? at(20.8, 24) : at(15, 20), i < (int)KINDS ? 0 : 90,
                        "IN", i < (int)KINDS ? "FILT" : "OUT");
        }
        open_with(name, kind);
        const bool load = (bool)(i >= (int)KINDS && kind == (int)THERE);
        expect(mt_obligation(CP_OBL_SENSE_OFF_PAD_STARTS, "S:R1.1 S:R1.2 V:U1.1 V:U1.2", -1, 0),
               load ? CP_OBL_FAIL : CP_OBL_PASS, name, kind);
    }
}

/* C2 is nearer to the only via than C1. */
static void test_own_via_places(void)
{
    mt_board();
    for (int kind = 0; kind < (int)KINDS; ++kind) {
        mt_again();
        mt_two_pads("C1", "100n", at(20, 20), 0, "VDD", "GND");
        mt_track("F.Cu", at(20.8, 20), at(24, 20), 200 * UM, "GND");
        mt_via("V1", at(24, 20), "GND");
        if (kind != (int)GONE) {
            mt_two_pads("C2", "100n", at(25.4, 20), 180, "VDD", "GND");
        }
        mt_track("F.Cu", at(24, 20), at(24.6, 20), 200 * UM, "GND");
        mt_plane("GND", "In1.Cu", FULL, NULL, 0U);
        open_with("C2", kind);
        expect(mt_obligation(CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 R:=GND", -1, 4 * MM),
               kind == (int)THERE ? CP_OBL_FAIL : CP_OBL_PASS, "a via beside two capacitors", kind);
    }
}

/* A narrow trace goes to the load R9. F1 is between the nets RAW and VB. */
static void test_loads(void)
{
    mt_board();
    for (int i = 0; i < 2 * (int)KINDS; ++i) {
        const int kind = i % (int)KINDS;
        const char *name = i < (int)KINDS ? "R9" : "F1";
        mt_again();
        mt_two_pads("J1", "In", at(9.2, 20), 0, "GND", "RAW");
        mt_track("F.Cu", at(10, 20), at(29.2, 20), 700 * UM, "RAW");
        if (kind != (int)GONE || i < (int)KINDS) {
            mt_two_pads("F1", "1A", at(30, 20), 0, "RAW", "VB");
        }
        mt_track("F.Cu", at(30.8, 20), at(59.2, 20), 700 * UM, "VB");
        mt_two_pads("U1", "Load", at(60, 20), 0, "VB", "GND");
        if (i < (int)KINDS) {
            mt_track("F.Cu", at(40, 20), at(40, 30), 100 * UM, "VB");
        }
        if (i < (int)KINDS && kind != (int)GONE) {
            mt_two_pads("R9", "1k", at(40.8, 30), 0, "VB", "GND");
        }
        open_with(name, kind);
        if (i < (int)KINDS) {
            expect(mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VB", 500 * UM, -1),
                   kind == (int)THERE ? CP_OBL_FAIL : CP_OBL_PASS, "the width of a supply net", kind);
        } else {
            expect(mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=RAW S:=VB V:J1.2 V:U1.1", 500 * UM, -1),
                   kind == (int)THERE ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, "a fuse between two nets", kind);
        }
    }
}

/* The reference of the protection part has no effect: many arrays of diodes are named U5. */
static void test_subject_places(void)
{
    static const struct {
        CpOblRuleId rule;
        int64_t min;
        int64_t max;
    } rules[] = {{CP_OBL_PROTECTION_CONNECTOR_DISTANCE, -1, 40 * MM}, {CP_OBL_PROTECTION_PATH_ORDER, -1, 0},
                 {CP_OBL_PROTECTION_SIDE_BRANCH, -1, MM}, {CP_OBL_PROTECTION_TRACE_WIDTH, 100 * UM, -1},
                 {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, -1, 3 * MM}};
    static const char *const names[] = {"D1", "U5", "J9", "IC2"};
    mt_board();
    for (size_t i = 0U; i < 2U * sizeof names / sizeof names[0]; ++i) {
        const char *name = names[i / 2U];
        char objects[2][64];
        (void)snprintf(objects[0], sizeof objects[0], "S:%s.1 V:J1.2 R:=GND", name);
        (void)snprintf(objects[1], sizeof objects[1], "S:%s.2 R:=GND", name);
        mt_again();
        mt_two_pads("J1", "In", at(10, 20), 0, "GND", "LINE");
        mt_track("F.Cu", at(10.8, 20), at(39.2, 20), 200 * UM, "LINE");
        mt_two_pads(name, "TVS", at(40, 20), 0, "LINE", "GND");
        mt_track("F.Cu", at(40.8, 20), at(42, 20), 800 * UM, "GND");
        mt_via("V2", at(42, 20), "GND");
        mt_track("F.Cu", at(39.2, 20), at(39.2, 30), 200 * UM, "LINE");
        mt_track("F.Cu", at(39.2, 30), at(59.2, 30), 200 * UM, "LINE");
        mt_two_pads("U1", "MCU", at(60, 30), 0, "LINE", "GND");
        mt_plane("GND", "In1.Cu", FULL, NULL, 0U);
        open_with(name, (int)(i % 2U));
        for (size_t k = 0U; k < sizeof rules / sizeof rules[0]; ++k) {
            const bool ground = (bool)(rules[k].rule == CP_OBL_PROTECTION_GROUND_VIA_DISTANCE);
            expect(mt_obligation(rules[k].rule, objects[ground ? 1 : 0], rules[k].min, rules[k].max),
                   i % 2U == 0U ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, name, (int)(i % 2U));
        }
    }
}

/* A capacitor goes across the barrier, and the obligation does not name it. */
static void test_barrier_places(void)
{
    mt_board();
    for (int kind = 0; kind < (int)KINDS; ++kind) {
        mt_again();
        mt_two_pads("U1", "Opto", at(50, 20), 0, "GND", "GND_ISO");
        if (kind != (int)GONE) {
            mt_two_pads("C9", "1n", at(50, 60), 0, "GND", "GND_ISO");
        }
        open_with("C9", kind);
        expect(mt_obligation(CP_OBL_ISOLATION_CLEARANCE, "S:U1 R:=GND R:=GND_ISO", 700 * UM, -1),
               kind == (int)THERE ? CP_OBL_NOT_CHECKED : CP_OBL_PASS, "a capacitor across the barrier", kind);
    }
}

/* ---- The tests ----------------------------------------------------------------------------------------- */

void test_measure_boards(void)
{
    test_sense_places();
    test_own_via_places();
    test_loads();
    test_subject_places();
    test_barrier_places();
}
