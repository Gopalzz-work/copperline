#include "route_own_testing.h"

/* Zones and the copper of the router: a net does not move away from its own zones, and the plan names the
 * nets of the zones that new copper can cut. */

#define BOX(left, top, right, bottom) "(pts (xy " left " " top ") (xy " right " " top ") (xy " right " " bottom \
    ") (xy " left " " bottom "))"
/* The end of the UUID, the net, the layers, the clearance, the outline and the filled copper. */
#define ZONE(end, net, layers, clearance, outline, fill) " (zone (net \"" net "\") (layers " layers ") (uuid \"" \
    UUID(end) "\") (hatch edge 0.5) (connect_pads (clearance " clearance ")) (min_thickness 0.25)" \
    " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon " outline ")" fill ")"
#define FILL(layer, outline) " (filled_polygon (layer \"" layer "\") " outline ")"
#define FRONT "\"F.Cu\""
#define BACK "\"B.Cu\""
#define LINE(net) " (gr_line (start 7 7) (end 7 9) (stroke (width 0.2) (type solid)) (layer \"F.Cu\") " net \
    " (uuid \"" UUID("e1") "\"))"
/* On the own track of A: a straight line from (5, 8) to (15, 8) with a width of 0.25. */
#define ON BOX("7", "7.5", "9", "8.5")
#define ALSO_ON BOX("11", "7.5", "13", "8.5")
#define OFF BOX("7", "9.2", "9", "10.2")

/* Copper of a person at the own track of A, which is in the way of B. */
static const struct {
    const char *text;
    const char *label;
    bool moves;
} cases[] = {
    {"", "zones: nothing on the track", true},
    {ZONE("f1", "A", FRONT, "0.2", ON, FILL("F.Cu", ON)), "zones: filled", false},
    {ZONE("f1", "A", FRONT, "0.2", ON, ""), "zones: not filled", false},
    {ZONE("f1", "A", FRONT, "0.2", OFF, FILL("F.Cu", OFF)), "zones: not on the track", true},
    {ZONE("f1", "A", BACK, "0.2", ON, FILL("B.Cu", ON)), "zones: on another layer", true},
    {ZONE("f1", "A", FRONT " " BACK, "0.2", ON, ""), "zones: on two layers", false},
    {ZONE("f1", "W", BACK, "0.2", ON, FILL("B.Cu", ON)), "zones: another net", true},
    /* The upper edge of the zone is at the lower edge of the track, 10 um below it, and 40 um below it. */
    {ZONE("f1", "A", FRONT, "0.2", BOX("7", "8.125", "9", "9"), ""), "zones: at the edge", false},
    {ZONE("f1", "A", FRONT, "0.2", BOX("7", "8.135", "9", "9"), ""), "zones: almost at the edge", false},
    {ZONE("f1", "A", FRONT, "0.2", BOX("7", "8.165", "9", "9"), ""), "zones: below the edge", true},
    /* The box of this zone touches the track. Its long side is 70 um from the round end of the track. */
    {ZONE("f1", "A", FRONT, "0.2", "(pts (xy 13 8.5989) (xy 18 7.5989) (xy 18 9.5))", ""), "zones: a long side near the track", true},
    /* The filled copper is not that of the outline any more, because a person moved the outline. */
    {ZONE("f1", "A", FRONT, "0.2", OFF, FILL("F.Cu", OFF) FILL("F.Cu", ON)), "zones: the second filled area", false},
    {ZONE("f1", "A", FRONT " " BACK, "0.2", OFF, FILL("F.Cu", OFF) FILL("B.Cu", ON)),
     "zones: a filled area on another layer", true},
    {ZONE("f1", "A", FRONT, "0.2", OFF, "") ZONE("f2", "A", FRONT, "0.2", ALSO_ON, ""), "zones: the second zone", false},
    /* One zone is on a pad, and only the track joins the other one to it. */
    {ZONE("f1", "A", FRONT, "0.2", BOX("4.8", "7.5", "6.5", "8.5"), "")
     ZONE("f2", "A", FRONT, "0.2", BOX("7.5", "7.5", "9", "8.5"), ""), "zones: two zones", false},
    {TRACK("7 8", "7 9.5", "0.25", "F.Cu", "A", UUID("e1")), "zones: a track of a person", true},
    {TRACK("7 8", "7 9.5", "0.25", "F.Cu", "", UUID("e1")), "zones: a track without a net", false},
    {" (via (at 7 8) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"A\") (uuid \"" UUID("e1") "\"))",
     "zones: a via of a person", true},
    {LINE("(net \"A\")"), "zones: a drawing with the net", false},
    {LINE(""), "zones: a drawing without a net", false}
};

