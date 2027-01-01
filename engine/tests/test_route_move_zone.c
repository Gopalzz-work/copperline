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
/* A zone with a priority on the front. */
#define OVER(end, net, priority, outline) ZONE(end, net, FRONT ") (priority " priority, "0.2", outline, "")
#define LINE(net) " (gr_line (start 7 7) (end 7 9) (stroke (width 0.2) (type solid)) (layer \"F.Cu\") " net \
    " (uuid \"" UUID("e1") "\"))"
/* On the own track of A: a straight line from (5, 8) to (15, 8) with a width of 0.25. */
#define ON BOX("7", "7.5", "9", "8.5")
#define ALSO_ON BOX("11", "7.5", "13", "8.5")
#define OFF BOX("7", "9.2", "9", "10.2")

static bool is_cut(const char *net)
{
    const CpRouteBoardNet one = net_named(net);
    return plan.cut[one.net] && cp_route_board_answer(&plan.work, &one).state != CP_ROUTE_NET_COMPLETE;
}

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
    {ZONE("f1", "A", FRONT, "0.2", OFF ") (polygon " ON, ""), "zones: the second outline", false},
    /* Only a track of the person is at the zone. */
    {TRACK("7 8", "7 11", "0.25", "F.Cu", "A", UUID("e1")) ZONE("f1", "A", FRONT, "0.2", BOX("6.5", "10.5", "7.5", "12"), ""),
     "zones: on a track of a person", true},
    {" (zone (net \"A\") (layer \"F.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5) (attr (teardrop (type padvia)))"
     " (connect_pads yes (clearance 0)) (min_thickness 0.1) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
     " (polygon " OFF "))", "zones: a teardrop that is not on the track", false},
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

/* An outline that goes around an own via two times, or one time in each direction. KiCad fills the place in the
 * first case, and not in the second one. */
static void test_double_outline(void)
{
    static const char body[] = PADS("RB", "B", "10 4", "10 12")
        PART("0 0", "(pad \"1\" smd rect (at 5 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))"
             "(pad \"2\" smd rect (at 15 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))")
        TRACK("10 0.6", "10 15.4", "0.15", "B.Cu", "W", UUID("01"))
        TRACK("8.6 0.6", "8.6 15.4", "0.15", "F.Cu", "W", UUID("02")) TRACK("11.4 0.6", "11.4 15.4", "0.15", "F.Cu", "W", UUID("03"));
    for (uint32_t kind = 0U; kind < 3U; ++kind) {
        char text[1024];
        size_t used = 0U;
        if (!start_board(body)) {
            return;
        }
        tasks[0] = any_task("A");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && apply_plan() && board_index.counts.vias == 2U, "double outline: the first net");
        const CpBoardPoint via = board_index.vias[1].position;
        used = (size_t)snprintf(text, sizeof text, " (zone (net \"A\") (layer \"In1.Cu\") (uuid \"" UUID("f1") "\")"
            " (hatch edge 0.5) (connect_pads (clearance 0.2)) (min_thickness 0.25)"
            " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts");
        for (uint32_t i = 0U; i < 10U; ++i) {
            /* The large square, and then the small one. kind 1 turns the small one, and kind 2 turns both. */
            static const double x[] = {-1.0, 1.0, 1.0, -1.0, -1.0};
            static const double y[] = {-1.0, -1.0, 1.0, 1.0, -1.0};
            const double half = i < 5U ? 0.7 : 0.6;
            const bool turned = kind == 2U || (kind == 1U && i >= 5U);
            const uint32_t k = turned ? 4U - i % 5U : i % 5U;
            used += (size_t)snprintf(&text[used], sizeof text - used, " (xy %.6f %.6f)", via.x / 1e6 + x[k] * half,
                                     via.y / 1e6 + y[k] * half);
        }
        (void)snprintf(&text[used], sizeof text - used, ")))");
        check(add_text(text), "double outline: the zone");
        keep_text();
        tasks[0] = front_task("B");
        check(run_tasks(1U) && tasks[0].moved == (kind == 1U ? 1U : 0U) && (kind == 1U || is_unchanged()),
              "double outline: the move");
    }
}

/* An own via in an outline that goes around it two times, with corners at the height of the via, in each direction. */
static void test_corners(void)
{
    static const char body[] = PADS("RB", "B", "10 4", "10 12")
        PART("0 0", "(pad \"1\" smd rect (at 5 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))"
             "(pad \"2\" smd rect (at 15 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))")
        TRACK("10 0.6", "10 15.4", "0.15", "B.Cu", "W", UUID("01"))
        TRACK("8.6 0.6", "8.6 15.4", "0.15", "F.Cu", "W", UUID("02")) TRACK("11.4 0.6", "11.4 15.4", "0.15", "F.Cu", "W", UUID("03"));
    for (uint32_t i = 0U; i < 2U; ++i) {
        char text[1024];
        if (!start_board(body)) {
            return;
        }
        tasks[0] = any_task("A");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && apply_plan() && board_index.counts.vias == 2U, "corners: the first net");
        const double x = board_index.vias[1].position.x / 1e6;
        const double y = board_index.vias[1].position.y / 1e6;
        const double turn = i == 0U ? 1.0 : -1.0;
        (void)snprintf(text, sizeof text, " (zone (net \"A\") (layer \"In1.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5)"
            " (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
            " (polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f)"
            " (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))",
            x - 0.9, y, x, y - 0.9 * turn, x + 0.9, y, x, y + 0.9 * turn, x - 0.9, y,
            x - 0.75, y, x, y - 0.75 * turn, x + 0.75, y, x, y + 0.75 * turn, x - 0.75, y);
        check(add_text(text), "corners: the zone");
        keep_text();
        tasks[0] = front_task("B");
        check(run_tasks(1U) && tasks[0].moved == 0U && is_unchanged(), "corners: the via stays");
    }
}

#define ROUND(x0, x1, x2, y0, y1, y2) "(pts (arc (start " x0 " " y1 ") (mid " x1 " " y0 ") (end " x2 " " y1 ")) (arc (start " x2 " " y1 \
    ") (mid " x1 " " y2 ") (end " x0 " " y1 ")))"

/* Outlines with arcs. The new copper is between the arc and the lines of its three points, farther from the lines than
 * the margin. */
