#include "test_measure_mechanics.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* The position of a locked part, and the height of the parts in an area. */

static char part_name[32];
static int part_angle = 0;
static int drawings = 0;

CpBoardPoint tm_at(double x, double y)
{
    const CpBoardPoint result = {(int32_t)lround(x * (double)MM), (int32_t)lround(y * (double)MM)};
    return result;
}

static void start_part(const char *side, const char *name, CpBoardPoint at, int angle)
{
    (void)snprintf(part_name, sizeof part_name, "%s", name);
    part_angle = angle;
    drawings = 0;
    mt_add("(footprint \"T:M\" (layer \"%s.Cu\") (uuid %s) (at %.6f %.6f %d)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"%s.SilkS\"))\n", side, name,
           (double)at.x / (double)MM, (double)at.y / (double)MM, angle, name, side);
}

void tm_part(const char *name, double x, double y, int angle, const char *more)
{
    start_part("F", name, tm_at(x, y), angle);
    mt_add("%s", more);
}

void tm_bottom_part(const char *name, double x, double y, int angle, const char *more)
{
    start_part("B", name, tm_at(x, y), angle);
    mt_add("%s", more);
}

void tm_end(void)
{
    mt_add(")\n");
}

void tm_rect(const char *layer, TmBox box)
{
    drawings++;
    mt_add("(fp_rect (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0.1) (type solid)) (fill no)"
           " (layer \"%s\") (uuid %s_d%d))\n", box.x1, box.y1, box.x2, box.y2, layer, part_name,
           drawings);
}

void tm_line(const char *layer, TmBox line)
{
    drawings++;
    mt_add("(fp_line (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0.1) (type solid))"
           " (layer \"%s\") (uuid %s_d%d))\n", line.x1, line.y1, line.x2, line.y2, layer,
           part_name, drawings);
}

void tm_pad(int number, const char *layer, double x, double y, const char *net)
{
    const bool hole = (bool)(layer[0] == '*');
    mt_add("(pad \"%d\" %s rect (at %.6f %.6f %d) (size 1 1) %s (layers \"%s.Cu\" \"%s.Mask\")"
           " (net \"%s\") (uuid %s_%d))\n", number, hole ? "thru_hole" : "smd", x, y, part_angle,
           hole ? "(drill 0.6)" : "", layer, layer, net, part_name, number);
}

/* A part with a courtyard of 2 mm x 2 mm and pads. */
static void small_part(const char *name, double x, double y, const char *more)
{
    const TmBox yard = {-1.0, -1.0, 1.0, 1.0};
    tm_part(name, x, y, 0, more);
    tm_rect("F.CrtYd", yard);
    tm_pad(1, "F", -0.4, 0.0, "A");
    tm_pad(2, "F", 0.4, 0.0, "B");
    tm_end();
}

/* ---- The position of a locked part ------------------------------------------------- */

static uint32_t lock_rule(const char *object, CpBoardPoint wanted)
{
    const uint32_t item = mt_obligation(CP_OBL_MECHANICS_LOCK_OFFSET, object, -1, 10 * UM);
    mt_input(item, CP_OBL_INPUT_POSITION_X, wanted.x);
    mt_input(item, CP_OBL_INPUT_POSITION_Y, wanted.y);
    return item;
}

