#include "test_measure_mechanics.h"

/* Test points: which nodes the test equipment can reach. */

static const TmBox yard = {-1.5, -1.0, 1.5, 1.0};

/* Two resistors on the nodes A and B, so that each node has two pads. */
static void two_resistors(void)
{
    static const char *const names[] = {"R1", "R2"};
    for (int i = 0; i < 2; ++i) {
        tm_part(names[i], 20.0 + 10.0 * i, 20.0, 0, "");
        tm_rect("F.CrtYd", yard);
        tm_pad(1, "F", -0.8, 0.0, "A");
        tm_pad(2, "F", 0.8, 0.0, "B");
        tm_end();
    }
}

/* A via of 0.6 mm. text says something about its solder mask. */
static void via(const char *net, double x, const char *text)
{
    mt_add("(via (at %.3f 40) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") %s (net \"%s\")"
           " (uuid v_%s))\n", x, text, net, net);
}

/* A test point of 1 mm on one side. */
static void test_point(const char *name, const char *layer, double x, const char *net)
{
    tm_part(name, x, 60.0, 0, "(attr exclude_from_pos_files exclude_from_bom)\n");
    tm_pad(1, layer, 0.0, 0.0, net);
    tm_end();
}

static uint32_t access_rule(const char *objects)
{
    return mt_obligation(CP_OBL_MECHANICS_TEST_ACCESS, objects, -1, 0);
}

static void expect(uint32_t item, int64_t count, const char *label)
{
    CHECK(mt_open(), label);
    mt_expect(item, count > 0 ? CP_OBL_FAIL : CP_OBL_PASS, count * MM, 0);
}

static void test_test_points(void)
{
    mt_board();
    two_resistors();
    test_point("TP1", "B", 20.0, "A");
    CHECK(mt_open(), "open the board");
    const uint32_t item = access_rule("");
    const uint32_t only = access_rule("S:=A");
    const uint32_t part = access_rule("S:R1");
    const uint32_t pin = access_rule("S:R1.2");
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    CHECK(mt_judge(item)->measured.examined == 2U, "two nodes");
    CHECK(mt_place_near(item, tm_at(20.8, 20.0), 0), "the first pad of B");
    CHECK(mt_note_has(item, "No target for B. Only from the bottom: A. The smallest target is"
                            " 1 mm wide."), "the note");
    mt_expect(only, CP_OBL_PASS, 0, 0);
    mt_expect(part, CP_OBL_FAIL, 1 * MM, 0);
    mt_expect(pin, CP_OBL_FAIL, 1 * MM, 0);
    mt_again();
    two_resistors();
    test_point("TP1", "B", 20.0, "A");
    test_point("TP2", "F", 30.0, "B");
    expect(item, 0, "the corrected board");
    CHECK(mt_note_has(item, "Only from the top: B. Only from the bottom: A."), "the sides");
    /* The largest target of a node counts. */
    mt_again();
    two_resistors();
    test_point("TP1", "B", 20.0, "A");
    test_point("TP2", "F", 30.0, "B");
    via("A", 40.0, "(tenting (front no) (back no))");
    expect(only, 0, "a node with two targets");
    CHECK(mt_note_has(only, "The smallest target is 1 mm wide."), "the larger target");
    /* A net with one pad is no node, but it can be a subject. */
    mt_again();
    two_resistors();
    test_point("TP1", "B", 20.0, "A");
    test_point("TP2", "F", 30.0, "B");
    tm_part("U1", 70.0, 20.0, 0, "");
    tm_rect("F.CrtYd", yard);
    tm_pad(1, "F", 0.0, 0.0, "C");
    tm_end();
    expect(item, 0, "a node with one pad");
}