static void test_curves(void)
{
    static const struct {
        const char *corner;
        const char *pads;
        const char *outline;
        const char *label;
        uint32_t count;
    } rows[] = {
        /* A circle with a radius of 7 at (9, 8). The pads are at 6.56 from the middle, at 45 degrees. */
        {"20 16", PART("0 0", SMD("1", "12.295109 13.982113", "0.25 0.25", "B") SMD("2", "14.982113 11.295109", "0.25 0.25", "B")),
         ROUND("2", "9", "16", "1", "8", "15"), "curves: a circle", 1U},
        /* The same circle, and a track outside of it: 7 + 1.285 + 0.125 from the middle. */
        {"40 30", PART("0 0", SMD("1", "9 16.4", "0.2 0.2", "B") SMD("2", "9.5 16.4", "0.2 0.2", "B")),
         ROUND("2", "9", "16", "1", "8", "15"), "curves: near the circle", 1U},
        {"40 30", PART("0 0", SMD("1", "9 16.43", "0.2 0.2", "B") SMD("2", "9.1 16.43", "0.2 0.2", "B")),
         ROUND("2", "9", "16", "1", "8", "15"), "curves: beyond the circle", 0U},
        /* A corner of 90 degrees with a radius of 25 at (30, 30). The pads are at 24.95, at 22.5 degrees. */
        {"60 60", PART("0 0", SMD("1", "53.241978 39.085909", "0.2 0.2", "B") SMD("2", "52.859295 40.009788", "0.2 0.2", "B")),
         "(pts (xy 5 5) (xy 55 5) (arc (start 55 30) (mid 47.67767 47.67767) (end 30 55)) (xy 5 55))", "curves: a round corner", 1U},
        /* A zone before this one has an arc at a different place of its outline. */
        {"20 16", PART("0 0", SMD("1", "12.295109 13.982113", "0.25 0.25", "B") SMD("2", "14.982113 11.295109", "0.25 0.25", "B"))
         ZONE("f2", "Y", BACK, "0.2", "(pts (xy 1 1) (xy 19 1) (arc (start 19 10) (mid 17.535534 13.535534) (end 14 15)) (xy 1 15))", ""),
         ROUND("2", "9", "16", "1", "8", "15"), "curves: two zones with arcs", 1U},
        /* The arc goes into the zone, with a radius of 5: the place at (10, 8) is free. */
        {"20 16", PART("0 0", SMD("1", "10 7.8", "0.2 0.2", "B") SMD("2", "10 8.2", "0.2 0.2", "B")),
         "(pts (xy 1 1) (xy 19 1) (xy 19 8) (arc (start 15 8) (mid 10 3) (end 5 8)) (xy 1 8))", "curves: an arc into the zone", 0U},
        /* The copper is near the line between two of the three points, and 1.48 from the arc. */
        {"20 16", PART("0 0", SMD("1", "7.4 5.8", "0.2 0.2", "B") SMD("2", "7.8 5.4", "0.2 0.2", "B")),
         "(pts (xy 1 1) (xy 19 1) (xy 19 8) (arc (start 15 8) (mid 10 3) (end 5 8)) (xy 1 8))", "curves: near the line", 0U}
    };
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        outline_corner = rows[i].corner;
        char text[1024];
        (void)snprintf(text, sizeof text, " (zone (net \"Z\") (layer \"F.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5)"
            " (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon %s))",
            rows[i].outline);
        check(start_board(rows[i].pads) && add_text(text), rows[i].label);
        tasks[0] = front_task("B");
        check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && plan.cut_count == rows[i].count, rows[i].label);
    }
    outline_corner = "20 16";
}

/* The number of points for the arc at this corner of the first outline. */
static size_t arc_points(uint32_t corner)
{
    static CpBoardPoint points[1024];
    const CpBoardPoint *from = &board_index.points[board_index.polygons[board_index.zones[0].first_polygon].first_point + corner];
    const CpGeomArc arc = {from[0], from[1], from[2]};
    uint32_t count = 0U;
    check(cp_geom_arc(&arc, points, 1024U, &count) == CP_GEOM_OK, "curved zone: the arc");
    return count;
}

/* An own via is in the curved part of a zone of its net, 0.45 from the arc. It keeps the net in its place. Without memory
 * for the points of the arc, the via counts as in the zone. */
static void test_curved_zone(void)
{
    static const char body[] = PADS("RB", "B", "10 4", "10 12")
        PART("0 0", "(pad \"1\" smd rect (at 5 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))"
             "(pad \"2\" smd rect (at 15 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))")
        TRACK("10 0.6", "10 15.4", "0.15", "B.Cu", "W", UUID("01"))
        TRACK("8.6 0.6", "8.6 15.4", "0.15", "F.Cu", "W", UUID("02")) TRACK("11.4 0.6", "11.4 15.4", "0.15", "F.Cu", "W", UUID("03"));
    /* The via is at 5.55 from the middle, in the circle, or at 6.5 and outside of it. */
    static const double places[] = {5.55, 6.5};
    for (uint32_t i = 0U; i < 2U; ++i) {
        char text[1024];
        if (!start_board(body)) {
            return;
        }
        tasks[0] = any_task("A");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && apply_plan() && board_index.counts.vias == 2U, "curved zone: the first net");
        /* The right via, and the middle of the circle is on its right side. */
        const uint32_t right = board_index.vias[0].position.x > board_index.vias[1].position.x ? 0U : 1U;
        const double x = board_index.vias[right].position.x / 1e6 + places[i] * 0.70710678;
        const double y = board_index.vias[right].position.y / 1e6 + places[i] * 0.70710678;
        (void)snprintf(text, sizeof text, " (zone (net \"A\") (layer \"In1.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5)"
            " (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
            " (polygon (pts (arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f)) (arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f))"
            " (xy %.6f %.6f))))", x - 6.0, y, x, y - 6.0, x + 6.0, y, x + 6.0, y, x, y + 6.0, x - 6.0, y, x - 6.0, y);
        check(add_text(text), "curved zone: the zone");
        keep_text();
        tasks[0] = front_task("B");
        check(run_tasks(1U) && tasks[0].moved == i && (i == 1U || is_unchanged()), "curved zone: the via");
        if (i == 1U) {
            plan.kinds[board_index.zones[0].net] = (uint8_t)CP_ROUTE_OWN_MOVES;
            check(!cp_route_plan_holds_zone(&plan, &board_index.zones[0]), "curved zone: the memory is sufficient");
            /* The points of both arcs, and one corner. */
            const size_t need = (arc_points(0U) + arc_points(3U) + 1U) * sizeof(CpBoardPoint);
            check(need > 100U * sizeof(CpBoardPoint), "curved zone: the points");
            for (size_t size = 0U; size <= need; size += sizeof(CpBoardPoint)) {
                plan.memory.scratch.size = size;
                check(cp_route_plan_holds_zone(&plan, &board_index.zones[0]) == (size < need), "curved zone: no memory");
            }
        }
    }
}

/* KiCad makes a ring of copper around a via in a zone with a hatch, also when the via is outside of the zone. The zone
 * of A is 0.786 from the own via, which goes away. */
