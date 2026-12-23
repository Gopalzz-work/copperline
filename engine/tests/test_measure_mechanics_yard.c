#include "test_measure_mechanics.h"

/* Overlapping courtyards. As in KiCad, an overlap of less than 10 um does not count. */

static const TmBox square = {-1.0, -1.0, 1.0, 1.0};

/* A part with a courtyard of 2 mm x 2 mm on the front. */
static void square_part(const char *name, double x, double y, int angle)
{
    tm_part(name, x, y, angle, "");
    tm_rect("F.CrtYd", square);
    tm_pad(1, "F", 0.0, 0.0, "A");
    tm_end();
}

static uint32_t overlap_rule(const char *objects)
{
    return mt_obligation(CP_OBL_MECHANICS_COURTYARD_OVERLAPS, objects, -1, 0);
}

static void expect(uint32_t item, int64_t count, const char *label)
{
    CHECK(mt_open(), label);
    mt_expect(item, count > 0 ? CP_OBL_FAIL : CP_OBL_PASS, count * MM, 0);
}

static void test_two_parts(void)
{
    static const struct {
        double x;
        int64_t count;
    } cases[] = {{22.5, 0}, {22.0, 0}, {21.991, 0}, {21.99, 1}, {21.0, 1}, {20.0, 1}};
    CpBoardPoint to = {0, 0};
    mt_board();
    square_part("R1", 20.0, 20.0, 0);
    square_part("C3", 21.0, 20.5, 0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_note_has(item, "The courtyards of R1 and C3 overlap."), "the note");
    CHECK(mt_judge(item)->measured.examined == 2U, "two parts");
    /* The common area is from (20, 19.5) to (21, 21). */
    CHECK(mt_place_near(item, tm_at(20.5, 20.25), 800 * UM), "the place");
    CHECK(mt_fix_move(item, "C3", &to) && mt_predicted(item) == 0, "move one part");
    mt_again();
    square_part("R1", 20.0, 20.0, 0);
    square_part("C3", (double)to.x / (double)MM, (double)to.y / (double)MM, 0);
    expect(item, 0, "the corrected board");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_again();
        square_part("R1", 20.0, 20.0, 0);
        square_part("C3", cases[i].x, 20.0, 0);
        expect(item, cases[i].count, "two parts in a line");
    }
    /* Two squares at 45 degrees: the corners touch at 2 * sqrt(2) = 2.828 mm, but at an angle
     * the boxes overlap before. */
    mt_again();
    square_part("R1", 20.0, 20.0, 45);
    square_part("C3", 21.5, 21.5, 45);
    expect(item, 0, "the boxes overlap, the parts do not");
    mt_again();
    square_part("R1", 20.0, 20.0, 45);
    square_part("C3", 21.4, 21.4, 45);
    expect(item, 1, "the sides overlap by 0.02 mm");
}

/* Four parts: a chain with two pairs, and one alone. */
static void test_more_pairs(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    square_part("R1", 20.0, 20.0, 0);
    square_part("R2", 21.5, 20.0, 0);
    square_part("R3", 23.0, 20.0, 0);
    square_part("R4", 40.0, 20.0, 0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    const uint32_t first = overlap_rule("S:R1");
    const uint32_t alone = overlap_rule("S:R4");
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    mt_expect(first, CP_OBL_FAIL, 1 * MM, 0);
    mt_expect(alone, CP_OBL_PASS, 0, 0);
    /* R2 has both pairs, but the search takes the second part of the first pair. */
    CHECK(mt_fix_move(item, "R2", &to) && mt_predicted(item) == 0, "one move for two pairs");
    CHECK(mt_judge(item)->measured.place_count == 2U, "each pair has a place");
}

static void test_no_fix(void)
{
    CpBoardPoint to = {0, 0};
    mt_board();
    square_part("J1", 20.0, 20.0, 0);
    tm_part("R1", 21.0, 20.0, 0, "(locked yes)\n");
    tm_rect("F.CrtYd", square);
    tm_pad(1, "F", 0.0, 0.0, "A");
    tm_end();
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_fix(item)[0] == '\0', "a connector and a locked part stay");
    mt_again();
    square_part("J1", 20.0, 20.0, 0);
    square_part("R1", 21.0, 20.0, 0);
    CHECK(mt_open(), "open the board");
    CHECK(mt_fix_move(item, "R1", &to), "the resistor moves");
}

/* Sides of the board, and a part with a courtyard on both. */
static void both_sides(const char *name, double x)
{
    tm_part(name, x, 20.0, 0, "");
    tm_rect("F.CrtYd", square);
    tm_rect("B.CrtYd", square);
    tm_pad(1, "*", 0.0, 0.0, "A");
    tm_end();
}