static void test_lock(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    small_part("J1", 30.0, 40.0, "(locked yes)\n");
    CHECK(mt_open(), "open the board");
    const uint32_t item = lock_rule("S:J1", tm_at(30.0, 40.0));
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(item, "J1 is 0 mm from its given position."), "the note");
    CHECK(!mt_note_has(item, "not locked"), "it is locked");
    /* The way is 3 mm to the right and 4 mm down, so it is 5 mm. The part is not locked now. */
    mt_again();
    small_part("J1", 33.0, 44.0, "");
    CHECK(mt_open(), "open the board");
    mt_expect(item, CP_OBL_FAIL, 5 * MM, 0);
    CHECK(mt_judge(item)->measured.error == 0, "the numbers are whole");
    CHECK(mt_place_near(item, tm_at(33.0, 44.0), 0), "the place of the part");
    CHECK(mt_note_has(item, "It is not locked in KiCad."), "the lock");
    CHECK(mt_fix_move(item, "J1", &to) && to.x == 30 * MM && to.y == 40 * MM
          && mt_predicted(item) == 0, "move it back");
    mt_again();
    small_part("J1", 30.0, 40.0, "");
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    /* An offset of 10.001 um is outside the limit, but the error is 1 nm: no decision. */
    mt_again();
    small_part("J1", 30.007071, 40.007072, "");
    CHECK(mt_open(), "open the board");
    mt_expect(item, CP_OBL_NOT_CHECKED, 10001, 0);
    CHECK(mt_judge(item)->measured.error == 1, "the root is rounded");
}

static void test_lock_no_fix(void)
{
    mt_board();
    small_part("J1", 33.0, 44.0, "(locked yes)\n");
    CHECK(mt_open(), "open the board");
    const uint32_t item = lock_rule("S:J1", tm_at(30.0, 40.0));
    mt_expect(item, CP_OBL_FAIL, 5 * MM, 0);
    CHECK(mt_fix(item)[0] == '\0', "a locked part does not move");
    mt_again();
    small_part("J1", 33.0, 44.0, "");
    small_part("R1", 31.0, 40.0, "");
    CHECK(mt_open(), "open the board");
    mt_expect(item, CP_OBL_FAIL, 5 * MM, 0);
    CHECK(mt_fix(item)[0] == '\0', "another part is there");
}

/* A hole is a pin or a via. */
static void test_lock_hole(void)
{
    mt_board();
    small_part("R1", 60.0, 40.0, "");
    tm_part("H1", 10.0, 10.0, 90, "");
    tm_pad(1, "*", 2.0, 0.0, "GND");
    tm_end();
    mt_via("V1", tm_at(20.0, 20.0), "GND");
    CHECK(mt_open(), "open the board");
    /* At 90 degrees, the pad is 2 mm above the position of the part. */
    const uint32_t pin = lock_rule("S:H1.1", tm_at(10.0, 8.0));
    const uint32_t via = lock_rule("S:@V1", tm_at(20.0, 21.0));
    const uint32_t two = lock_rule("S:@V1 S:H1", tm_at(20.0, 21.0));
    mt_expect(pin, CP_OBL_PASS, 0, 0);
    mt_expect(via, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_fix(via)[0] == '\0', "no fix for a via");
    mt_expect_reason(two, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(two, "one part, pin or via"), "one position for two objects");
    /* The part goes back with its pin: from (10, 10) to (14, 7), and the pin to (14, 5). */
    CpBoardPoint to = {0, 0};
    const uint32_t moved = lock_rule("S:H1.1", tm_at(14.0, 5.0));
    mt_expect(moved, CP_OBL_FAIL, 5 * MM, 0);
    CHECK(mt_fix_move(moved, "H1", &to) && to.x == 14 * MM && to.y == 7 * MM
          && mt_predicted(moved) == 0, "move the part of a pin");
    mt_again();
    mt_via("V1", tm_at(20.0, 21.0), "GND");
    CHECK(mt_open(), "open the board without the part");
    mt_expect(via, CP_OBL_PASS, 0, 0);
    mt_expect_reason(pin, CP_OBL_NOT_CHECKED, CP_OBL_REASON_OBJECT_MISSING);
}