static void test_hatch_ring(void)
{
    static const char body[] = PART("0 0", SMD("1", "3 8", "1 1", "A") "(pad \"2\" smd rect (at 16 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))")
        PART("0 0", "(pad \"1\" smd rect (at 10 2) (size 0.6 0.6) (layers \"B.Cu\") (net \"B\"))"
             "(pad \"2\" smd rect (at 10 14) (size 0.6 0.6) (layers \"B.Cu\") (net \"B\"))")
        TRACK("0.5 8", "3.15 8", "0.25", "B.Cu", "W", UUID("01")) TRACK("16.85 8", "19.5 8", "0.25", "B.Cu", "W", UUID("02"));
    char text[512];
    check(start_board(body), "hatch ring: the board");
    tasks[0] = any_task("A");
    tasks[0].net.layers = 9U;
    check(run_tasks(1U) && apply_plan() && board_index.counts.vias == 1U, "hatch ring: the first net");
    const double x = board_index.vias[0].position.x / 1e6 + 0.4 + 0.786;
    const double y = board_index.vias[0].position.y / 1e6;
    (void)snprintf(text, sizeof text, " (zone (net \"A\") (layer \"F.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5)"
        " (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (mode hatch) (thermal_gap 0.5) (thermal_bridge_width 0.5)"
        " (hatch_thickness 0.5) (hatch_gap 0.5) (hatch_orientation 0)) (polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f)"
        " (xy %.6f %.6f))))", x, y - 0.3, x + 0.5, y - 0.3, x + 0.5, y + 0.3, x, y + 0.3);
    check(add_text(text), "hatch ring: the zone");
    tasks[0] = any_task("B");
    tasks[0].net.layers = 8U;
    tasks[0].net.no_vias = true;
    check(run_tasks(1U) && tasks[0].moved == 1U && is_cut("A"), "hatch ring: the zone");
}

/* After the limit of the corners, and only then, copper in the box of the zone counts as copper at the zone. */
static void test_steps(void)
{
    static const char zone[] = ZONE("f1", "A", FRONT, "0.2", "(pts (xy 13 8.5989) (xy 18 7.5989) (xy 18 9.5))", "");
    const uint64_t most = 67108864U;
    if (!start_board(CROSS) || !route_own("A") || !add_text(zone)) {
        check(false, "steps: the first net");
        return;
    }
    tasks[0] = front_task("B");
    check(run_tasks(1U) && plan.zone_steps > 0U && plan.zone_steps < 100U, "steps: they count");
    plan.zone_steps = most - 3U;
    check(!cp_route_plan_holds_zone(&plan, &board_index.zones[0]), "steps: at the limit");
    plan.zone_steps = most - 2U;
    check(cp_route_plan_holds_zone(&plan, &board_index.zones[0]), "steps: after the limit");
}

/* B goes straight from (10, 3) to (10, 13). Its left edge is at 9.875. The margin is 1.285: the thermal gap of 0.5,
 * the thermal width of 0.5, the minimum width of 0.25, three times the curve error of 0.005, and 0.02. */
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
        {ZONE("f1", "Z", FRONT, "0.2", BOX("5", "5", "8.595", "6"), ""), "cuts: at the margin", 1U, false},
        {ZONE("f1", "Z", FRONT, "0.2", BOX("5", "5", "8.585", "6"), ""), "cuts: beyond the margin", 0U, false},
        {ZONE("f1", "Z", FRONT, "0.7", BOX("5", "5", "8.395", "6"), ""), "cuts: at the clearance of the zone", 1U, false},
        {ZONE("f1", "Z", FRONT, "0.7", BOX("5", "5", "8.385", "6"), ""), "cuts: beyond the clearance of the zone", 0U, false},
        {ZONE("f1", "HV", FRONT, "0.2", BOX("5", "5", "8.095", "6"), ""), "cuts: at the clearance of the net", 1U, false},
        {ZONE("f1", "HV", FRONT, "0.2", BOX("5", "5", "8.085", "6"), ""), "cuts: beyond the clearance of the net", 0U, false},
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

/* Z is on the new track of B, from (9, 5) to (11, 6). The other zones are not at new copper. Each of them can lose
 * copper when a zone with the same or a higher priority changes beside it. */
