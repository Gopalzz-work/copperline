#include "measure_testing.h"
#include <string.h>

/* The values of decoupling capacitors in parallel, and their order at the pin. */

/* An IC with one supply pin at (50, 40): VDD is the pad "1" with 1 mm x 1 mm, and GND is
 * the pad "2" 2 mm below it. */
static void chip(void)
{
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 50 40)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\")\n"
           " (net \"VDD\") (pintype \"power_in\") (uuid U1_1))\n"
           "(pad \"2\" smd rect (at 0 2) (size 1 1) (layers \"F.Cu\")\n"
           " (net \"GND\") (pintype \"power_in\") (uuid U1_2)))\n");
}

/* The pad of the capacitor with VDD starts gap to the right of the pin: its origin is
 * 0.5 + gap + 0.4 + 0.8 to the right. */
static CpBoardPoint beside(int32_t gap)
{
    const CpBoardPoint at = {50 * MM + 1700 * UM + gap, 40 * MM};
    return at;
}

static void capacitor(const char *name, const char *value, int32_t gap)
{
    mt_two_pads(name, value, beside(gap), 0, "VDD", "GND");
}

typedef struct {
    const char *one;
    const char *two;
    int64_t ratio;
    int64_t error;
} Pair;

/* The largest value divided by the smallest one, calculated by hand. */
static void test_ratio(void)
{
    static const Pair pairs[] = {
        {"4u7", "100n", 47 * (int64_t)CP_OBL_SCALE, 0},
        {"100n/50V", "4.7 uF", 47 * (int64_t)CP_OBL_SCALE, 0},
        {"0.1uF", "100nF", CP_OBL_SCALE, 0},
        {"10u", "3u3", 3030303, 1}, /* 3.0303030... */
        {"22p", "47u", 2136363636364, 1}, /* 2136363.636363636... */
        {"1000\xC2\xB5", "10mF", 10 * (int64_t)CP_OBL_SCALE, 0}, /* 1000 with a micro sign. */
        {"0u15", "100n", 1500000, 0}
    };
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        mt_board();
        chip();
        capacitor("C1", pairs[i].one, 1 * MM);
        capacitor("C2", pairs[i].two, 5 * MM);
        CHECK(mt_open(), pairs[i].one);
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO,
                                            "S:C1.1 S:C2.1 S:C2.2 V:U1.1 R:=GND", -1,
                                            pairs[i].ratio + 1);
        mt_expect(item, CP_OBL_PASS, pairs[i].ratio, 0);
        CHECK(mt_judge(item)->measured.error == pairs[i].error, "the error");
        CHECK(mt_judge(item)->measured.examined == 2U, "two capacitors");
        const uint32_t less = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO,
                                            "S:C1 S:C2 V:=VDD", -1, pairs[i].ratio - 2);
        mt_expect(less, CP_OBL_FAIL, pairs[i].ratio, 0);
        CHECK(mt_fix(less)[0] == '\0', "the engine cannot select another capacitor");
    }
}

/* The note and the place name the largest and the smallest one of three, and another value
 * of the middle one or of an end changes the answer as it must. */
static void test_ratio_of_three(void)
{
    mt_board();
    chip();
    capacitor("C1", "1u", 1 * MM);
    capacitor("C2", "10u", 5 * MM);
    capacitor("C3", "100n", 9 * MM);
    CHECK(mt_open(), "three capacitors");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO,
                                        "S:C1.1 S:C2.1 S:C3.1 V:U1.1", -1, 50 * MM);
    mt_expect(item, CP_OBL_FAIL, 100 * MM, 0);
    CHECK(mt_note_has(item, "C2 has 10u, and C3 has 100n. 100 is the ratio."), "the note");
    CHECK(mt_place_near(item, beside(5 * MM), 0), "the largest one");
    mt_again();
    chip();
    capacitor("C1", "4u7", 1 * MM);
    capacitor("C2", "10u", 5 * MM);
    capacitor("C3", "1u", 9 * MM);
    CHECK(mt_open(), "nearer values");
    mt_expect(item, CP_OBL_PASS, 10 * MM, 0);
}

/* A capacitor that cannot be compared, and what the note says about it. */
typedef struct {
    const char *text;
    const char *note;
} Bad;