/* Vias with and without solder mask. */
static void test_vias(void)
{
    static const struct {
        const char *text;
        bool front;
        bool back;
    } cases[] = {
        {"", false, false},
        {"(tenting (front no) (back no))", true, true},
        {"(tenting (front yes) (back no))", false, true},
        {"(tenting (front no) (back yes))", true, false},
        {"(tenting (front none) (back no))", false, true},
        {"(tenting none)", true, true},
        {"(tenting front)", false, false},
        {"(tenting (front no) (back no)) (covering (front yes) (back no))", false, true}
    };
    mt_board();
    two_resistors();
    CHECK(mt_open(), "open the board");
    const uint32_t item = access_rule("S:=A");
    mt_expect(item, CP_OBL_FAIL, 1 * MM, 0);
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        mt_again();
        two_resistors();
        via("A", 20.0, cases[i].text);
        expect(item, cases[i].front || cases[i].back ? 0 : 1, cases[i].text);
        CHECK(mt_note_has(item, "Only from the top: A.") == (cases[i].front && !cases[i].back),
              "the top");
        CHECK(mt_note_has(item, "Only from the bottom: A.") == (cases[i].back && !cases[i].front),
              "the bottom");
    }
    CHECK(mt_note_has(item, "The smallest target is 0.6 mm wide."), "the size of the via");
    /* The setting of the board. A via with its own setting does not use it. */
    static const char *const vias[] = {"", "(tenting (front yes) (back yes))"};
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again_without_edge();
        mt_add("(setup (tenting (front no) (back no)) (covering (front no) (back no)))\n");
        two_resistors();
        via("A", 20.0, vias[i]);
        expect(item, i == 0U ? 0 : 1, "the setting of the board");
    }
}

/* A part above the target. */
static void test_beneath(void)
{
    mt_board();
    two_resistors();
    via("A", 20.0, "(tenting (front no) (back yes))");
    CHECK(mt_open(), "open the board");
    const uint32_t item = access_rule("S:=A");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    /* The courtyard of U1 starts at x = 20.28, and the via goes to 20.3. */
    static const double places[] = {21.78, 21.9};
    for (size_t i = 0U; i < 2U; ++i) {
        mt_again();
        two_resistors();
        via("A", 20.0, "(tenting (front no) (back yes))");
        tm_part("U1", places[i], 40.0, 0, "");
        tm_rect("F.CrtYd", yard);
        tm_end();
        expect(item, i == 0U ? 1 : 0, "a part near the via");
    }
    /* A part on the other side, a test point, and a connector at the edge of the board. */
    mt_again();
    two_resistors();
    via("A", 20.0, "(tenting (front no) (back yes))");
    tm_bottom_part("U1", 20.0, 40.0, 0, "");
    tm_rect("B.CrtYd", yard);
    tm_end();
    tm_part("TP1", 20.0, 40.0, 0, "(attr exclude_from_bom)\n");
    tm_rect("F.CrtYd", yard);
    tm_end();
    expect(item, 0, "no body above the via");
    /* A shield that somebody buys apart is not in the list of parts, but it has a body. */
    mt_again();
    two_resistors();
    via("A", 20.0, "(tenting (front no) (back yes))");
    tm_part("G1", 20.0, 40.0, 0, "(attr exclude_from_bom)\n");
    tm_rect("F.CrtYd", yard);
    tm_end();
    expect(item, 1, "a part that is not in the list of parts");
    mt_again();
    two_resistors();
    via("A", 20.0, "(tenting (front no) (back yes))");
    mt_add("(footprint \"T:EDGE\" (layer \"F.Cu\") (uuid J9) (at 20 40)\n"
           "(property \"Reference\" \"J9\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(fp_rect (start -2 -2) (end 2 2) (stroke (width 0.05) (type solid)) (fill no)"
           " (layer \"F.CrtYd\") (uuid J9_y))\n"
           "(pad \"1\" connect rect (at 0 1.5) (size 1 1) (layers \"F.Cu\" \"F.Mask\")"
           " (uuid J9_1)))\n");
    expect(item, 0, "a connector at the edge of the board");
}

/* A heat sink has only a 3D model or a height, and nothing is drawn. Its place is not known. */
static void test_not_drawn(void)
{
    static const char *const texts[] = {
        "(model \"${KICAD9_3DMODEL_DIR}/Heatsink.3dshapes/HS.wrl\" (offset (xyz 0 0 0)))\n",
        "(property \"Height\" \"9 mm\" (at 0 0) (layer \"F.Fab\") (uuid HS1_h))\n", ""};
    mt_board();
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        mt_again();
        two_resistors();
        test_point("TP1", "F", 20.0, "A");
        tm_part("HS1", 20.0, 60.0, 0, "");
        mt_add("%s", texts[i]);
        tm_end();
        CHECK(mt_open(), "a heat sink without a drawing");
        const uint32_t item = access_rule("S:=A");
        const bool body = (bool)(i < 2U);
        CHECK(mt_judge(item)->state == (body ? CP_OBL_NOT_CHECKED : CP_OBL_PASS), "a heat sink without a drawing");
        CHECK(!body || mt_note_has(item, "The courtyard of HS1 is not drawn"), "the note names the part");
    }
}