static void test_next_zones(void)
{
#define MAIN(priority) OVER("f1", "Z", priority, BOX("9", "5", "11", "6"))
#define FAR BOX("15", "5", "17", "6")
#define AT_FAR BOX("16", "5", "18", "6")
    static const struct {
        const char *text;
        const char *label;
        uint32_t count;
    } zones[] = {
        {MAIN("1") OVER("f2", "Y", "0", BOX("11.45", "5", "13", "6")), "next zones: a lower priority", 2U},
        {MAIN("1") OVER("f2", "Y", "1", BOX("11.45", "5", "13", "6")), "next zones: the same priority", 2U},
        {MAIN("1") OVER("f2", "Y", "2", BOX("11.45", "5", "13", "6")), "next zones: a higher priority", 1U},
        {MAIN("1") ZONE("f2", "Y", BACK, "0.2", BOX("11.45", "5", "13", "6"), ""), "next zones: another layer", 1U},
        {MAIN("1") OVER("f2", "Y", "0", BOX("12.28", "5", "13", "6")), "next zones: near the right side", 2U},
        {MAIN("1") OVER("f2", "Y", "0", BOX("12.29", "5", "13", "6")), "next zones: beyond the right side", 1U},
        {MAIN("1") OVER("f2", "Y", "0", BOX("7", "5", "7.72", "6")), "next zones: near the left side", 2U},
        {MAIN("1") OVER("f2", "Y", "0", BOX("7", "5", "7.71", "6")), "next zones: beyond the left side", 1U},
        {MAIN("1") OVER("f2", "Y", "0", BOX("11.45", "3", "12", "3.72")), "next zones: near the upper side", 2U},
        {MAIN("1") OVER("f2", "Y", "0", BOX("11.45", "3", "12", "3.71")), "next zones: beyond the upper side", 1U},
        {MAIN("1") OVER("f2", "Y", "0", BOX("11.45", "7.28", "12", "8")), "next zones: near the lower side", 2U},
        {MAIN("1") OVER("f2", "Y", "0", BOX("11.45", "7.29", "12", "8")), "next zones: beyond the lower side", 1U},
        {MAIN("1") ZONE("f2", "Y", FRONT, "0.9", BOX("12.68", "5", "13", "6"), ""), "next zones: the clearance of the zone", 2U},
        {MAIN("1") OVER("f2", "HV", "0", BOX("12.78", "5", "13", "6")), "next zones: the clearance of the net", 2U},
        /* Two zones of B, one beside the other. Both change, and one can take copper of the other. */
        {OVER("f2", "B", "1", FAR) OVER("f3", "B", "1", AT_FAR), "next zones: two zones of the routed net at one place", 1U},
        /* Y is beside Z, and X beside Y. */
        {MAIN("2") OVER("f3", "X", "0", BOX("12.5", "5", "15", "6")) OVER("f2", "Y", "1", BOX("11.45", "5", "13", "6")),
         "next zones: the third zone", 3U},
        /* Another zone of Z is far away. It can lose its connection, and then X can change. */
        {MAIN("1") OVER("f2", "Z", "1", FAR) OVER("f3", "X", "0", AT_FAR), "next zones: two zones of a net", 2U},
        {MAIN("1") OVER("f2", "X", "1", FAR) OVER("f3", "Y", "0", AT_FAR), "next zones: nothing changes far away", 1U},
        /* The zone of B can get a connection, and then it takes the place of X. */
        {OVER("f2", "B", "1", FAR) OVER("f3", "X", "0", AT_FAR), "next zones: a zone of the routed net", 1U},
        {OVER("f2", "B", "1", FAR) OVER("f3", "B", "1", BOX("15", "9", "17", "10")), "next zones: two zones of the routed net", 0U},
        /* No copper of the call is at M. */
        {" (via (at 4 8) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"V\") (uuid \"" UUID("e1") "\"))"
         OVER("f1", "M", "1", BOX("3", "7", "5", "9")) OVER("f2", "N", "0", BOX("4.5", "7", "6", "9")),
         "next zones: a via that stays", 0U},
        /* A rule area does not change, and KiCad makes a teardrop from its own track. */
        {" (zone (net \"\") (layers \"F.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5) (priority 1) (connect_pads (clearance 0))"
         " (min_thickness 0.25) (keepout (tracks allowed) (vias allowed) (pads allowed) (copperpour not_allowed)"
         " (footprints allowed)) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon " BOX("9", "5", "11", "6") "))"
         OVER("f2", "Y", "0", BOX("11.45", "5", "13", "6")), "next zones: a rule area", 0U},
        {MAIN("1") " (zone (net \"Y\") (layer \"F.Cu\") (uuid \"" UUID("f2") "\") (hatch edge 0.5) (attr (teardrop (type padvia)))"
         " (connect_pads yes (clearance 0)) (min_thickness 0.1) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
         " (polygon " BOX("11.45", "5", "13", "6") "))", "next zones: a teardrop", 1U},
        {" (zone (net \"B\") (layer \"F.Cu\") (uuid \"" UUID("f2") "\") (hatch edge 0.5) (attr (teardrop (type padvia)))"
         " (connect_pads yes (clearance 0)) (min_thickness 0.1) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
         " (polygon " FAR "))" OVER("f3", "X", "0", AT_FAR), "next zones: a teardrop of the routed net", 0U},
        {OVER("f2", "", "1", BOX("9", "5", "11", "6")) OVER("f3", "X", "0", BOX("11.45", "5", "13", "6")),
         "next zones: a zone without a net", 1U}
    };
    for (size_t i = 0U; i < sizeof zones / sizeof zones[0]; ++i) {
        check(start_board(PADS("RB", "B", "10 3", "10 13")) && add_text(zones[i].text), zones[i].label);
        tasks[0] = front_task("B");
        check(run_tasks(1U) && plan.work.copper_count == 1U && plan.cut_count == zones[i].count
              && (tasks[0].answer.state == CP_ROUTE_NET_COMPLETE) == !plan.cut[tasks[0].net.net], zones[i].label);
    }
}

/* M has the place of an own track or via that goes away, and N is beside it with a lower priority. So N can lose
 * copper, although no new copper is near it. */
static void test_removed(void)
{
    static const char body[] = PADS("RB", "B", "10 4", "10 12")
        PART("0 0", "(pad \"1\" smd rect (at 5 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))"
             "(pad \"2\" smd rect (at 15 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))")
        TRACK("10 0.6", "10 15.4", "0.15", "B.Cu", "W", UUID("01"))
        TRACK("8.6 0.6", "8.6 15.4", "0.15", "F.Cu", "W", UUID("02")) TRACK("11.4 0.6", "11.4 15.4", "0.15", "F.Cu", "W", UUID("03"));
    static const char zones[] = OVER("f1", "M", "1", BOX("7", "7.6", "7.5", "8.4")) OVER("f2", "N", "0", BOX("7", "9.45", "7.5", "9.9"));
    char text[1024];
    check(start_board(CROSS) && route_own("A") && add_text(zones), "removed: the zones");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].moved == 1U && plan.cut[cp_board_net_find(&board_index, "N")]
          && plan.cut[cp_board_net_find(&board_index, "M")] && plan.cut_count == 2U, "removed: a track");
    /* A zone of A is 0.3 from the own track of A. The track does not touch it, so A moves. */
    check(start_board(CROSS) && route_own("A") && add_text(ZONE("f1", "A", FRONT, "0.2", BOX("7", "8.425", "7.5", "9"), "")), "removed: a zone of the net");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].moved == 1U && plan.cut[cp_board_net_find(&board_index, "A")], "removed: a zone of the net");
    /* Each of the two vias, with a zone of M on it, or a zone of A beside it. */
    for (uint32_t k = 0U; k < 4U; ++k) {
        const uint32_t i = k % 2U;
        const char *net = k < 2U ? "M" : "A";
        if (!start_board(body)) {
            return;
        }
        tasks[0] = any_task("A");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && apply_plan() && board_index.counts.vias == 2U, "removed: the first net");
        const double x = board_index.vias[i].position.x / 1e6;
        const double y = board_index.vias[i].position.y / 1e6 + (k < 2U ? 0.0 : 0.85);
        (void)snprintf(text, sizeof text, " (zone (net \"%s\") (layer \"In1.Cu\") (uuid \"" UUID("f1") "\")"
            " (hatch edge 0.5) (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5)"
            " (thermal_bridge_width 0.5)) (polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))",
            net, x - 0.1, y - 0.1, x + 0.1, y - 0.1, x, y + 0.1);
        check(add_text(text), "removed: the zone on an inner layer");
        tasks[0] = front_task("B");
        check(run_tasks(1U) && tasks[0].moved == 1U && plan.cut[cp_board_net_find(&board_index, net)], "removed: a via");
    }
}

/* The pads of B have a diameter of 2.4 mm, and KiCad removed their copper on the front. The new track brings it
 * back. So a zone beside the pad loses copper. The rule uses all layers of each pad and via of the net, and the
 * margin of 1.285 from the edge of the copper at 11.2. */