static void test_sides(void)
{
    mt_board();
    square_part("R1", 20.0, 20.0, 0);
    tm_bottom_part("R2", 20.0, 20.0, 0, "");
    tm_rect("B.CrtYd", square);
    tm_pad(1, "B", 0.0, 0.0, "A");
    tm_end();
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    both_sides("J1", 20.0);
    both_sides("J2", 21.0);
    expect(item, 1, "a pair counts one time");
    CHECK(mt_judge(item)->measured.examined == 2U, "two parts");
    mt_again();
    both_sides("J1", 20.0);
    tm_bottom_part("R2", 21.0, 20.0, 0, "");
    tm_rect("B.CrtYd", square);
    tm_end();
    expect(item, 1, "a pair on the bottom");
    CHECK(mt_answer(item)->places[0].layer[0] == 'B', "the place is on the bottom");
}

/* A part in the opening of another one, such as a chip below a shield. */
static void ring(double x)
{
    const TmBox outer = {-8.0, -8.0, 8.0, 8.0};
    const TmBox inner = {-6.0, -6.0, 6.0, 6.0};
    tm_part("SH1", x, 40.0, 0, "");
    tm_rect("F.CrtYd", outer);
    tm_rect("F.CrtYd", inner);
    tm_end();
}

static void test_ring(void)
{
    mt_board();
    ring(40.0);
    square_part("U1", 40.0, 40.0, 0);
    square_part("U2", 44.95, 40.0, 0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    square_part("U1", 40.0, 40.0, 0);
    square_part("U2", 45.02, 40.0, 0);
    ring(40.0);
    expect(item, 1, "U2 is on the ring");
    CHECK(mt_note_has(item, "The courtyards of U2 and SH1 overlap."), "the names");
}

/* A courtyard of lines and an arc, in any order and direction. */
static void lines(double gap, bool closed)
{
    const TmBox top = {-1.0, -1.0, 1.0, -1.0};
    const TmBox left = {-1.0, 1.0 - gap, -1.0, -1.0};
    const TmBox bottom = {1.0, 1.0, -1.0, 1.0};
    tm_part("U1", 20.0, 20.0, 0, "");
    tm_line("F.CrtYd", bottom);
    tm_line("F.CrtYd", left);
    if (closed) {
        mt_add("(fp_arc (start 1 -1) (mid 2 0) (end 1 1) (stroke (width 0.05) (type solid))"
               " (layer \"F.CrtYd\") (uuid U1_arc))\n");
    }
    tm_line("F.CrtYd", top);
    tm_pad(1, "F", 0.0, 0.0, "A");
    tm_end();
}

static void test_lines(void)
{
    mt_board();
    lines(0.0, true);
    square_part("R1", 22.98, 20.0, 0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    /* The arc goes to x = 22, and R1 starts at 21.98. */
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    mt_again();
    lines(0.015, true);
    square_part("R1", 22.9, 21.8, 0);
    expect(item, 0, "beside the arc, and with a gap of 15 um");
    mt_again();
    lines(0.03, true);
    square_part("R1", 21.0, 20.0, 0);
    CHECK(mt_open(), "open the board with an open line");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "U1 has an open courtyard"), "the note");
    mt_again();
    lines(0.0, false);
    square_part("R1", 40.0, 20.0, 0);
    CHECK(mt_open(), "open the board without the arc");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
}

/* Round courtyards with a radius of 1 mm. */
static void round_part(const char *name, double x)
{
    tm_part(name, x, 20.0, 0, "");
    mt_add("(fp_circle (center 0 0) (end 1 0) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"F.CrtYd\") (uuid %s_yard))\n", name);
    tm_pad(1, "F", 0.0, 0.0, "A");
    tm_end();
}

static void test_round(void)
{
    static const double places[] = {21.992, 21.988};
    uint32_t item = 0U;
    mt_board();
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again();
        round_part("R1", 20.0);
        round_part("C3", places[i]);
        CHECK(mt_open(), "open the board");
        item = overlap_rule("");
        mt_expect(item, i == 0U ? CP_OBL_PASS : CP_OBL_FAIL, i == 0U ? 0 : 1 * MM, 0);
    }
}

/* Two squares of lines that have one corner in common. */
static void test_common_corner(void)
{
    static const TmBox sides[8] = {
        {0.0, 0.0, 2.0, 0.0},   {2.0, 0.0, 2.0, 2.0},   {2.0, 2.0, 0.0, 2.0},
        {0.0, 2.0, 0.0, 0.0},   {0.0, 0.0, 0.0, -2.0},  {0.0, -2.0, -2.0, -2.0},
        {-2.0, -2.0, -2.0, 0.0}, {-2.0, 0.0, 0.0, 0.0}
    };
    static const struct {
        CpBoardPoint at;
        int64_t count;
    } cases[] = {{{22500 * UM, 22500 * UM}, 1}, {{17500 * UM, 17500 * UM}, 1},
                 {{22 * MM, 18 * MM}, 0}, {{18 * MM, 22 * MM}, 0}};
    mt_board();
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_again();
        tm_part("U1", 20.0, 20.0, 0, "");
        for (size_t k = 0U; k < 8U; ++k) {
            tm_line("F.CrtYd", sides[k]);
        }
        tm_pad(1, "F", 1.0, 1.0, "A");
        tm_end();
        square_part("R1", (double)cases[i].at.x / (double)MM, (double)cases[i].at.y / (double)MM,
                    0);
        expect(item, cases[i].count, "a part beside two squares");
    }
}

