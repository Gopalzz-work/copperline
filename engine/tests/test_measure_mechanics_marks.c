#include "test_measure_mechanics.h"

/* Marks for the polarity of the parts. D1 is at (50, 40) with two pads of 1 mm x 1 mm. */

static const TmBox outline = {-2.5, -1.0, 2.5, 1.0};
static const TmBox band = {-1.0, -1.0, -1.0, 1.0};

static void two_pads(void)
{
    tm_pad(1, "F", -1.8, 0.0, "A");
    tm_pad(2, "F", 1.8, 0.0, "B");
}

/* A diode with its outline, and with a band at the cathode. */
static void diode(int angle, bool marked)
{
    tm_part("D1", 50.0, 40.0, angle, "");
    tm_rect("F.SilkS", outline);
    if (marked) {
        tm_line("F.SilkS", band);
    }
    two_pads();
    tm_end();
}

static void expect(uint32_t item, int64_t count, const char *label)
{
    CHECK(mt_open(), label);
    mt_expect(item, count > 0 ? CP_OBL_FAIL : CP_OBL_PASS, count * MM, 0);
}

static void test_diode(void)
{
    static const int angles[] = {0, 30, 90};
    mt_board();
    diode(0, false);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:D1", -1, 0);
    const uint32_t pins = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:D1.1 S:D1.2", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    mt_expect(pins, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_judge(pins)->measured.examined == 1U, "one part");
    CHECK(mt_place_near(item, tm_at(50.0, 40.0), 0), "the place");
    CHECK(mt_note_has(item, "D1 has no mark for its polarity."), "the note");
    for (size_t i = 0U; i < sizeof angles / sizeof angles[0]; ++i) {
        mt_again();
        diode(angles[i], true);
        expect(item, 0, "a band");
        mt_again();
        diode(angles[i], false);
        expect(item, 1, "no band");
    }
    /* An open outline shows the direction too. A drawing on another layer does not. */
    mt_again();
    tm_part("D1", 50.0, 40.0, 0, "");
    const TmBox side = {-2.5, -1.0, 2.5, -1.0};
    const TmBox other = {-2.5, 1.0, 2.5, 1.0};
    const TmBox end = {-2.5, -1.0, -2.5, 1.0};
    tm_line("F.SilkS", side);
    tm_line("F.SilkS", other);
    tm_line("F.SilkS", end);
    two_pads();
    tm_end();
    expect(item, 0, "an open outline");
    mt_again();
    tm_part("D1", 50.0, 40.0, 0, "");
    tm_rect("F.SilkS", outline);
    tm_line("F.Fab", band);
    tm_line("B.SilkS", band);
    two_pads();
    tm_end();
    expect(item, 1, "a band on other layers");
}

/* A band at the outline of the same width is not visible from a small distance. */
static void test_tolerance(void)
{
    const TmBox near = {-2.36, -1.0, -2.36, 1.0};
    const TmBox far = {-2.34, -1.0, -2.34, 1.0};
    mt_board();
    tm_part("D1", 50.0, 40.0, 0, "");
    tm_rect("F.SilkS", outline);
    tm_line("F.SilkS", near);
    two_pads();
    tm_end();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:D1", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    mt_again();
    tm_part("D1", 50.0, 40.0, 0, "");
    tm_rect("F.SilkS", outline);
    tm_line("F.SilkS", far);
    two_pads();
    tm_end();
    expect(item, 0, "0.16 mm from the outline");
}

static void test_texts(void)
{
    static const struct {
        const char *text;
        const char *layer;
        const char *hide;
        int64_t count;
    } cases[] = {
        {"+", "F.SilkS", "", 0},  {"K", "F.SilkS", "", 0},       {"D1", "F.SilkS", "", 1},
        {"+", "B.SilkS", "", 1},  {"+", "F.Fab", "", 1},         {"+", "F.Cu", "", 0},
        {"+", "F.SilkS", "(hide yes) ", 1}
    };
    mt_board();
    diode(0, false);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:D1", -1, 0);
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_again();
        tm_part("D1", 50.0, 40.0, 0, "(property \"Value\" \"+\" (at 0 0) (layer \"F.SilkS\"))\n");
        tm_rect("F.SilkS", outline);
        mt_add("(fp_text user \"%s\" (at -3 0) (layer \"%s\") %s(uuid mark) (effects (font"
               " (size 1 1) (thickness 0.15))))\n", cases[i].text, cases[i].layer, cases[i].hide);
        two_pads();
        tm_end();
        expect(item, cases[i].count, "a text of the part");
    }
}

/* The pads of a transistor fit in one direction only. Four equal pads fit in two or four. */
static void test_pads(void)
{
    const TmBox body = {-1.5, -1.5, 1.5, 1.5};
    const TmBox corner = {-1.2, -1.2, -0.7, -1.2};
    mt_board();
    tm_part("Q1", 50.0, 40.0, 0, "");
    tm_pad(1, "F", -1.0, 1.0, "A");
    tm_pad(2, "F", 1.0, 1.0, "B");
    tm_pad(3, "F", 0.0, -1.0, "C");
    tm_end();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:Q1", -1, 0);
    mt_expect(item, CP_OBL_PASS, 0, 0);
    for (int i = 0; i < 3; ++i) {
        mt_again();
        tm_part("Q1", 50.0, 40.0, 0, "");
        tm_rect("F.SilkS", body);
        tm_pad(1, "F", -2.0, -2.0, "A");
        tm_pad(2, "F", 2.0, -2.0, "B");
        tm_pad(3, "F", 2.0, 2.0, "C");
        tm_pad(4, "F", -2.0, 2.0, "D");
        if (i == 1) {
            tm_line("F.SilkS", corner);
        }
        if (i == 2) {
            /* Different after a quarter of a turn, but not after half a turn. */
            const TmBox across = {-0.5, 0.0, 0.5, 0.0};
            tm_line("F.SilkS", across);
        }
        tm_end();
        expect(item, i == 1 ? 0 : 1, "four pads");
    }
}