static void test_rings(void)
{
#define WIDE(name, at) "(pad \"" name "\" thru_hole circle (at " at ") (size 2.4 2.4) (drill 0.8)" \
    " (remove_unused_layers yes) (keep_end_layers no) (layers \"*.Cu\") (net \"B\"))"
#define WIDE_VIA "(via (at 10 8) (size 2.4) (drill 0.8) (layers \"F.Cu\" \"B.Cu\") (remove_unused_layers yes)" \
    " (keep_end_layers no) (net \"B\") (uuid \"" UUID("e1") "\"))"
    static const struct {
        const char *text;
        const char *label;
        uint32_t count;
    } zones[] = {
        {ZONE("f1", "Z", FRONT, "0.2", BOX("12.48", "2.5", "13", "3.5"), ""), "rings: near the pad", 1U},
        {ZONE("f1", "Z", FRONT, "0.2", BOX("12.49", "2.5", "13", "3.5"), ""), "rings: beyond the pad", 0U},
        {ZONE("f1", "Z", BACK, "0.2", BOX("12.48", "2.5", "13", "3.5"), ""), "rings: another layer", 1U},
        {WIDE_VIA ZONE("f1", "Z", FRONT, "0.2", BOX("12.48", "7.5", "13", "8.5"), ""), "rings: near a via", 1U},
        {WIDE_VIA ZONE("f1", "Z", FRONT, "0.2", BOX("12.49", "7.5", "13", "8.5"), ""), "rings: beyond a via", 0U}
    };
    for (size_t i = 0U; i < sizeof zones / sizeof zones[0]; ++i) {
        check(start_board(PART("0 0", WIDE("1", "10 3") WIDE("2", "10 13"))) && add_text(zones[i].text), zones[i].label);
        tasks[0] = front_task("B");
        check(run_tasks(1U) && plan.work.copper_count > 0U && plan.cut_count == zones[i].count, zones[i].label);
    }
    /* KiCad keeps the copper on the outer layers. On an inner layer it can come back. */
    for (uint32_t i = 0U; i < 2U; ++i) {
        static const char *const keeps[] = {
            PART("0 0", "(pad \"1\" thru_hole circle (at 10 3) (size 2.4 2.4) (drill 0.8) (remove_unused_layers yes)"
                 " (keep_end_layers yes) (layers \"*.Cu\") (net \"B\"))" SMD("2", "10 13", "1 1", "B")),
            PADS("RB", "B", "10 3", "10 13") "(via (at 10 3) (size 2.4) (drill 0.8) (layers \"F.Cu\" \"B.Cu\") (remove_unused_layers yes)"
            " (keep_end_layers yes) (net \"B\") (uuid \"" UUID("e1") "\"))"};
        check(start_board(keeps[i]) && add_text(ZONE("f1", "Z", "\"In1.Cu\"", "0.2", BOX("11.46", "2.5", "12", "3.5"), "")), "rings: keep the ends");
        tasks[0] = front_task("B");
        check(run_tasks(1U) && plan.work.copper_count > 0U && plan.cut_count == 1U, "rings: keep the ends");
    }
    /* The new track does not touch this via of B. Its copper counts all the same. */
    uint32_t pads[2] = {0U, 1U};
    check(start_board(PART("0 0", WIDE("1", "10 3") WIDE("2", "10 13")))
          && add_text("(via (at 4 8) (size 2.4) (drill 0.8) (layers \"F.Cu\" \"B.Cu\") (remove_unused_layers yes)"
                      " (keep_end_layers no) (net \"B\") (uuid \"" UUID("e1") "\"))"
                      ZONE("f1", "Z", FRONT, "0.2", BOX("5.3", "7", "6", "9"), "")), "rings: a far via");
    tasks[0] = front_task("B");
    tasks[0].net.pads = pads;
    tasks[0].net.pad_count = 2U;
    check(run_tasks(1U) && plan.work.copper_count > 0U && plan.cut_count == 1U, "rings: a far via");
    /* B goes from (4, 13) to (16, 13), away from the pad of Z at (10, 3). The zone of Z changes at the track, and
     * then the copper of this pad. Y is beside it, and its zone has the higher priority. */
    check(start_board(PADS("RB", "B", "4 13", "16 13") PART("0 0", "(pad \"1\" thru_hole circle (at 10 3) (size 2.4 2.4)"
              " (drill 0.8) (remove_unused_layers yes) (keep_end_layers no) (layers \"*.Cu\") (net \"Z\"))"))
          && add_text(ZONE("f1", "Z", FRONT, "0.2", BOX("9", "12", "11", "14"), "")
                      OVER("f2", "Y", "1", BOX("11.9", "2.5", "13", "3.5"))), "rings: the next net");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && plan.cut_count == 2U && plan.cut[cp_board_net_find(&board_index, "Y")], "rings: a pad of a zone that changes");
}

static bool is_by_zones(const CpRouteBoardAnswer *answer)
{
    return answer->state == CP_ROUTE_NOT_CHECKED && answer->doubt == CP_ROUTE_DOUBT_ZONES;
}

/* H cuts the zone of A from the pad of A at (15, 8). All copper of A is connected without the zone, and A is not
 * complete: as a net of the same call, as a moved net, and as a net that the call does not route. */