static void test_tracks(void)
{
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const char *label = cases[i].label;
        const bool moves = cases[i].moves;
        if (!start_board(CROSS) || !route_own("A") || !add_text(cases[i].text) || own_of("A") != 1U) {
            check(false, label);
            continue;
        }
        keep_text();
        tasks[0] = front_task("B");
        check(run_tasks(1U) && (tasks[0].answer.state == CP_ROUTE_NET_COMPLETE) == moves
              && tasks[0].moved == (moves ? 1U : 0U), label);
        /* A track or via of the person gets its connection again. */
        check(moves ? apply_plan() && is_complete("A") && is_complete("B")
                    : tasks[0].answer.state == CP_ROUTE_NET_OPEN && is_unchanged(), label);
    }
}

/* The pads of A are on the back. A crosses a wall there with two vias and a short track on the front. Only the
 * vias have copper on the inner layers. */
static void test_vias(void)
{
    static const char body[] = PADS("RB", "B", "10 4", "10 12")
        PART("0 0", "(pad \"1\" smd rect (at 5 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))"
             "(pad \"2\" smd rect (at 15 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))")
        TRACK("10 0.6", "10 15.4", "0.15", "B.Cu", "W", UUID("01"))
        TRACK("8.6 0.6", "8.6 15.4", "0.15", "F.Cu", "W", UUID("02")) TRACK("11.4 0.6", "11.4 15.4", "0.15", "F.Cu", "W", UUID("03"));
    static const struct {
        const char *layer;
        /* The left edge of the zone, from the middle of the via. */
        double left;
        const char *label;
        bool moves;
    } zones[] = {
        {"In1.Cu", -0.6, "zone vias: on an inner layer", false},
        {"In2.Cu", 0.3, "zone vias: at the side", false},
        {"In1.Cu", 0.45, "zone vias: not on the via", true}
    };
    for (size_t i = 0U; i < sizeof zones / sizeof zones[0]; ++i) {
        char text[512];
        if (!start_board(body)) {
            return;
        }
        tasks[0] = any_task("A");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && apply_plan()
              && board_index.counts.vias == 2U && own_of("A") > 2U, "zone vias: the first net");
        const CpBoardPoint via = board_index.vias[1].position;
        const double x = via.x / 1e6 + zones[i].left;
        const double y = via.y / 1e6;
        (void)snprintf(text, sizeof text, " (zone (net \"A\") (layer \"%s\") (uuid \"" UUID("f1") "\") (hatch edge 0.5)"
            " (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
            " (polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))", zones[i].layer, x, y - 0.5, x + 1.0, y,
            x, y + 0.5);
        check(add_text(text), zones[i].label);
        keep_text();
        tasks[0] = front_task("B");
        check(run_tasks(1U) && (tasks[0].answer.state == CP_ROUTE_NET_COMPLETE) == zones[i].moves
              && tasks[0].moved == (zones[i].moves ? 1U : 0U), zones[i].label);
        check(zones[i].moves || is_unchanged(), zones[i].label);
    }
}

/* B goes straight from (10, 3) to (10, 13). Its left edge is at 9.875. The clearance is 0.2, and 1 for HV. */
static void test_cuts(void)
{
    static const struct {
        const char *text;
        const char *label;
        uint32_t count;
        bool through;
    } zones[] = {
        {"", "cuts: no zone", 0U, false},
        {ZONE("f1", "Z", FRONT, "0.2", BOX("9", "5", "11", "6"), ""), "cuts: not filled", 1U, false},
        {ZONE("f1", "Z", FRONT, "0.2", BOX("9", "5", "11", "6"), FILL("F.Cu", BOX("9", "5", "11", "6"))),
         "cuts: filled", 1U, true},
        {ZONE("f1", "Z", BACK, "0.2", BOX("9", "5", "11", "6"), ""), "cuts: another layer", 0U, false},
        {ZONE("f1", "Z", FRONT " " BACK, "0.2", BOX("9", "5", "11", "6"), ""), "cuts: two layers", 1U, false},
        {ZONE("f1", "B", FRONT, "0.2", BOX("9", "5", "11", "6"), ""), "cuts: the same net", 0U, false},
        {ZONE("f1", "", FRONT, "0.2", BOX("9", "5", "11", "6"), ""), "cuts: no net", 0U, false},
        {ZONE("f1", "Z", FRONT, "0.2", BOX("5", "5", "9.665", "6"), ""), "cuts: at the clearance", 1U, false},
        {ZONE("f1", "Z", FRONT, "0.2", BOX("5", "5", "9.645", "6"), ""), "cuts: beyond the clearance", 0U, false},
        {ZONE("f1", "Z", FRONT, "0.5", BOX("5", "5", "9.365", "6"), ""), "cuts: at the clearance of the zone", 1U, false},
        {ZONE("f1", "Z", FRONT, "0.5", BOX("5", "5", "9.345", "6"), ""), "cuts: beyond the clearance of the zone", 0U, false},
        {ZONE("f1", "HV", FRONT, "0.2", BOX("5", "5", "8.865", "6"), ""), "cuts: at the clearance of the net", 1U, false},
        {ZONE("f1", "HV", FRONT, "0.2", BOX("5", "5", "8.845", "6"), ""), "cuts: beyond the clearance of the net", 0U, false},
        /* KiCad makes the teardrop again from the track of its own net. */
        {" (zone (net \"Z\") (layer \"F.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5) (attr (teardrop (type padvia)))"
         " (connect_pads yes (clearance 0)) (min_thickness 0.1) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
         " (polygon " BOX("9", "5", "11", "6") "))", "cuts: a teardrop", 0U, false},
        {ZONE("f1", "Z", FRONT, "0.2", BOX("9", "5", "11", "6"), "") ZONE("f2", "Y", FRONT, "0.2", BOX("9", "7", "11", "8"), ""),
         "cuts: two nets", 2U, false},
        {ZONE("f1", "Z", BACK, "0.2", BOX("9", "5", "11", "6"), "") ZONE("f2", "Z", FRONT, "0.2", BOX("9", "7", "11", "8"), "")
         ZONE("f3", "Z", FRONT, "0.2", BOX("9", "9", "11", "10"), ""), "cuts: three zones of a net", 1U, false}
    };
    for (size_t i = 0U; i < sizeof zones / sizeof zones[0]; ++i) {
        if (!start_board(PADS("RB", "B", "10 3", "10 13")) || !add_text(zones[i].text)) {
            check(false, zones[i].label);
            continue;
        }
        plan_options.board.through_zones = zones[i].through;
        tasks[0] = front_task("B");
        check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && plan.work.copper_count == 1U
              && plan.cut_count == zones[i].count, zones[i].label);
        uint32_t named = 0U;
        for (uint32_t k = 0U; k < board_index.net_count; ++k) {
            named += plan.cut[k] ? 1U : 0U;
        }
        check(named == zones[i].count && !plan.cut[tasks[0].net.net], zones[i].label);
    }
    plan_options.board.through_zones = false;
}