/* The part with fewer pads moves, also if the other one is the first of the pair. */
static void test_smaller_part(void)
{
    static const char *const names[2][2] = {{"U1", "R1"}, {"R1", "U1"}};
    mt_board();
    for (size_t i = 0U; i < 2U; ++i) {
        CpBoardPoint to = {0, 0};
        mt_again();
        for (size_t k = 0U; k < 2U; ++k) {
            const bool large = (bool)(names[i][k][0] == 'U');
            tm_part(names[i][k], 20.0 + (double)k, 20.0, 0, "");
            tm_rect("F.CrtYd", square);
            tm_pad(1, "F", 0.0, -0.5, "A");
            if (large) {
                tm_pad(2, "F", 0.0, 0.5, "B");
            }
            tm_end();
        }
        CHECK(mt_open(), "open the board");
        const uint32_t item = overlap_rule("");
        mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
        CHECK(mt_fix_move(item, "R1", &to), "move the smaller part");
    }
}

/* Without a courtyard, the pads and all shapes count. */
static void body_part(double x, bool drawing)
{
    const TmBox body = {-1.0, -1.0, 1.0, 1.0};
    tm_part("U1", x, 20.0, 0, "");
    if (drawing) {
        tm_rect("F.Fab", body);
    }
    tm_pad(1, "F", -2.0, 0.0, "A");
    tm_pad(2, "*", 2.0, 0.0, "B");
    tm_end();
}

static void test_no_courtyard(void)
{
    static const struct {
        double x;
        int64_t count;
    } cases[] = {{16.4, 0}, {16.55, 1}, {20.0, 1}, {23.45, 1}, {23.6, 0}};
    const TmBox frame = {-20.0, -20.0, 80.0, 60.0};
    mt_board();
    body_part(20.0, true);
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    /* The pads go to x = 17.5 and 22.5. R1 goes 1 mm to each side. */
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_again();
        body_part(20.0, true);
        square_part("R1", cases[i].x, 20.0, 0);
        expect(item, cases[i].count, "a part beside the pads");
    }
    /* The line of the drawing goes to y = 21.05. An overlap of 8 um and of 12 um. */
    for (int i = 0; i < 2; ++i) {
        mt_again();
        body_part(20.0, true);
        square_part("R1", 20.0, i == 0 ? 22.042 : 22.038, 0);
        expect(item, i, "a part below the drawing");
    }
    /* Inside the drawing between the pads, on no line. */
    mt_again();
    body_part(20.0, true);
    tm_part("R1", 20.0, 20.0, 0, "");
    const TmBox tiny = {-0.2, -0.2, 0.2, 0.2};
    tm_rect("F.CrtYd", tiny);
    tm_end();
    expect(item, 1, "a part inside the drawing");
    /* The plated hole of pad 2 also needs its place on the bottom. */
    mt_again();
    body_part(20.0, true);
    tm_bottom_part("R1", 22.0, 20.0, 0, "");
    tm_rect("B.CrtYd", square);
    tm_end();
    expect(item, 1, "a part on the bottom at the hole");
    /* A frame around the board is no body. */
    mt_again();
    tm_part("G1", 20.0, 20.0, 0, "");
    tm_rect("F.Fab", frame);
    tm_end();
    square_part("R1", 40.0, 40.0, 0);
    expect(item, 0, "a frame around the board");
    mt_again();
    body_part(20.0, false);
    square_part("R1", 40.0, 40.0, 0);
    CHECK(mt_open(), "open the board with a part of pads");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_judge(item)->measured.skipped == 1U, "one part has no shapes");
}

/* A courtyard on the other side only: the part takes no space on its own side. */
static void test_other_side_only(void)
{
    mt_board();
    tm_part("J1", 20.0, 20.0, 0, "");
    tm_rect("B.CrtYd", square);
    tm_pad(1, "*", 0.0, 0.0, "A");
    tm_end();
    square_part("R1", 20.0, 20.0, 0);
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    mt_again();
    CHECK(mt_open(), "open an empty board");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
}

void test_measure_mechanics_yard(void)
{
    test_two_parts();
    test_more_pairs();
    test_no_fix();
    test_sides();
    test_ring();
    test_lines();
    test_round();
    test_common_corner();
    test_smaller_part();
    test_no_courtyard();
    test_other_side_only();
}