static void test_complete_nets(void)
{
#define H_PADS "(footprint \"T:P\" (layer \"F.Cu\") (at 0 0) (property \"Reference\" \"RH\" (at 0 0)" \
    " (layer \"F.SilkS\"))" SMD("1", "13.3 6.9", "0.6 0.6", "H") SMD("2", "19.2 6.9", "0.6 0.6", "H") ")"
#define A_ZONE ZONE("f1", "A", FRONT, "0.2", BOX("14.2", "4.5", "18.5", "7.7"), "")
    static const char *const orders[][2] = {{"H", "B"}, {"B", "H"}};
    CpRouteBoardAnswer answer = {0};
    check(start_board(CROSS H_PADS) && add_text(A_ZONE), "complete nets: the board");
    CpRouteBoardNet net = net_named("A");
    tasks[0] = front_task("A");
    tasks[1] = front_task("H");
    check(run_tasks(2U) && tasks[1].answer.state == CP_ROUTE_NET_COMPLETE && plan.cut[net.net]
          && is_by_zones(&tasks[0].answer) && tasks[0].answer.missing == 0U && tasks[0].answer.by_zones == 0U
          && tasks[0].limit == CP_ROUTE_LIMIT_NONE, "complete nets: an earlier net of the call");
    /* A is open, and stays open. */
    tasks[0] = front_task("H");
    check(run_tasks(1U) && plan.cut[net.net], "complete nets: an open net");
    answer = cp_route_board_answer(&plan.work, &net);
    check(answer.state == CP_ROUTE_NET_OPEN, "complete nets: an open net stays open");
    check(start_board(CROSS H_PADS) && route_own("A") && add_text(A_ZONE), "complete nets: the first net");
    net = net_named("A");
    tasks[0] = front_task("H");
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && plan.moved_count == 0U, "complete nets: only H");
    answer = cp_route_board_answer(&plan.work, &net);
    check(is_by_zones(&answer), "complete nets: a net that is not routed");
    for (size_t i = 0U; i < 2U; ++i) {
        tasks[0] = front_task(orders[i][0]);
        tasks[1] = front_task(orders[i][1]);
        check(run_tasks(2U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE
              && tasks[1].answer.state == CP_ROUTE_NET_COMPLETE && plan.moved[net.net] && plan.cut[net.net],
              "complete nets: a move");
        answer = cp_route_board_answer(&plan.work, &net);
        check(is_by_zones(&answer), "complete nets: a moved net");
    }
    /* Only the two named pads of A are connected. */
    check(start_board(CROSS H_PADS PADS("RE", "A", "2 2", "2 14")) && add_text(A_ZONE), "complete nets: more pads");
    uint32_t pads[2] = {0U, 1U};
    tasks[0] = front_task("A");
    tasks[0].net.pads = pads;
    tasks[0].net.pad_count = 2U;
    tasks[1] = front_task("H");
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_JOINED, "complete nets: the named pads");
    check(run_tasks(2U) && is_by_zones(&tasks[0].answer), "complete nets: the named pads with a cut zone");
}

/* The search has no work. The net is connected already, so this is no limit for it, also with a doubt. A net that only
 * a zone connects keeps the limit. */
static void test_whole_nets(void)
{
    static const char joined[] = PADS("RB", "B", "10 3", "10 13") TRACK("10 3", "10 13", "0.25", "F.Cu", "B", UUID("e1"));
    static const char filled[] = ZONE("f1", "B", FRONT, "0.2", BOX("9", "2", "11", "14"), FILL("F.Cu", BOX("9", "2", "11", "14")));
    plan_options.work_limit = 1U;
    for (uint32_t i = 0U; i < 3U; ++i) {
        rules.custom = i == 1U ? CP_DSN_CUSTOM_NOT_USED : CP_DSN_CUSTOM_NONE;
        check(start_board(i < 2U ? joined : PADS("RB", "B", "10 3", "10 13")) && (i < 2U || add_text(filled)), "whole nets: the board");
        tasks[0] = front_task("B");
        check(run_tasks(1U) && tasks[0].answer.missing == 0U && tasks[0].answer.by_zones == (i < 2U ? 0U : 1U)
              && (tasks[0].answer.state == CP_ROUTE_NET_COMPLETE) == (i == 0U)
              && tasks[0].limit == (i < 2U ? CP_ROUTE_LIMIT_NONE : CP_ROUTE_LIMIT_SEARCH), "whole nets: the limit");
    }
    plan_options.work_limit = 0U;
    read_project();
}

/* The board of the review: C grows where A goes away, and cuts D. */
static void test_growth(void)
{
    static const char more[] = PART("0 0", SMD("1", "12.3 5.2", "0.6 0.6", "C") SMD("2", "10.7 9.5", "0.6 0.6", "D")
                                    SMD("3", "14.2 9.5", "0.6 0.6", "D"))
        OVER("f1", "C", "5", BOX("11.2", "4.6", "13.6", "9.9")) OVER("f2", "D", "0", BOX("10.7", "8.7", "14.4", "9.9"));
    check(start_board(CROSS) && route_own("A") && add_text(more), "growth: the board");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].moved == 1U && plan.cut[cp_board_net_find(&board_index, "D")], "growth: D is named");
}

/* Three boards of a review. In KiCad 10.0.9, each zone has copper at a pad before the call, and no copper after it. */
static void test_lost_zones(void)
{
#define RING(name, at, more) "(pad \"" name "\" thru_hole circle (at " at ") (size 2.4 2.4) (drill 0.8)" \
    " (remove_unused_layers yes) (keep_end_layers no) (layers \"*.Cu\") (net \"B\") " more ")"
#define SMALL(net, connect, clearance, width, outline) " (zone (net \"" net "\") (layer \"F.Cu\") (uuid \"" UUID("f1") \
    "\") (hatch edge 0.5) (connect_pads " connect "(clearance " clearance ")) (min_thickness " width ")" \
    " (fill yes (thermal_gap 0.2) (thermal_bridge_width 0.5)) (polygon " outline "))"
    char text[1024];
    /* The copper of the pad comes back with the clearance of the pad. */
    check(start_board(PART("0 0", RING("1", "10 3", "(clearance 1)") RING("2", "10 13", "(clearance 1)"))
                      PART("0 0", SMD("1", "12.75 3", "0.6 0.6", "Z") SMD("2", "16 3", "0.6 0.6", "Z"))
                      TRACK("12.75 3", "16 3", "0.25", "F.Cu", "Z", UUID("e1")))
          && add_text(SMALL("Z", "yes ", "0.2", "0.35", BOX("11.6", "2.6", "12.5", "3.4"))), "lost zones: the clearance of a pad");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && is_cut("Z"), "lost zones: the clearance of a pad");
    /* The copper that comes back cuts a zone of its own net. */
    check(start_board(PART("0 0", RING("1", "10 3", "") RING("2", "10 13", "") SMD("3", "11.95 3", "0.5 0.5", "B")
                                      SMD("4", "16 3", "0.6 0.6", "B")))
          && add_text(SMALL("B", "", "0.2", "0.4", BOX("11.05", "2.7", "11.75", "3.3"))), "lost zones: the same net");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].answer.missing == 0U && is_cut("B"), "lost zones: the same net");
    /* KiCad makes the circle around a via with lines outside of it. The zone is 0.31 mm wide, at 22.5 degrees. */
    for (uint32_t i = 0U; i < 2U; ++i) {
        static const char body[] = PART("6 8", SMD("1", "0 0", "1 1", "B")
            "(pad \"2\" smd rect (at 8 0) (size 1 1) (layers \"B.Cu\") (net \"B\"))");
        rules.minimums.max_error = 100000;
        check(start_board(body), "lost zones: a via");
        tasks[0] = any_task("B");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && apply_plan() && board_index.counts.vias == 1U, "lost zones: a via");
        const double c = 0.9238795325;
        const double s = i == 0U ? -0.3826834324 : 0.3826834324;
        const double x = board_index.vias[0].position.x / 1e6;
        const double y = board_index.vias[0].position.y / 1e6;
        (void)snprintf(text, sizeof text, " (zone (net \"Z\") (layer \"In1.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5)"
            " (connect_pads yes (clearance 1)) (min_thickness 0.299) (fill yes (thermal_gap 0.2) (thermal_bridge_width 0.5))"
            " (polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))",
            x + 1.43 * c - 0.4 * s, y + 1.43 * s + 0.4 * c, x + 1.43 * c + 0.4 * s, y + 1.43 * s - 0.4 * c,
            x + 1.74 * c + 0.4 * s, y + 1.74 * s - 0.4 * c, x + 1.74 * c - 0.4 * s, y + 1.74 * s + 0.4 * c);
        check(start_board(body) && add_text(text), "lost zones: a via");
        tasks[0] = any_task("B");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && is_cut("Z"), "lost zones: the error of a curve");
    }
    read_project();
}