/* KiCad permits places up to 2.1 m, but the geometry goes to 1 m. */
static void test_far_away(void)
{
    mt_board();
    small_part("J1", 2100.0, 2100.0, "(locked yes)\n");
    small_part("J2", 2100.0, 2100.5, "(property \"Height\" \"2 mm\" (at 0 0) (layer \"F.Fab\"))\n");
    CHECK(mt_open(), "a part far away");
    const uint32_t item = lock_rule("S:J1", tm_at(-1000.0, -1000.0));
    /* sqrt(3100^2 + 3100^2) mm. The root is not exact. */
    mt_expect(item, CP_OBL_FAIL, 4384062043, 0);
    CHECK(mt_judge(item)->measured.error == 1, "the root of a large number");
    CHECK(mt_fix(item)[0] == '\0', "the part is locked");
    /* 3100 mm to the side and 0 mm up: the root is a whole number, but no exact comparison. */
    mt_again();
    small_part("J1", 2100.0, 40.0, "");
    CHECK(mt_open(), "a part far to the right");
    mt_input(item, CP_OBL_INPUT_POSITION_Y, 40 * MM);
    mt_expect(item, CP_OBL_FAIL, 3100 * (int64_t)MM, 0);
    CHECK(mt_judge(item)->measured.error == 1, "outside the geometry");
}

/* ---- The height ---------------------------------------------------------------------- */

/* A rule area from x = 40 to 60 and y = 30 to 50. Its right side is an arc to x = 65. */
static void area(const char *layers)
{
    mt_add("(zone (net 0) (net_name \"\") (layers %s) (uuid area) (name \"Lid\") (hatch edge 0.5)\n"
           "(connect_pads (clearance 0)) (min_thickness 0.25)\n"
           "(keepout (tracks allowed) (vias allowed) (pads allowed) (copperpour allowed)\n"
           " (footprints allowed))\n(fill (thermal_gap 0.5) (thermal_bridge_width 0.5))\n"
           "(polygon (pts (xy 40 30) (xy 60 30) (arc (start 60 35) (mid 65 40) (end 60 45))\n"
           " (xy 60 50) (xy 40 50))))\n", layers);
}

/* A part with a field for its height. */
static void high_part(const char *name, double x, double y, const char *height)
{
    char field[128];
    (void)snprintf(field, sizeof field, "(property \"Height\" \"%s\" (at 0 0) (layer \"F.Fab\"))\n",
                   height);
    small_part(name, x, y, field);
}

static uint32_t height_rule(void)
{
    return mt_obligation(CP_OBL_MECHANICS_HEIGHT, "S:#area", -1, 3 * MM);
}

static void test_height(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    area("\"F.Cu\"");
    high_part("U1", 45.0, 40.0, "1.2 mm");
    high_part("L1", 50.0, 40.0, "4.5");
    high_part("C1", 55.0, 40.0, "2.55mm");
    high_part("C2", 20.0, 40.0, "12 mm");
    CHECK(mt_open(), "open the board");
    const uint32_t item = height_rule();
    mt_expect(item, CP_OBL_FAIL, 4500 * UM, 0);
    CHECK(mt_judge(item)->measured.examined == 4U, "the area and three parts");
    CHECK(mt_place_near(item, tm_at(50.0, 40.0), 0), "the place of L1");
    CHECK(mt_note_has(item, "L1 is the highest part with 4.5 mm."), "the note");
    CHECK(mt_fix_move(item, "L1", &to) && mt_predicted(item) == 2550 * UM, "move L1 out");
    mt_again();
    area("\"F.Cu\"");
    high_part("U1", 45.0, 40.0, "1.2 mm");
    high_part("L1", (double)to.x / (double)MM, (double)to.y / (double)MM, "4.5");
    high_part("C1", 55.0, 40.0, "2.55mm");
    high_part("C2", 20.0, 40.0, "12 mm");
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 2550 * UM, 0);
    mt_again();
    area("\"F.Cu\"");
    CHECK(mt_open(), "open the empty board");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

/* The fix moves one part. If the next one is also too high, the fix is a part of the way. A part
 * with only pads has no outline to compare with the area, so it does not move. */
