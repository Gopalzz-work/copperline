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
    } cases[] = {{22.5, 0}, {22.0, 0}, {21.991, 0}, {21.9905, 0}, {21.99, 1}, {21.0, 1},
                 {20.0, 1}};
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

/* A line of a courtyard. An arc has the point through as its middle. */
typedef struct {
    TmBox line;
    TmBox through;
    bool arc;
} Side;

static void side(const Side *one, bool turned)
{
    const TmBox back = {one->line.x2, one->line.y2, one->line.x1, one->line.y1};
    const TmBox line = turned ? back : one->line;
    if (!one->arc) {
        tm_line("F.CrtYd", line);
        return;
    }
    mt_add("(fp_arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) (stroke (width 0.05)"
           " (type solid)) (layer \"F.CrtYd\") (uuid U1_arc))\n", line.x1, line.y1,
           one->through.x1, one->through.y1, line.x2, line.y2);
}

/* A part from some sides, and a second part with this courtyard. order has the numbers of the sides
 * in the order of the file, and a bit in turned changes the direction of a side. */
static void side_parts(const Side *sides, const char *order, unsigned turned, TmBox second)
{
    mt_again();
    tm_part("U1", 20.0, 20.0, 0, "");
    for (size_t i = 0U; order[i] != '\0'; ++i) {
        const unsigned number = (unsigned)(order[i] - '0');
        side(&sides[number], (bool)((turned >> number & 1U) != 0U));
    }
    tm_pad(1, "F", 0.0, 0.0, "A");
    tm_end();
    tm_part("U2", 20.0, 20.0, 0, "");
    tm_rect("F.CrtYd", second);
    tm_pad(1, "F", 5.0, 5.0, "A");
    tm_end();
}

/* Short gaps between the lines of a courtyard. The order and the direction of the lines decide
 * which end stays. Each count is that of KiCad 10.0.9. */
static void test_gaps(void)
{
    static const char *const orders[4] = {"0123", "1230", "2301", "3012"};
    static const unsigned turned[4] = {0U, 15U, 5U, 2U};
    /* The right side is at 9.982 mm, and the other ones end at 10 mm. */
    static const Side square_sides[4] = {
        {{0.0, 0.0, 10.0, 0.0}, {0.0, 0.0, 0.0, 0.0}, false},
        {{9.982, 0.0, 9.982, 10.0}, {0.0, 0.0, 0.0, 0.0}, false},
        {{9.982, 10.0, 0.0, 10.0}, {0.0, 0.0, 0.0, 0.0}, false},
        {{0.0, 10.0, 0.0, 0.0}, {0.0, 0.0, 0.0, 0.0}, false}};
    static const int64_t counts[4][4] = {{1, 1, 1, 1}, {0, 0, 0, 0}, {1, 0, 0, 1}, {1, 0, 1, 1}};
    const TmBox beside = {9.988, 0.2, 15.0, 0.8};
    const TmBox farther = {9.99, 0.2, 15.0, 0.8};
    mt_board();
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    for (size_t i = 0U; i < 16U; ++i) {
        side_parts(square_sides, orders[i / 4U], turned[i % 4U], beside);
        expect(item, counts[i / 4U][i % 4U], "a gap in a square");
        side_parts(square_sides, orders[i / 4U], turned[i % 4U], farther);
        expect(item, 0, "farther from a gap");
    }
}

/* The same with arcs. An arc starts at the end of the line before it, on a new circle. */
static void test_arc_gaps(void)
{
    static const Side sides[4] = {
        {{-1.0, -1.0, 1.0, -1.0}, {0.0, 0.0, 0.0, 0.0}, false},
        {{0.984, -1.0, 0.984, 1.0}, {1.4, 0.0, 0.0, 0.0}, true},
        {{1.0, 1.0, -1.0, 1.0}, {0.0, 0.0, 0.0, 0.0}, false},
        {{-0.982, 1.0, -0.982, -1.0}, {0.0, 0.0, 0.0, 0.0}, false}};
    static const Side half[2] = {{{0.012, 1.0, -0.006, -1.0}, {0.0, 0.0, 0.0, 0.0}, false},
                                 {{0.0, -1.0, 0.0, 1.0}, {1.0, 0.0, 0.0, 0.0}, true}};
    static const struct {
        const char *order;
        int64_t right;
        int64_t left[2];
    } cases[4] = {{"0123", 1, {1, 1}}, {"1230", 0, {0, 1}}, {"2301", 1, {0, 1}},
                  {"3012", 1, {0, 0}}};
    const TmBox right = {1.066, -0.96, 3.0, -0.9};
    const TmBox left[2] = {{-3.0, -0.96, -0.985, -0.9}, {-3.0, 0.9, -0.985, 0.96}};
    const TmBox ends[2] = {{-1.0, -0.98, 0.008, -0.9}, {-1.0, 0.9, 0.012, 0.98}};
    mt_board();
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    for (size_t i = 0U; i < 8U; ++i) {
        const unsigned turned = i % 2U != 0U ? 2U : 0U;
        side_parts(sides, cases[i / 2U].order, turned, right);
        expect(item, cases[i / 2U].right, "beside the start of an arc");
        for (size_t k = 0U; k < 2U; ++k) {
            side_parts(sides, cases[i / 2U].order, turned, left[k]);
            expect(item, cases[i / 2U].left[k], "a gap on the other side of the arc");
        }
    }
    /* A line and an arc: the first of the two gives both ends. */
    for (size_t i = 0U; i < 16U; ++i) {
        side_parts(half, i < 8U ? "01" : "10", (unsigned)(i / 2U % 4U), ends[i % 2U]);
        expect(item, (i < 8U) == (i % 2U == 0U) ? 1 : 0, "a half circle");
    }
}