/* The net of the task has the clearance of 1 mm. The left edge of its track is at 9.75. */
static void test_own_clearance(void)
{
    static const char *const zones[] = {ZONE("f1", "Z", FRONT, "0.2", BOX("5", "5", "7.97", "6"), ""),
                                        ZONE("f1", "Z", FRONT, "0.2", BOX("5", "5", "7.96", "6"), "")};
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
        /* The right edge of the zone is 1.28 or 1.29 from the copper of the via. The margin is 1.285. */
        const double gap = kind == 0U ? 1.28 : 1.29;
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

/* Each value in the margin. The left edge of the track is at 9.875, and the margin is the sum in test_cuts with one
 * other value. */
static void test_margin(void)
{
#define VALUES(clearance, width, fill, outline) " (zone (net \"Z\") (layer \"F.Cu\") (uuid \"" UUID("f1") \
    "\") (hatch edge 0.5) (connect_pads (clearance " clearance ")) (min_thickness " width ") (fill yes " fill ") (polygon " outline "))"
#define THERMAL(gap) "(thermal_gap " gap ") (thermal_bridge_width 0.5)"
#define LEFT(right) BOX("5", "5", right, "6")
/* A pad that is far away. */
#define AWAY(more) PART("0 0", "(pad \"1\" smd rect (at 18 14) (size 1 1) (layers \"F.Cu\") (net \"P\") " more ")")
    static const struct {
        const char *text;
        const char *label;
        int32_t margin;
        /* 0.005 or more. */
        int32_t curve;
    } rows[] = {
        {VALUES("0.2", "0.25", THERMAL("0.5"), LEFT("8.5")), "margin: usual", 1285000, 5000},
        {VALUES("0.2", "0.25", THERMAL("0.1"), LEFT("8.5")), "margin: the clearance of a hole", 1035000, 5000},
        {VALUES("0.3", "0.25", THERMAL("0.1"), LEFT("8.5")), "margin: the clearance of a zone", 1085000, 5000},
        {VALUES("0.2", "0.4", THERMAL("0.1"), LEFT("8.5")), "margin: the minimum width", 1185000, 5000},
        {VALUES("0.2", "0.25", THERMAL("0.1"), LEFT("8.5")), "margin: the curve error", 1320000, 100000},
        {VALUES("0.2", "0.25", "(thermal_bridge_width 0.5)", LEFT("8.5")), "margin: no thermal gap in the file", 1285000, 5000},
        {VALUES("0.2", "0.25", "(thermal_gap 0.1)", LEFT("8.5")), "margin: no thermal width in the file", 1035000, 5000},
        {VALUES("0.2", "0.25", "(thermal_gap 0.1) (thermal_bridge_width 0.9)", LEFT("8.5")), "margin: the thermal width", 1435000, 5000},
        {VALUES("0.2", "0.25", "(thermal_gap 0.1) (thermal_bridge_width 0.3)", LEFT("8.5")), "margin: a small thermal width", 835000, 5000},
        {VALUES("0.2", "0.25", THERMAL("0.1"), LEFT("8.5")) AWAY("(thermal_bridge_width 0.8)"), "margin: the thermal width of a pad", 1335000, 5000},
        {VALUES("0.2", "0.8", THERMAL("0.1"), LEFT("8.5")) ZONE("f2", "Y", BACK, "0.2", BOX("1", "1", "2", "2"), ""),
         "margin: the minimum width of the first zone", 1835000, 5000},
        {ZONE("f2", "Y", BACK, "0.2", BOX("1", "1", "2", "2"), "") VALUES("0.2", "0.8", THERMAL("0.1"), LEFT("8.5")),
         "margin: the minimum width of the last zone", 1835000, 5000},
        {VALUES("0.2", "0.25", "(smoothing fillet) (radius 0.3)", LEFT("8.5")), "margin: a radius and no thermal gap", 1885000, 5000},
        {VALUES("0.2", "0.25", THERMAL("0.1") " (smoothing fillet) (radius 0.3)", LEFT("8.5")), "margin: the radius of the corners", 1635000, 5000},
        {VALUES("0.2", "0.25", THERMAL("0.1"), LEFT("8.5")) AWAY("(clearance 0.9)"), "margin: the clearance of a pad", 1685000, 5000},
        {VALUES("0.2", "0.25", THERMAL("0.1"), LEFT("8.5")) "(footprint \"T:P\" (layer \"F.Cu\") (at 0 0) (clearance 0.8) " SMD("1", "18 14", "1 1", "P") ")",
         "margin: the clearance of a footprint", 1585000, 5000},
        {VALUES("0.2", "0.25", THERMAL("0.1"), LEFT("8.5")) AWAY("(thermal_gap 0.7)"), "margin: the thermal gap of a pad", 1485000, 5000},
        {VALUES("0.2", "0.25", THERMAL("0.1"), LEFT("8.5")) PART("0 0", "(pad \"1\" thru_hole circle (at 18 14) (size 1 1) (drill 0.5)"
         " (layers \"*.Cu\") (net \"P\") (thermal_gap 0.7) (padstack (mode front_inner_back) (layer \"Inner\" (shape circle) (size 1 1)"
         " (thermal_gap 0.3)) (layer \"B.Cu\" (shape circle) (size 1 1))))"), "margin: the largest thermal gap of a pad", 1485000, 5000},
        {VALUES("0.2", "0.25", THERMAL("0.1"), LEFT("8.5")) PADS("RH", "HV", "17 2", "17 14"), "margin: the clearance of a net", 1785000, 5000},
        {VALUES("0.2", "0.25", THERMAL("yes"), LEFT("8.5")), "margin: a value that is not a length", -1, 5000},
        {VALUES("0.2", "0.25", THERMAL("1100"), LEFT("8.5")), "margin: more than the limit", -1, 5000},
        {VALUES("0.2", "0.25", THERMAL("999.215"), LEFT("8.5")), "margin: at the limit", 1000000000, 5000}
    };
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        rules.minimums.max_error = rows[i].curve;
        check(start_board(PADS("RB", "B", "10 3", "10 13")) && add_text(rows[i].text), rows[i].label);
        tasks[0] = front_task("B");
        check(run_tasks(1U) && plan.margin == rows[i].margin, rows[i].label);
        check(plan.cut[cp_board_net_find(&board_index, "Z")] == (rows[i].margin < 0 || rows[i].margin > 1375000), rows[i].label);
    }
    /* The class Default has the largest clearance, and no net of the board has this class. Copper without a net does. */
    static const char project[] = "{\"board\":{\"design_settings\":{\"rules\":{\"min_hole_clearance\":0.25}}},\"net_settings\":{"
        "\"meta\":{\"version\":5},\"classes\":[{\"name\":\"Default\",\"clearance\":1.5,\"track_width\":0.25,\"via_diameter\":0.8,"
        "\"via_drill\":0.4,\"priority\":2147483647},{\"name\":\"B\",\"clearance\":0.2,\"track_width\":0.25,\"via_diameter\":0.8,"
        "\"via_drill\":0.4,\"priority\":0}],\"netclass_patterns\":[{\"netclass\":\"B\",\"pattern\":\"B\"}]}}";
    check(cp_dsn_rules_read(&rules, project, sizeof project - 1U, &error), "margin: the project");
    cp_dsn_rules_custom(&rules, NULL, 0U);
    check(start_board(PADS("RB", "B", "10 3", "10 13")) && add_text(ZONE("f1", "B", FRONT, "0.2", BOX("5", "5", "6", "6"), "")),
          "margin: the class Default");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && plan.margin == 2285000, "margin: the class Default");
    read_project();
}