static void test_height_steps(void)
{
    mt_board();
    area("\"F.Cu\"");
    high_part("U1", 45.0, 40.0, "4 mm");
    high_part("L1", 50.0, 40.0, "4.5 mm");
    CHECK(mt_open(), "open the board with two high parts");
    const uint32_t item = height_rule();
    mt_expect(item, CP_OBL_FAIL, 4500 * UM, 0);
    CHECK(mt_fix(item)[0] != '\0' && mt_predicted(item) == 4 * MM, "the first step");
    CHECK(mt_open_fixed(item), "open the board after it");
    mt_expect(item, CP_OBL_FAIL, 4 * MM, 0);
    CHECK(mt_fix(item)[0] != '\0' && mt_predicted(item) == 0, "the second step");
    CHECK(mt_open_fixed(item), "open the board after both");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    area("\"F.Cu\"");
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid U2) (at 50 40)\n"
           "(property \"Reference\" \"U2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(property \"Height\" \"6 mm\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"SIG\")"
           " (uuid U2_1)))\n");
    CHECK(mt_open(), "open the board with a part that has only pads");
    mt_expect(item, CP_OBL_FAIL, 6 * MM, 0);
    CHECK(mt_fix(item)[0] == '\0', "no place is known for it");
}

/* One part at a time beside the edge of the area. Its courtyard goes 1 mm to each side. */
static void test_height_edge(void)
{
    static const struct {
        double x;
        double y;
        const char *layers;
        bool inside;
    } cases[] = {
        {61.02, 32.0, "\"F.Cu\"", false}, {60.98, 32.0, "\"F.Cu\"", true},
        {65.8, 40.0, "\"F.Cu\"", true},   {66.1, 40.0, "\"F.Cu\"", false},
        {50.0, 40.0, "\"B.Cu\"", false},  {50.0, 40.0, "\"F.Cu\" \"B.Cu\"", true},
        {50.0, 40.0, "\"F&B.Cu\"", true}
    };
    mt_board();
    area("\"F.Cu\"");
    CHECK(mt_open(), "open the board");
    const uint32_t item = height_rule();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_again();
        area(cases[i].layers);
        high_part("L1", cases[i].x, cases[i].y, "4.5 mm");
        CHECK(mt_open(), "open the board with one part");
        mt_expect(item, cases[i].inside ? CP_OBL_FAIL : CP_OBL_PASS,
                  cases[i].inside ? 4500 * UM : 0, 0);
    }
}

/* The texts of the distributors. */
static void test_height_texts(void)
{
    static const struct {
        const char *text;
        int64_t height; /* Less than 0 if it is not known. */
    } cases[] = {
        {"1.2", 1200 * UM},          {"1.2 mm", 1200 * UM},     {"1.25mm (max)", 1250 * UM},
        {"0.8 max", 800 * UM},       {"100 mil", 2540 * UM},    {"0.1 inch", 2540 * UM},
        {"0.039 in (1.00mm)", 1 * MM}, {"900um", 900 * UM},     {"0.5mm - 1.5mm", 1500 * UM},
        /* Millimetres of the number, in both orders. */
        {"0.5 mm/1.5 mm", -1},       {"1.0mm,1.5mm", -1},       {"1.0 mm (max 1.5)", -1},
        {"1.0 mm / 60 mil", -1},     {"1.0 mm 1,5 mm", -1},     {"1.0 mm (60 mil)", 1524 * UM},
        {"60 mil (1.0 mm)", 1524 * UM}, {"max 1.5 mm", 1500 * UM}, {"0.5 - 1.5 mm", 1500 * UM},
        {"1.5 mm - 0.5 mm", 1500 * UM}, {"0.5 mm - 1.5", -1},   {"1.5 mm typ", -1},
        {"1.5 mm max.", 1500 * UM},  {"1.0 mm (1.5", -1},       {"1.0 mm - 1.5 mm - 2 mm", -1},
        {"maximum 1.5 mm", 1500 * UM}, {"max1.5 mm", -1},      {"0.5 -1.5 mm", -1},
        {"1. mm", -1},              {"1.2 mm~", -1},          {"1.2 mm typ. 1 mm", -1},
        {"0", 0},                    {"~", -1},                 {"", -1},
        {"1,2 mm", -1},              {"1.2.3", -1},             {"12 apples", -1},
        {"-1 mm", -1},               {"2000 mm", -1},           {"99999999999999999999 mm", -1}
    };
    mt_board();
    area("\"F.Cu\"");
    CHECK(mt_open(), "open the board");
    const uint32_t item = height_rule();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_again();
        area("\"F.Cu\"");
        high_part("L1", 50.0, 40.0, cases[i].text);
        CHECK(mt_open(), "open the board with a text");
        const bool known = (bool)(cases[i].height >= 0);
        mt_expect(item, known ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, known ? cases[i].height : 0, 0);
        CHECK(known || mt_note_has(item, "The height is not known for L1."), cases[i].text);
    }
}