/* A pad of a plated hole can have no copper on the bottom. It is then no target. */
static void test_pad_without_copper(void)
{
    static const char *const nets[3] = {"A1", "B1", "C1"};
    mt_board();
    for (int i = 0; i < 3; ++i) {
        mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid J%d) (at %d 20)\n(property \"Reference\" \"J%d\" (at 0 0) (layer \"F.Fab\"))\n"
               "(fp_rect (start -3 -3) (end 3 3) (stroke (width 0.05) (type solid)) (fill no) (layer \"F.CrtYd\") (uuid J%d_y))\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\" \"*.Mask\") %s"
               " (net \"%s\") (uuid J%d_1)))\n", i + 1, 20 + 10 * i, i + 1, i + 1, i == 1 ? "" : " (remove_unused_layers yes) (keep_end_layers no)", nets[i], i + 1);
    }
    CHECK(mt_open(), "three pins with holes");
    const uint32_t item = access_rule("S:=A1 S:=B1 S:=C1");
    mt_expect(item, CP_OBL_FAIL, 2 * MM, 0);
    CHECK(mt_note_has(item, "No target for A1, C1."), "the nodes without a target");
}

/* The pins of a part with holes are free on its other side. */
static void test_holes(void)
{
    mt_board();
    two_resistors();
    tm_part("J1", 50.0, 40.0, 0, "");
    tm_rect("F.CrtYd", yard);
    tm_pad(1, "*", -0.8, 0.0, "A");
    tm_pad(2, "*", 0.8, 0.0, "B");
    tm_end();
    CHECK(mt_open(), "open the board");
    const uint32_t item = access_rule("");
    mt_expect(item, CP_OBL_PASS, 0, 0);
    CHECK(mt_note_has(item, "Only from the bottom: A, B."), "two nodes on one side");
    /* A pad without an opening in the solder mask. */
    mt_again();
    two_resistors();
    tm_part("TP1", 50.0, 40.0, 0, "");
    mt_add("(pad \"1\" smd circle (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"A\") (uuid t1))\n");
    tm_end();
    test_point("TP2", "F", 30.0, "B");
    expect(item, 1, "a pad below the solder mask");
    /* An open courtyard can hide a target. */
    mt_again();
    two_resistors();
    test_point("TP1", "F", 20.0, "A");
    test_point("TP2", "F", 30.0, "B");
    tm_part("U1", 70.0, 40.0, 0, "");
    tm_line("F.CrtYd", yard);
    tm_end();
    CHECK(mt_open(), "open the board with an open courtyard");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_INCOMPLETE);
    CHECK(mt_note_has(item, "The courtyard of U1 is not closed."), "the note");
}

/* Many nodes: the note has the first names. */
static void test_many_nodes(void)
{
    mt_board();
    for (int i = 0; i < 6; ++i) {
        char name[8] = "R0";
        char net[8] = "N0";
        name[1] = (char)('0' + i);
        net[1] = (char)('0' + i);
        tm_part(name, 10.0 + 10.0 * i, 20.0, 0, "");
        tm_rect("F.CrtYd", yard);
        tm_pad(1, "F", -0.8, 0.0, net);
        tm_pad(2, "F", 0.8, 0.0, net);
        tm_end();
    }
    CHECK(mt_open(), "open the board");
    const uint32_t item = access_rule("");
    mt_expect(item, CP_OBL_FAIL, 6 * MM, 0);
    CHECK(mt_note_has(item, "No target for N0, N1, N2, N3 and 2 other nodes."), "the names");
    CHECK(mt_judge(item)->measured.place_count == 6U, "each node has a place");
    mt_again();
    CHECK(mt_open(), "open an empty board");
    mt_expect_reason(item, CP_OBL_NOT_CHECKED, CP_OBL_REASON_NOTHING_EXAMINED);
}

void test_measure_mechanics_access(void)
{
    test_test_points();
    test_vias();
    test_beneath();
    test_not_drawn();
    test_pad_without_copper();
    test_holes();
    test_many_nodes();
}