static void test_not_compared(void)
{
    static const Bad values[] = {
        {"", "C2 has no value that is clearly a capacitance."},
        {"104", "C2 has no value that is clearly a capacitance."},
        {"100", "C2 has no value that is clearly a capacitance."},
        {"10k", "C2 has no value that is clearly a capacitance."},
        {"0.1", "C2 has no value that is clearly a capacitance."},
        {"0.01", "C2 has no value that is clearly a capacitance."},
        {"0.1F", "C2 has no value that is clearly a capacitance."},
        {"100nH", "C2 has no value that is clearly a capacitance."},
        {"DNP", "C2 has no value that is clearly a capacitance."}
    };
    for (size_t i = 0U; i < sizeof values / sizeof values[0]; ++i) {
        mt_board();
        chip();
        capacitor("C1", "100n", 1 * MM);
        capacitor("C2", values[i].text, 5 * MM);
        CHECK(mt_open(), values[i].text);
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO,
                                            "S:C1.1 S:C2.1 V:U1.1", -1, 10 * MM);
        mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
        CHECK(mt_note_has(item, values[i].note), values[i].text);
        CHECK(mt_judge(item)->measured.skipped == 1U, "one is not compared");
    }
}

static void not_parallel(const char *what, const char *note)
{
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO,
                                        "S:C1.1 S:C2.1 V:U1.1 R:=GND", -1, 10 * MM);
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, note), what);
    const uint32_t order = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                         "S1:C1.1 S2:C2.1 V:U1.1 R:=GND", -1, 0);
    mt_expect_reason(order, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(order, note), what);
}

/* A capacitor in series, one without a net, and one that is not fitted are not in
 * parallel. */
static void test_not_parallel(void)
{
    mt_board();
    chip();
    capacitor("C1", "100n", 1 * MM);
    mt_two_pads("C2", "1u", beside(5 * MM), 0, "VDD", "OUT");
    CHECK(mt_open(), "another net");
    not_parallel("another net", "C2 is not in parallel with the other capacitors.");
    mt_board();
    chip();
    capacitor("C1", "100n", 1 * MM);
    mt_two_pads("C2", "1u", beside(5 * MM), 0, "", "GND");
    CHECK(mt_open(), "a pad without a net");
    not_parallel("no net", "C2 is not between the net of the pin and one other net.");
    mt_board();
    chip();
    capacitor("C1", "100n", 1 * MM);
    mt_add("(footprint \"T:P2\" (layer \"F.Cu\") (uuid C2) (at 60 40) (attr smd dnp)\n"
           "(property \"Reference\" \"C2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(property \"Value\" \"1u\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"VDD\")"
           " (uuid C2_1))\n"
           "(pad \"2\" smd rect (at 2 0) (size 1 1) (layers \"F.Cu\") (net \"GND\")"
           " (uuid C2_2)))\n");
    CHECK(mt_open(), "a part that is not fitted");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO,
                                        "S:C1.1 S:C2.1 V:U1.1 R:=GND", -1, 10 * MM);
    CHECK(mt_judge(item)->state == CP_OBL_NOT_CHECKED
          && mt_note_has(item, "C2 is marked as not fitted."), "not fitted");
}

/* One capacitor has the ratio 1. A part that is not on the board, or no part at all, never
 * passes. */
static void test_missing(void)
{
    mt_board();
    chip();
    capacitor("C1", "100n", 1 * MM);
    CHECK(mt_open(), "one capacitor");
    const uint32_t one = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO, "S:C1.1 V:U1.1", -1,
                                       1 * MM);
    mt_expect(one, CP_OBL_PASS, 1 * MM, 0);
    const uint32_t lost = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO,
                                        "S:C1.1 S:C9.1 V:U1.1", -1, 1 * MM);
    CHECK(mt_judge(lost)->state != CP_OBL_PASS, "C9 is not there");
    const uint32_t order = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                         "S1:C1.1 S2:C9.1 V:U1.1", -1, 0);
    CHECK(mt_judge(order)->state != CP_OBL_PASS, "C9 has no order");
    const uint32_t net = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO, "S:=VDD V:U1.1", -1,
                                       1 * MM);
    CHECK(mt_judge(net)->state == CP_OBL_NOT_CHECKED, "a net is not a capacitor");
    const uint32_t pins = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO,
                                        "S:C1.1 V:U1.1 V:U1.2", -1, 1 * MM);
    CHECK(mt_judge(pins)->state == CP_OBL_NOT_CHECKED, "two pins have two groups");
    const uint32_t supply = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER, "S1:C1.1 V:=VDD",
                                          -1, 0);
    CHECK(mt_judge(supply)->state == CP_OBL_NOT_CHECKED, "an order needs a pin");
}