/* Two fields, a name of another library, and parts without a height. */
static void test_height_unknown(void)
{
    mt_board();
    area("\"F.Cu\"");
    small_part("U1", 45.0, 40.0,
               "(property \"MAXIMUM_PACKAGE_HEIGHT\" \"2.5mm\" (at 0 0) (layer \"F.Fab\"))\n"
               "(property \"Height\" \"2.3mm\" (at 0 0) (layer \"F.Fab\"))\n"
               "(property \"Width\" \"9.9mm\" (at 0 0) (layer \"F.Fab\"))\n");
    CHECK(mt_open(), "open the board");
    const uint32_t item = height_rule();
    mt_expect(item, CP_OBL_PASS, 2500 * UM, 0);
    /* The larger field is the second one. A field with a name that does not fit can be a height too. */
    for (int i = 0; i < 2; ++i) {
        char fields[400];
        (void)snprintf(fields, sizeof fields,
                       "(property \"Height\" \"2.3mm\" (at 0 0) (layer \"F.Fab\"))\n"
                       "(property \"%*s HEIGHT\" \"2.5mm\" (at 0 0) (layer \"F.Fab\"))\n", i == 0 ? 4 : 120,
                       "MAX");
        mt_again();
        area("\"F.Cu\"");
        small_part("U1", 45.0, 40.0, fields);
        CHECK(mt_open(), "open the board");
        mt_expect(item, i == 0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED, i == 0 ? 2500 * UM : 0, 0);
    }
    /* Two parts without a height, and one outside the area. */
    mt_again();
    area("\"F.Cu\"");
    high_part("U1", 45.0, 40.0, "2.5 mm");
    small_part("L1", 50.0, 40.0, "");
    small_part("L2", 55.0, 40.0, "");
    small_part("L3", 20.0, 40.0, "");
    CHECK(mt_open(), "open the board");
    mt_expect(item, CP_OBL_NOT_CHECKED, 2500 * UM, 0);
    CHECK(mt_judge(item)->measured.skipped == 2U, "two parts");
    CHECK(mt_note_has(item, "The height is not known for L1 and 1 other part."), "the note");
    /* A known part that is too high fails also then. */
    mt_again();
    area("\"F.Cu\"");
    high_part("U1", 45.0, 40.0, "3.5 mm");
    small_part("L1", 50.0, 40.0, "");
    CHECK(mt_open(), "open the board");
    mt_expect(item, CP_OBL_FAIL, 3500 * UM, 0);
}