/* The net of the task has the clearance of 1 mm. The left edge of its track is at 9.75. */
static void test_own_clearance(void)
{
    static const char *const zones[] = {ZONE("f1", "Z", FRONT, "0.2", BOX("5", "5", "8.74", "6"), ""),
                                        ZONE("f1", "Z", FRONT, "0.2", BOX("5", "5", "8.72", "6"), "")};
    for (uint32_t i = 0U; i < 2U; ++i) {
        check(start_board(PADS("RB", "HV", "10 3", "10 13")) && add_text(zones[i]), "own clearance: the board");
        tasks[0] = front_task("HV");
        check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && plan.work.copper_count == 1U
              && plan.cut_count == 1U - i, "own clearance: the zone");
    }
}

/* The moved net cuts the zone, and not the net of the task. A via cuts a zone on an inner layer. */
static void test_other_cuts(void)
{
    static const char above[] = ZONE("f1", "Z", FRONT, "0.2", BOX("1", "0.6", "19", "1.9"), "")
        ZONE("f2", "Z", FRONT, "0.2", BOX("1", "14.1", "19", "15.4"), "");
    char text[512];
    if (!start_board(CROSS) || !route_own("A") || !add_text(above)) {
        check(false, "other cuts: the first net");
        return;
    }
    const uint32_t zone = cp_board_net_find(&board_index, "Z");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].moved == 1U && plan.cut_count == 1U && plan.cut[zone], "other cuts: the moved net");
    for (uint32_t kind = 0U; kind < 2U; ++kind) {
        static const char body[] = PART("5 8", SMD("1", "0 0", "1 1", "A")
            "(pad \"2\" smd rect (at 10 0) (size 1 1) (layers \"B.Cu\") (net \"A\"))");
        /* The right edge of the zone is 0.25 or 0.28 from the copper of the via: the clearance to a hole is 0.25. */
        const double gap = kind == 0U ? 0.25 : 0.28;
        if (!start_board(body)) {
            return;
        }
        tasks[0] = any_task("A");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && plan.cut_count == 0U && apply_plan() && board_index.counts.vias == 1U, "other cuts: a via");
        const double x = board_index.vias[0].position.x / 1e6 - 0.4 - gap;
        const double y = board_index.vias[0].position.y / 1e6;
        (void)snprintf(text, sizeof text, " (zone (net \"Z\") (layer \"In2.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5)"
            " (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
            " (polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))", x, y - 0.5, x, y + 0.5, x - 1.0, y);
        check(start_board(body) && add_text(text), "other cuts: the zone");
        tasks[0] = any_task("A");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && plan.cut_count == (kind == 0U ? 1U : 0U), "other cuts: the zone on an inner layer");
    }
}

void test_move_cuts(void)
{
    outline_corner = "20 16";
    test_vias();
    test_cuts();
    test_own_clearance();
    test_other_cuts();
    outline_corner = NULL;
}

void test_move_zones(bool through)
{
    outline_corner = "20 16";
    plan_options.board.through_zones = through;
    test_tracks();
    plan_options.board.through_zones = false;
    outline_corner = NULL;
}