/* C2 with rank 1 must be the nearest, but C1 is. The two are equal parts, so the fix lets
 * them change places. */
static void test_order(void)
{
    CpBoardPoint one = {0, 0};
    CpBoardPoint two = {0, 0};
    mt_board();
    chip();
    capacitor("C1", "1u", 1 * MM);
    capacitor("C2", "100n", 5 * MM);
    CHECK(mt_open(), "the wrong order");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                        "S2:C1.1 S1:C2.1 V:U1.1", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_judge(item)->measured.examined == 2U, "two capacitors");
    CHECK(mt_note_has(item, "C1 is 1 mm from the pin, but C2 with a smaller rank is 5 mm "
                            "from it."), "the note");
    CHECK(mt_place_near(item, (CpBoardPoint){51500 * UM, 40 * MM}, 500 * UM), "C1");
    CHECK(mt_fix_move(item, "C1", &one) && mt_fix_move(item, "C2", &two), "two moves");
    CHECK(one.x == beside(5 * MM).x && two.x == beside(1 * MM).x, "they change places");
    CHECK(mt_predicted(item) == 0, "no capacitor is then in the wrong order");
    mt_again();
    chip();
    mt_two_pads("C1", "1u", one, 0, "VDD", "GND");
    mt_two_pads("C2", "100n", two, 0, "VDD", "GND");
    CHECK(mt_open(), "the correct order");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* As near is also wrong. These distances are along an axis and have no error, so a difference of 2 nm counts. Two capacitors
 * with the same rank have no order, so there is nothing to compare. */
static void test_same_distance(void)
{
    static const int32_t more[] = {0, 2, 10};
    static const CpOblState states[] = {CP_OBL_FAIL, CP_OBL_PASS, CP_OBL_PASS};
    for (size_t i = 0U; i < 3U; ++i) {
        mt_board();
        chip();
        mt_two_pads("C1", "100n", beside(1 * MM), 0, "VDD", "GND");
        /* On the other side of the pin, with the angle 180. */
        mt_two_pads("C2", "1u", (CpBoardPoint){47300 * UM - more[i], 40 * MM}, 180, "VDD",
                    "GND");
        CHECK(mt_open(), "two sides");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                            "S1:C1.1 S2:C2.1 V:U1.1", -1, 0);
        mt_expect(item, states[i], states[i] == CP_OBL_FAIL ? 1 * MM : 0, 0);
        CHECK(mt_fix(item)[0] == '\0', "an exchange does not help");
        const uint32_t same = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                            "S1:C1.1 S1:C2.1 V:U1.1", -1, 0);
        CHECK(mt_judge(same)->state == CP_OBL_NOT_CHECKED
              && mt_note_has(same, "All capacitors have the same rank"), "no order");
    }
}

/* Four capacitors in the opposite order: 3 of them are nearer than one with a smaller
 * rank. The first place is that of the nearest one. */
static void test_four(void)
{
    static const char *const names[] = {"C1", "C2", "C3", "C4"};
    CpBoardPoint to[4] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
    mt_board();
    chip();
    for (int i = 0; i < 4; ++i) {
        capacitor(names[i], "1u", (1 + 4 * i) * MM);
    }
    CHECK(mt_open(), "four capacitors");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                        "S4:C1.1 S3:C2.1 S2:C3.1 S1:C4.1 V:U1.1", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 3 * MM, 0);
    CHECK(mt_note_has(item, "C1 is 1 mm from the pin, but C4 with a smaller rank is 13 mm "
                            "from it."), "the note names the farthest one");
    mt_again();
    chip();
    for (int i = 0; i < 4; ++i) {
        CHECK(mt_fix_move(item, names[i], &to[i]), names[i]);
        CHECK(to[i].x == beside((13 - 4 * i) * MM).x, "the opposite order");
    }
    for (int i = 0; i < 4; ++i) {
        mt_two_pads(names[i], "1u", to[i], 0, "VDD", "GND");
    }
    CHECK(mt_open(), "after the fix");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* Parts that are not equal cannot change places. A subject with two ranks has none. */