/* The outline of a part without a courtyard, and of a part on the other side. */
static void test_height_outlines(void)
{
    const TmBox body = {-1.0, -1.0, 1.0, 1.0};
    const char *const height = "(property \"Height\" \"5 mm\" (at 0 0) (layer \"F.Fab\"))\n";
    mt_board();
    area("\"F.Cu\"");
    tm_part("U1", 61.02, 32.0, 0, height);
    tm_rect("F.Fab", body);
    tm_end();
    CHECK(mt_open(), "open the board");
    const uint32_t item = height_rule();
    /* The line has a width of 0.1 mm, so it is 0.03 mm in the area. */
    mt_expect(item, CP_OBL_FAIL, 5 * MM, 0);
    /* A part with only pads: from x = 59.9. */
    mt_again();
    area("\"F.Cu\"");
    tm_part("U1", 60.4, 32.0, 0, height);
    tm_pad(1, "F", 0.0, 0.0, "A");
    tm_end();
    CHECK(mt_open(), "open the board with a part of pads");
    mt_expect(item, CP_OBL_FAIL, 5 * MM, 0);
    /* The pins of a part on the bottom come out in the area. Nothing says how far. */
    mt_again();
    area("\"F.Cu\"");
    tm_bottom_part("U1", 50.0, 40.0, 0, height);
    tm_pad(1, "*", 0.0, 0.0, "A");
    tm_end();
    CHECK(mt_open(), "open the board with a part on the bottom");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    /* A part with an open courtyard: in the area, and far away from it. */
    for (int i = 0; i < 2; ++i) {
        const TmBox side = {-1.0, -1.0, 1.0, -1.0};
        mt_again();
        area("\"F.Cu\"");
        tm_part("U1", i == 0 ? 50.0 : 20.0, 40.0, 0, height);
        tm_line("F.CrtYd", side);
        tm_pad(1, "F", 0.0, 0.0, "A");
        tm_end();
        CHECK(mt_open(), "open the board with an open courtyard");
        CHECK(mt_judge(item)->state == (i == 0 ? CP_OBL_NOT_CHECKED : CP_OBL_PASS),
              "only a part that can be in the area");
    }
    /* A part without any drawing has no place. */
    mt_again();
    area("\"F.Cu\"");
    tm_part("G1", 10.0, 10.0, 0, height);
    tm_end();
    CHECK(mt_open(), "open the board with an empty part");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
}

static void test_height_not_an_area(void)
{
    const CpBoardBox box = {{40 * MM, 30 * MM}, {60 * MM, 50 * MM}};
    mt_board();
    area("\"In1.Cu\"");
    mt_plane("GND", "F.Cu", box, NULL, 0U);
    high_part("L1", 50.0, 40.0, "4.5 mm");
    CHECK(mt_open(), "open the board");
    const uint32_t inner = height_rule();
    const uint32_t part = mt_obligation(CP_OBL_MECHANICS_HEIGHT, "S:L1", -1, 3 * MM);
    mt_expect_reason(inner, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    mt_expect_reason(part, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
    CHECK(mt_note_has(inner, "needs a rule area"), "the note");
}

/* An area for the back side, with a part there. The part of the front side is no part of it. */
static void back_area(CpBoardPoint at)
{
    const TmBox yard = {-1.0, -1.0, 1.0, 1.0};
    mt_again();
    area("\"B.Cu\"");
    high_part("U1", 50.0, 41.0, "9 mm");
    tm_bottom_part("L1", (double)at.x / (double)MM, (double)at.y / (double)MM, 0,
                   "(property \"Height\" \"4.5 mm\" (at 0 0) (layer \"B.Fab\"))\n");
    tm_rect("B.CrtYd", yard);
    tm_pad(1, "B", 0.0, 0.0, "A");
    tm_end();
}

static void test_height_back(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    back_area(tm_at(50.0, 40.0));
    CHECK(mt_open(), "a part on the back side");
    const uint32_t item = height_rule();
    mt_expect(item, CP_OBL_FAIL, 4500 * UM, 0);
    CHECK(mt_fix_move(item, "L1", &to) && mt_predicted(item) == 0, "move L1 out");
    back_area(to);
    CHECK(mt_open(), "open the corrected board");
    mt_expect(item, CP_OBL_PASS, 0, 0);
}

void test_measure_mechanics(void)
{
    test_lock();
    test_lock_no_fix();
    test_lock_hole();
    test_far_away();
    test_height();
    test_height_steps();
    test_height_edge();
    test_height_texts();
    test_height_unknown();
    test_height_outlines();
    test_height_not_an_area();
    test_height_back();
    test_measure_mechanics_yard();
    test_measure_mechanics_marks();
    test_measure_mechanics_access();
}