/* A line and an arc with a gap at both ends: the larger gap gives the start of the outline, and so
 * the circle of the arc. Each count is that of KiCad 10.0.9. */
static void test_two_gaps(void)
{
    static const struct {
        Side sides[2];
        TmBox second;
        int64_t count;
    } cases[] = {
        {{{{2.394221, -0.174102, -2.500052, -0.651057}, {0.0, 0.0, 0.0, 0.0}, false},
          {{2.404704, -0.177209, -2.489405, -0.664330}, {0.144166, -2.294703, 0.0, 0.0}, true}},
         {2.334636, -0.454249, 2.384636, -0.404249}, 0},
        {{{{1.452725, 2.133402, 0.455645, -2.149861}, {0.0, 0.0, 0.0, 0.0}, false},
          {{0.444326, -2.150110, 1.452871, 2.132489}, {-1.240034, 0.506609, 0.0, 0.0}, true}},
         {0.376514, -2.182505, 0.426514, -2.132505}, 1}};
    mt_board();
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        side_parts(cases[i].sides, "01", 0U, cases[i].second);
        expect(item, cases[i].count, "two gaps at an arc");
    }
}

/* A part with a round courtyard. */
static void round_part(const char *name, CpBoardPoint at, int32_t radius)
{
    tm_part(name, (double)at.x / 1e6, (double)at.y / 1e6, 0, "");
    mt_add("(fp_circle (center 0 0) (end %.6f 0) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"F.CrtYd\") (uuid %s_yard))\n", (double)radius / 1e6, name);
    tm_pad(1, "F", 0.0, 0.0, "A");
    tm_end();
}

/* Two circles overlap by 7 um to 10.9 um. KiCad has a polygon for each of them, so the direction
 * and the sizes decide. Each count is that of KiCad 10.0.9 for these two parts. */
static void test_round(void)
{
    static const struct {
        int32_t radius;
        int32_t other;
        CpBoardPoint apart;
        int64_t count;
    } cases[] = {
        {1000000, 1000000, {1993000, 0}, 0},        {1000000, 1000000, {1992000, 0}, 1},
        {1000000, 1000000, {0, -1993000}, 0},       {1000000, 1000000, {0, -1992000}, 1},
        {1586009, 813201, {2030792, -1261796}, 1},  {1540915, 763675, {-1263223, -1917453}, 1},
        {2239120, 945309, {2853617, -1392295}, 1},  {1506850, 1915696, {746351, -3331064}, 1},
        {2229866, 2155690, {3991873, 1794940}, 0},  {2448133, 1595430, {2887829, 2817819}, 0},
        {2288562, 800595, {-2684231, -1508970}, 0}, {905595, 1042497, {-1932790, -130816}, 1}
    };
    mt_board();
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpBoardPoint first = {20 * MM, 20 * MM};
        mt_again();
        round_part("R1", first, cases[i].radius);
        round_part("C3", (CpBoardPoint){first.x + cases[i].apart.x, first.y + cases[i].apart.y},
                   cases[i].other);
        CHECK(mt_open(), "open two round parts");
        mt_expect(item, cases[i].count == 0 ? CP_OBL_PASS : CP_OBL_FAIL, cases[i].count * MM, 0);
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

/* Each drawing of the part counts, on each layer of its side. */
static void test_more_drawings(void)
{
    static const TmBox drawings[3] = {{-1.0, -1.0, 1.0, 1.0}, {5.0, -1.0, 7.0, 1.0},
                                      {11.0, -1.0, 13.0, 1.0}};
    mt_board();
    CHECK(mt_open(), "open the board");
    const uint32_t item = overlap_rule("");
    for (int i = 0; i < 4; ++i) {
        mt_again();
        tm_part("U1", 20.0, 20.0, 0, "");
        tm_rect("F.Fab", drawings[0]);
        tm_rect("F.SilkS", drawings[1]);
        tm_rect("F.Fab", drawings[2]);
        tm_end();
        square_part("R1", i < 3 ? 20.0 + 6.0 * i : 29.0, 20.0, 0);
        expect(item, i < 3 ? 1 : 0, "a part on one of three drawings");
    }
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
    test_gaps();
    test_arc_gaps();
    test_two_gaps();
    test_round();
    test_common_corner();
    test_smaller_part();
    test_no_courtyard();
    test_more_drawings();
    test_other_side_only();
}