static void test_no_exchange(void)
{
    mt_board();
    chip();
    capacitor("C1", "1u", 1 * MM);
    mt_two_pads("C2", "100n", beside(5 * MM), 180, "GND", "VDD");
    CHECK(mt_open(), "another angle");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                        "S2:C1.1 S1:C2 V:U1.1", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_fix(item)[0] == '\0', "no fix for another angle");
    const uint32_t ranks = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                         "S2:C1.1 S1:C1.2 V:U1.1", -1, 0);
    CHECK(mt_judge(ranks)->state == CP_OBL_NOT_CHECKED, "no rank, no order");
    CHECK(mt_note_has(ranks, "C1 has more than one rank."), "two ranks");
}

/* A capacitor on the row of the pin. What it has in common with the first one decides. */
typedef struct {
    const char *what;
    const char *library;
    const char *locked;
    const char *side; /* "F" or "B" */
    int angle;
    const char *nets[2];
    const char *size;
    bool exchange;
} Other;

static void other_capacitor(const char *name, int32_t gap, const Other *form)
{
    mt_add("(footprint \"%s\" (layer \"%s.Cu\") (uuid %s) (at %.6f 40 %d) %s\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n",
           form->library, form->side, name, (double)beside(gap).x / 1e6, form->angle, form->locked,
           name);
    for (int i = 0; i < 2; ++i) {
        /* A part that is turned by 180 degrees has its pads at the same places. */
        const bool left = (bool)((i == 0) != (form->angle == 180));
        mt_add("(pad \"%d\" smd rect (at %s 0 %d) (size %s) (layers \"%s.Cu\") (net \"%s\")"
               " (uuid %s_%d))\n", i + 1, left ? "-0.8" : "0.8", form->angle, form->size,
               form->side, form->nets[i], name, i + 1);
    }
    mt_add(")\n");
}

/* Two capacitors change their places only if nothing else changes. Both have the wrong order. */
static void test_equal_parts(void)
{
    static const Other first = {"", "T:P2", "", "F", 0, {"VDD", "GND"}, "0.8 0.9", true};
    static const Other others[] = {
        {"an equal part", "T:P2", "", "F", 0, {"VDD", "GND"}, "0.8 0.9", true},
        {"another footprint", "T:P3", "", "F", 0, {"VDD", "GND"}, "0.8 0.9", false},
        {"a locked part", "T:P2", "(locked yes)", "F", 0, {"VDD", "GND"}, "0.8 0.9", false},
        {"another side", "T:P2", "", "B", 0, {"VDD", "GND"}, "0.8 0.9", false},
        {"another angle", "T:P2", "", "F", 90, {"VDD", "GND"}, "0.8 0.9", false},
        {"the same places after a turn", "T:P2", "", "F", 180, {"VDD", "GND"}, "0.8 0.9", false},
        {"another net at each pad", "T:P2", "", "F", 0, {"GND", "VDD"}, "0.8 0.9", false},
        {"another size of the pads", "T:P2", "", "F", 0, {"VDD", "GND"}, "0.8 0.8", false}};
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        for (int turn = 0; turn < 2; ++turn) {
            mt_board();
            chip();
            other_capacitor("C1", 1 * MM, turn == 0 ? &first : &others[i]);
            other_capacitor("C2", 5 * MM, turn == 0 ? &others[i] : &first);
            CHECK(mt_open(), others[i].what);
            const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                                "S2:C1 S1:C2 V:U1.1", -1, 0);
            mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
            CHECK((mt_fix(item)[0] != '\0') == others[i].exchange, others[i].what);
        }
    }
}

/* C1 also has a line of copper to y = 37 mm. At the place of C2, a trace of another net can be
 * there. The search for equal parts does not see this, but the check of each correction does. */