/* A large pad and a small one, such as those of a power diode, fit in one direction only. */
static void test_pad_sizes(void)
{
    static const double sizes[] = {3.0, 1.2};
    uint32_t item = 0U;
    mt_board();
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again();
        tm_part("D1", 50.0, 40.0, 0, "");
        tm_rect("F.SilkS", outline);
        mt_add("(pad \"1\" smd rect (at -2 0) (size %.1f %.1f) (layers \"F.Cu\") (net \"A\")"
               " (uuid d1))\n(pad \"2\" smd rect (at 2 0) (size 1 1) (layers \"F.Cu\")"
               " (net \"B\") (uuid d2))\n", sizes[i], sizes[i]);
        tm_end();
        CHECK(mt_open(), "open the board with two pads");
        item = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:D1", -1, 0);
        mt_expect(item, i == 0U ? CP_OBL_PASS : CP_OBL_FAIL, i == 0U ? 0 : 1 * MM, 0);
    }
}

/* Pin 1 of a part with holes is often a square pad between round ones. */
static void test_square_pad(void)
{
    static const char *const kinds[][2] = {
        {"rect", "circle"}, {"circle", "circle"}, {"rect", "rect"}, {"oval", "circle"},
        {"oval", "roundrect"}
    };
    static const int64_t counts[] = {0, 1, 1, 1, 0};
    uint32_t item = 0U;
    mt_board();
    for (size_t i = 0U; i < sizeof counts / sizeof counts[0]; ++i) {
        mt_again();
        tm_part("D1", 50.0, 40.0, 0, "");
        tm_rect("F.SilkS", outline);
        for (size_t k = 0U; k < 2U; ++k) {
            mt_add("(pad \"%d\" thru_hole %s (at %d 0) (size 1.8 1.8) %s (drill 0.9)"
                   " (layers \"*.Cu\" \"*.Mask\") (net \"N%d\") (uuid h%d))\n", (int)k + 1,
                   kinds[i][k], k == 0U ? -2 : 2,
                   kinds[i][k][0] == 'r' && kinds[i][k][1] == 'o' ? "(roundrect_rratio 0.2)" : "",
                   (int)k, (int)k);
        }
        tm_end();
        CHECK(mt_open(), "open the board with holes");
        if (i == 0U) {
            item = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:D1", -1, 0);
        }
        mt_expect(item, counts[i] > 0 ? CP_OBL_FAIL : CP_OBL_PASS, counts[i] * MM, 0);
    }
}

/* A drawing of the board near the part is possibly the mark: nobody can know it. */
static void test_board_drawings(void)
{
    static const char *const near[] = {
        "(gr_line (start 47 39) (end 47 41) (stroke (width 0.2) (type solid)) (layer \"F.SilkS\")"
        " (uuid g))\n",
        "(gr_text \"+\" (at 47 40) (layer \"F.SilkS\") (uuid g) (effects (font (size 1 1)"
        " (thickness 0.15))))\n"
    };
    static const char *const far[] = {
        "(gr_line (start 37 39) (end 37 41) (stroke (width 0.2) (type solid)) (layer \"F.SilkS\")"
        " (uuid g))\n",
        "(gr_text \"+\" (at 37 40) (layer \"F.SilkS\") (uuid g) (effects (font (size 1 1)"
        " (thickness 0.15))))\n",
        "(gr_text \"USB\" (at 47 40) (layer \"F.SilkS\") (uuid g) (effects (font (size 1 1)"
        " (thickness 0.15))))\n"
    };
    mt_board();
    diode(0, false);
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:D1", -1, 0);
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again();
        diode(0, false);
        mt_add("%s", near[i]);
        CHECK(mt_open(), "open the board with a drawing");
        mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
        CHECK(mt_note_has(item, "Look if it shows the polarity."), "the note");
    }
    for (size_t i = 0U; i < 3U; ++i) {
        mt_again();
        diode(0, false);
        mt_add("%s", far[i]);
        expect(item, 1, "a drawing of something else");
    }
}

static void test_other_subjects(void)
{
    mt_board();
    diode(0, true);
    tm_bottom_part("D2", 20.0, 40.0, 0, "");
    tm_rect("B.SilkS", outline);
    tm_line("B.SilkS", band);
    tm_pad(1, "B", -1.8, 0.0, "A");
    tm_pad(2, "B", 1.8, 0.0, "B");
    tm_end();
    tm_part("D3", 80.0, 40.0, 0, "");
    two_pads();
    tm_end();
    CHECK(mt_open(), "open the board");
    const uint32_t item = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:D1 S:D2 S:D3", -1, 0);
    const uint32_t net = mt_obligation(CP_OBL_MECHANICS_POLARITY, "S:D1 S:=A", -1, 0);
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_judge(item)->measured.examined == 3U, "three parts");
    CHECK(mt_note_has(item, "D3 has no mark"), "the part without a silk screen");
    mt_expect_reason(net, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
}

void test_measure_mechanics_marks(void)
{
    test_diode();
    test_tolerance();
    test_texts();
    test_pads();
    test_pad_sizes();
    test_square_pad();
    test_board_drawings();
    test_other_subjects();
}