/* Custom rules can have each distance. So each zone on a layer with new copper is in the list, also with the
 * usual answer for such rules. */
static void test_custom_rules(void)
{
    static const char zones[] = ZONE("f1", "Z", FRONT, "0.2", BOX("1", "5", "2", "6"), "")
        ZONE("f2", "Y", BACK, "0.2", BOX("1", "5", "2", "6"), "") ZONE("f3", "B", FRONT, "0.2", BOX("1", "9", "2", "10"), "");
    static const CpDsnCustomRules kinds[] = {CP_DSN_CUSTOM_UNKNOWN, CP_DSN_CUSTOM_NOT_USED, CP_DSN_CUSTOM_NONE};
    for (size_t i = 0U; i < 3U; ++i) {
        rules.custom = kinds[i];
        check(start_board(PADS("RB", "B", "10 3", "10 13")) && add_text(zones), "custom rules: the board");
        tasks[0] = front_task("B");
        const bool none = (bool)(kinds[i] == CP_DSN_CUSTOM_NONE);
        check(run_tasks(1U) && plan.work.copper_count == 1U && plan.cut[cp_board_net_find(&board_index, "Z")] == !none
              && plan.cut[tasks[0].net.net] == !none && !plan.cut[cp_board_net_find(&board_index, "Y")], "custom rules: the zones");
        check(tasks[0].answer.state == (none ? CP_ROUTE_NET_COMPLETE : CP_ROUTE_NOT_CHECKED)
              && tasks[0].answer.doubt == (none ? CP_ROUTE_DOUBT_NONE : CP_ROUTE_DOUBT_RULES), "custom rules: the answer");
        const CpRouteBoardNet net = net_named("B");
        plan.work.nets[net.net].cut = true;
        check(cp_route_board_answer(&plan.work, &net).doubt == (none ? CP_ROUTE_DOUBT_ZONES : CP_ROUTE_DOUBT_RULES),
              "custom rules: the first doubt stays");
        /* A rule can have a distance for copper of one net. */
        check(start_board(PADS("RB", "B", "10 3", "10 13")) && add_text(ZONE("f3", "B", FRONT, "0.2", BOX("1", "9", "2", "10"), "")),
              "custom rules: the same net");
        tasks[0] = front_task("B");
        check(run_tasks(1U) && plan.cut[tasks[0].net.net] == !none, "custom rules: the same net");
        /* The zone on two layers changes, and then the one on the back. */
        check(start_board(PADS("RB", "B", "10 3", "10 13")) && add_text(ZONE("f1", "Z", FRONT " " BACK, "0.2", BOX("1", "5", "2", "6"), "")
                                                                        ZONE("f2", "Y", BACK, "0.2", BOX("17", "5", "18", "6"), "")),
              "custom rules: a second layer");
        tasks[0] = front_task("B");
        check(run_tasks(1U) && plan.cut[cp_board_net_find(&board_index, "Y")] == !none, "custom rules: a second layer");
    }
    read_project();
}

/* B comes from the front to the back with a new via. A new track of B does not cut a zone of B, and a new via does. */
static void test_own_zone(void)
{
    static const char body[] = PART("5 8", SMD("1", "0 0", "1 1", "B")
        "(pad \"2\" smd rect (at 10 0) (size 1 1) (layers \"B.Cu\") (net \"B\"))");
    static const char *const layers[] = {"\"In1.Cu\"", FRONT};
    for (uint32_t i = 0U; i < 2U; ++i) {
        char text[512];
        (void)snprintf(text, sizeof text, " (zone (net \"B\") (layers %s) (uuid \"" UUID("f1") "\") (hatch edge 0.5)"
            " (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (mode hatch) (thermal_gap 0.5) (thermal_bridge_width 0.5))"
            " (polygon " BOX("1", "1", "19", "15") "))", layers[i]);
        check(start_board(i == 0U ? body : PADS("RB", "B", "10 3", "10 13")) && add_text(text), "own zone: the board");
        tasks[0] = i == 0U ? any_task("B") : front_task("B");
        tasks[0].net.layers = i == 0U ? 9U : 1U;
        check(run_tasks(1U) && tasks[0].answer.missing == 0U && plan.cut[tasks[0].net.net] == (i == 0U)
              && (tasks[0].answer.state == CP_ROUTE_NET_COMPLETE) == (i == 1U), "own zone: the answer");
    }
}

void test_move_cuts(void)
{
    outline_corner = "20 16";
    test_vias();
    test_cuts();
    test_own_clearance();
    test_other_cuts();
    test_next_zones();
    test_rings();
    test_margin();
    test_custom_rules();
    test_own_zone();
    outline_corner = NULL;
}

/* The answers of the nets whose zone can lose copper. */
void test_move_answers(void)
{
    outline_corner = "20 16";
    test_complete_nets();
    test_removed();
    test_growth();
    test_whole_nets();
    test_lost_zones();
    test_corners();
    test_curves();
    test_curved_zone();
    test_hatch_ring();
    test_double_outline();
    test_steps();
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