static void test_drawing_of_part(void)
{
    static const int32_t traces[] = {38500 * UM, 36500 * UM};
    for (size_t i = 0U; i < 2U; ++i) {
        mt_board();
        chip();
        mt_add("(footprint \"T:P2\" (layer \"F.Cu\") (uuid C1) (at %.6f 40)\n"
               "(property \"Reference\" \"C1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(fp_line (start 0.8 0) (end 0.8 -3) (stroke (width 0.2) (type solid))"
               " (layer \"F.Cu\") (uuid C1_l))\n"
               "(pad \"1\" smd rect (at -0.8 0) (size 0.8 0.9) (layers \"F.Cu\") (net \"VDD\")"
               " (uuid C1_1))\n"
               "(pad \"2\" smd rect (at 0.8 0) (size 0.8 0.9) (layers \"F.Cu\") (net \"GND\")"
               " (uuid C1_2)))\n", (double)beside(1 * MM).x / 1e6);
        capacitor("C2", "100n", 6 * MM);
        mt_track("F.Cu", (CpBoardPoint){56 * MM, traces[i]}, (CpBoardPoint){60 * MM, traces[i]},
                 200 * UM, "SIG");
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                            "S2:C1.1 S1:C2.1 V:U1.1", -1, 0);
        mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
        CHECK((mt_fix(item)[0] != '\0') == (i == 1U), "the line and the trace");
    }
}

/* The last capacitor is turned, so it cannot change its place. The fix for the others is a part of
 * the way, and its value is the one that the board has then. */
static void test_part_of_order(void)
{
    mt_board();
    chip();
    capacitor("C1", "1u", 1 * MM);
    capacitor("C2", "100n", 5 * MM);
    mt_two_pads("C3", "10n", beside(9 * MM), 90, "VDD", "GND");
    CHECK(mt_open(), "three capacitors");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                        "S3:C1.1 S2:C2.1 S1:C3.1 V:U1.1", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_fix(item)[0] == '\0', "an exchange of C1 and C2 does not make the number smaller");
    mt_again();
    chip();
    capacitor("C1", "1u", 1 * MM);
    capacitor("C2", "100n", 5 * MM);
    capacitor("C3", "10u", 9 * MM);
    mt_two_pads("C4", "4u7", beside(13 * MM), 90, "VDD", "GND");
    CHECK(mt_open(), "four capacitors");
    const uint32_t four = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                        "S2:C1.1 S1:C2.1 S4:C3.1 S3:C4.1 V:U1.1", -1, 0);
    mt_expect(four, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_fix(four)[0] != '\0' && mt_predicted(four) == 1 * MM, "one of two is then correct");
    CHECK(mt_open_fixed(four), "open the board with the edits");
    mt_expect(four, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_fix(four)[0] == '\0', "no more fix");
}

/* The pin moves away from its nearest capacitor. The pin is not in the subjects. */
static void test_edit(void)
{
    mt_board();
    chip();
    capacitor("C1", "100n", 1 * MM);
    capacitor("C2", "1u", 5 * MM);
    CHECK(mt_open(), "the correct order");
    const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_ORDER,
                                        "S1:C1.1 S2:C2.1 V:U1.1", -1, 0);
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    mt_add("(footprint \"T:U\" (layer \"F.Cu\") (uuid U1) (at 60 40)\n"
           "(property \"Reference\" \"U1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\")\n"
           " (net \"VDD\") (pintype \"power_in\") (uuid U1_1)))\n");
    capacitor("C1", "100n", 1 * MM);
    capacitor("C2", "1u", 5 * MM);
    CHECK(mt_open(), "the pin is on the other side");
    /* C1.1 ends at 52.3 and the pin starts at 59.5. C2.1 ends at 56.3. */
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_note_has(item, "C2 is 3.2 mm from the pin, but C1 with a smaller rank is 7.2 mm "
                            "from it."), "the note");
}

void test_measure_value(void)
{
    test_ratio();
    test_ratio_of_three();
    test_not_compared();
    test_not_parallel();
    test_missing();
    test_order();
    test_same_distance();
    test_four();
    test_no_exchange();
    test_equal_parts();
    test_drawing_of_part();
    test_part_of_order();
    test_edit();
}
