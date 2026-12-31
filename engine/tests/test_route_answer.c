#include "route_board_testing.h"

/* The check of the new copper together with the board, and the answer for each net. In case of doubt,
 * no answer is a pass. */

static CpRouteBoardAnswer answer_of(const char *name)
{
    const CpRouteBoardNet net = net_named(name);
    return cp_route_board_answer(&work, &net);
}

static bool is_answer(CpRouteBoardAnswer answer, CpRouteNetState state, CpRouteDoubt doubt, // NOLINT(bugprone-easily-swappable-parameters)
                      uint32_t missing)
{
    return (bool)(answer.state == state && answer.doubt == doubt && answer.missing == missing);
}

static bool is_unknown(CpRouteBoardAnswer answer, CpRouteDoubt doubt)
{
    return is_answer(answer, CP_ROUTE_NOT_CHECKED, doubt, CP_BOARD_NONE);
}

static bool is_complete(const char *name)
{
    return is_answer(answer_of(name), CP_ROUTE_NET_COMPLETE, CP_ROUTE_DOUBT_NONE, 0U);
}

/* Without a successful check, there are no edits. */
static bool has_no_edits(void)
{
    CpRouteBoardEdits edits = {0};
    cp_error_clear(&error);
    return (bool)(!cp_route_board_edits(&work, &edits, &error)
                  && cp_text_is(error.reason, "not_checked"));
}

/* Put this copper on the board, as if the router had made it for the net. */
static void put_copper(const char *name, const CpRouteTrack *new_tracks, uint32_t track_count, // NOLINT(bugprone-easily-swappable-parameters)
                       const CpRouteVia *new_vias, uint32_t via_count)
{
    const CpRouteBoardNet net = net_named(name);
    CpRouteResult made = {0};
    for (uint32_t i = 0U; i < track_count; ++i) {
        tracks[i] = new_tracks[i];
    }
    for (uint32_t i = 0U; i < via_count; ++i) {
        vias[i] = new_vias[i];
    }
    made.tracks = tracks;
    made.vias = vias;
    made.partial_track = track_count;
    made.partial_via = via_count;
    check(cp_route_board_net(&work, &net, &error) && cp_route_board_keep(&work, &made, &error),
          "put: the copper is on the board");
}

/* ---- Without a check -------------------------------------------------------- */

static void test_not_checked(void)
{
    static const CpRouteBoardAnswer nothing = {0};
    static const char body[] = PAIR
        PART("20 25", SMD("1", "-10 0", "1 1", "B") SMD("2", "10 0", "1 1", "B"));
    check(nothing.state == CP_ROUTE_NOT_CHECKED && nothing.doubt == CP_ROUTE_DOUBT_NO_CHECK,
          "not checked: a structure of zeros");
    if (!open_board(body)) {
        return;
    }
    check(run_net("A") == CP_ROUTE_COMPLETE && is_unknown(answer_of("A"), CP_ROUTE_DOUBT_NO_CHECK)
          && has_no_edits(), "not checked: the router is ready");
    check(check_all() && is_complete("A") && is_answer(answer_of("B"), CP_ROUTE_NET_OPEN,
                                                       CP_ROUTE_DOUBT_NONE, 1U),
          "not checked: after the check");
    check(run_net("B") == CP_ROUTE_COMPLETE && is_unknown(answer_of("A"), CP_ROUTE_DOUBT_NO_CHECK)
          && has_no_edits(), "not checked: after a new net");
    check(check_all() && is_complete("A") && is_complete("B"), "not checked: both nets");
    cp_route_board_remove(&work, cp_board_net_find(&board_index, "A"));
    check(is_unknown(answer_of("B"), CP_ROUTE_DOUBT_NO_CHECK) && has_no_edits(),
          "not checked: after a change");
    check(check_all() && is_complete("B") && answer_of("A").state == CP_ROUTE_NET_OPEN,
          "not checked: the other net");
}

/* A check that cannot examine everything gives no answer. */
static void test_no_space_for_check(void)
{
    const CpRouteMemory little = {scratch.bytes, 256U};
    if (!open_board(PAIR)) {
        return;
    }
    check(run_net("A") == CP_ROUTE_COMPLETE && check_all() && is_complete("A"), "space: complete");
    cp_error_clear(&error);
    check(!cp_route_board_check(&work, &little, &error)
          && cp_text_is(error.reason, "limit_exceeded")
          && is_unknown(answer_of("A"), CP_ROUTE_DOUBT_NO_CHECK) && has_no_edits(),
          "space: no memory for the check");
}

/* ---- Nets that nobody examined ------------------------------------------------ */

/* A net that the router does not get has an unknown number of missing connections, and not 0. */
static void test_refused_nets(void)
{
    static const char body[] = PAIR
        "(gr_line (start 5 5) (end 8 5) (stroke (width 0.2) (type solid)) (layer \"F.Cu\")"
        " (net \"D\"))" PART("5 5", SMD("1", "0 0", "1 1", "D") SMD("2", "0 9", "1 1", "D"))
        PART("35 5", SMD("1", "0 0", "1 1", "E"))
        PART("35 10", SMD("1", "0 0", "1 1", "F"))
        "(via (at 35 20) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"F\")"
        " (remove_unused_layers yes) (uuid \"" UUID("03") "\"))"
        TRACK("34 25", "36 25", "0.25", "F.Cu", "T", UUID("01"));
    CpRouteBoardNet no_net = {0};
    if (!open_board(body)) {
        return;
    }
    no_net.net = board_index.net_count;
    check(run_net("D") == CP_ROUTE_REFUSED && cp_text_is(error.reason, "invalid_route_net")
          && result.missing == CP_BOARD_NONE && result.track_count == 0U, "refused: a drawn line");
    check(run_net("T") == CP_ROUTE_REFUSED && run(&no_net) == CP_ROUTE_REFUSED
          && result.missing == CP_BOARD_NONE, "refused: a net without a pad, and no net");
    check(run_net("E") == CP_ROUTE_COMPLETE && run_net("A") == CP_ROUTE_COMPLETE && check_all(),
          "refused: the other nets");
    check(is_unknown(answer_of("D"), CP_ROUTE_DOUBT_NET), "refused: a drawn line has no answer");
    check(is_unknown(answer_of("T"), CP_ROUTE_DOUBT_NET), "refused: no pad");
    check(is_unknown(answer_of("E"), CP_ROUTE_DOUBT_NET), "refused: one pad has no connection");
    check(is_unknown(answer_of("F"), CP_ROUTE_DOUBT_NET), "refused: one pad and a via");
    check(is_unknown(cp_route_board_answer(&work, &no_net), CP_ROUTE_DOUBT_NET),
          "refused: no net");
    check(is_complete("A"), "refused: the net of the router");
}

/* A net class with a tuning profile has a width for each layer. */
static void test_tuned_net(void)
{
    static const char project[] = "{\"net_settings\":{\"meta\":{\"version\":5},\"classes\":["
        "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.25,\"via_diameter\":0.8,"
        "\"via_drill\":0.4,\"priority\":2147483647},{\"name\":\"T\",\"clearance\":0.2,"
        "\"track_width\":0.25,\"via_diameter\":0.8,\"via_drill\":0.4,\"priority\":0,"
        "\"tuning_profile\":\"P\"}],\"netclass_patterns\":[{\"netclass\":\"T\","
        "\"pattern\":\"A\"}]}}";
    check(cp_dsn_rules_read(&rules, project, sizeof project - 1U, &error), "tuned: the project");
    cp_dsn_rules_custom(&rules, NULL, 0U);
    if (open_board(PAIR)) {
        check(run_net("A") == CP_ROUTE_REFUSED && cp_text_is(error.reason, "invalid_route_net")
              && check_all() && is_unknown(answer_of("A"), CP_ROUTE_DOUBT_NET),
              "tuned: the net is not for the router");
    }
    read_project();
}

/* ---- Missing connections -------------------------------------------------------- */

static void test_open_net(void)
{
    static const char body[] =
        PART("20 15", SMD("1", "-10 0", "1 1", "A") SMD("2", "-5 0", "1 1", "A")
                      SMD("3", "10 0", "1 1", "A"))
        TRACK("20 0.1", "20 29.9", "0.3", "F.Cu", "B", UUID("01"));
    CpRouteBoardNet net;
    if (!open_board(body)) {
        return;
    }
    net = net_named("A");
    net.no_vias = true;
    check(run(&net) == CP_ROUTE_PARTIAL && check_all()
          && is_answer(cp_route_board_answer(&work, &net), CP_ROUTE_NET_OPEN, CP_ROUTE_DOUBT_NONE,
                       1U), "open: one connection is missing");
}

/* The router looks only for ends that touch. The check needs a certain contact, as KiCad. */
static void test_small_contact(void)
{
    static const char body[] = PAIR
        TRACK("10 15", "20 15", "0.25", "F.Cu", "A", UUID("01"))
        TRACK("20 15.2499", "30 15", "0.25", "F.Cu", "A", UUID("02"));
    if (!open_board(body)) {
        return;
    }
    check(run_net("A") == CP_ROUTE_COMPLETE && result.connections == 0U && check_all()
          && is_answer(answer_of("A"), CP_ROUTE_NET_OPEN, CP_ROUTE_DOUBT_NONE, 1U),
          "contact: 100 nm is not a certain connection");
}

/* The pads of the request are connected, but another pad of the net is not. That is not a complete
 * net. */
static void test_joined_pads(void)
{
    static const char body[] =
        PART("20 15", SMD("1", "-10 0", "1 1", "A") SMD("2", "10 0", "1 1", "A")
                      SMD("3", "0 10", "1 1", "A") SMD("4", "0 -10", "1 1", "B"));
    static const uint32_t two[2] = {0U, 1U};
    static const uint32_t other[2] = {0U, 2U};
    static const uint32_t foreign[2] = {0U, 3U};
    CpRouteBoardNet net;
    if (!open_board(body)) {
        return;
    }
    net = net_named("A");
    net.pads = two;
    net.pad_count = 2U;
    check(run(&net) == CP_ROUTE_COMPLETE && check_all()
          && is_answer(cp_route_board_answer(&work, &net), CP_ROUTE_NET_JOINED,
                       CP_ROUTE_DOUBT_NONE, 1U), "joined: the two pads of the request");
    check(is_answer(answer_of("A"), CP_ROUTE_NET_OPEN, CP_ROUTE_DOUBT_NONE, 1U),
          "joined: the complete net is open");
    net.pads = other;
    check(cp_route_board_answer(&work, &net).state == CP_ROUTE_NET_OPEN, "joined: another pad");
    net.pads = foreign;
    check(cp_route_board_answer(&work, &net).state == CP_ROUTE_NET_OPEN, "joined: a foreign pad");
    net.pads = two;
    net.pad_count = 1U;
    check(cp_route_board_answer(&work, &net).state == CP_ROUTE_NET_OPEN, "joined: only one pad");
    check(run_net("A") == CP_ROUTE_COMPLETE && check_all() && is_complete("A"),
          "joined: all pads");
    net.pad_count = 2U;
    check(cp_route_board_answer(&work, &net).state == CP_ROUTE_NET_COMPLETE,
          "joined: the request is a part of a complete net");
    /* The first pad has copper on two layers and a hole for the others. */
    if (open_board(PART("20 15", "(pad \"1\" thru_hole circle (at -10 0) (size 2 2) (drill 0.8)"
                        " (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes)"
                        " (net \"A\"))" SMD("2", "0 0", "1 1", "A") SMD("3", "10 0", "1 1", "A")))) {
        static const uint32_t last[2] = {1U, 2U};
        net = net_named("A");
        net.pads = last;
        net.pad_count = 2U;
        check(run(&net) == CP_ROUTE_COMPLETE && check_all()
              && is_answer(cp_route_board_answer(&work, &net), CP_ROUTE_NET_JOINED,
                           CP_ROUTE_DOUBT_NONE, 1U), "joined: beside a pad with a hole");
        net.pads = two;
        check(cp_route_board_answer(&work, &net).state == CP_ROUTE_NET_OPEN,
              "joined: the pad with a hole is open");
    }
}

/* ---- Zones ----------------------------------------------------------------------- */

#define ZONE_FROM(net, layer, from, to) "(zone (net \"" net "\") (layer \"" layer "\") (uuid \"" \
    UUID("f1") "\") (hatch edge 0.5) (connect_pads (clearance 0.2)) (min_thickness 0.25)" \
    " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts (xy " from \
    " 10) (xy " to " 10) (xy " to " 20) (xy " from " 20))) (filled_polygon (layer \"" layer "\")" \
    " (pts (xy " from " 10) (xy " to " 10) (xy " to " 20) (xy " from " 20))))"

/* The filling in the file can be old, and a track can cut it. So a zone is no certain connection. */
static void test_zone_connection(void)
{
    static const char body[] = PART("20 15", SMD("1", "-10 0", "1 1", "A") SMD("2", "10 0", "1 1", "A")
                                             SMD("3", "18 0", "1 1", "A"))
        ZONE_FROM("A", "F.Cu", "5", "33")
        PART("20 25", SMD("1", "-10 0", "1 1", "B") SMD("2", "10 0", "1 1", "B"));
    static const uint32_t in_zone[2] = {0U, 1U};
    if (!open_board(body)) {
        return;
    }
    check(check_all() && answer_of("A").missing == 1U && answer_of("A").by_zones == 1U
          && answer_of("A").state == CP_ROUTE_NET_OPEN, "zone: one connection is missing");
    CpRouteBoardNet net = net_named("A");
    net.pads = in_zone;
    net.pad_count = 2U;
    check(cp_route_board_answer(&work, &net).state == CP_ROUTE_NET_OPEN,
          "zone: two pads that only the zone connects");
    check(run_net("A") == CP_ROUTE_COMPLETE && result.connections == 1U && check_all(),
          "zone: the third pad");
    const CpRouteBoardAnswer answer = answer_of("A");
    check(is_answer(answer, CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_ZONES, 0U)
          && answer.by_zones >= 1U, "zone: only KiCad can confirm the connection");
    check(run_net("B") == CP_ROUTE_COMPLETE && check_all() && is_complete("B")
          && answer_of("B").by_zones == 0U && answer_of("A").by_zones == answer.by_zones,
          "zone: another net does not need the zone");
}

/* A track joins the two pads of the request. Only a zone connects the third pad, so nothing is open,
 * but the net is not complete. */
static void test_joined_by_zone(void)
{
    static const char body[] = PART("20 15", HOLE("1", "-10 0", "A") HOLE("2", "0 0", "A")
                                             HOLE("3", "10 4", "A")) ZONE_FROM("A", "B.Cu", "5", "33")
        TRACK("10 15", "20 15", "0.25", "F.Cu", "A", UUID("01"));
    static const uint32_t two[2] = {0U, 1U};
    static const uint32_t other[2] = {0U, 2U};
    if (!open_board(body)) {
        return;
    }
    CpRouteBoardNet net = net_named("A");
    net.pads = two;
    net.pad_count = 2U;
    check(check_all() && is_answer(cp_route_board_answer(&work, &net), CP_ROUTE_NET_JOINED, CP_ROUTE_DOUBT_NONE, 0U),
          "zone: the pads of the request are joined");
    check(cp_route_board_answer(&work, &net).by_zones == 1U
          && is_answer(answer_of("A"), CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_ZONES, 0U),
          "zone: the third pad has only the zone");
    net.pads = other;
    check(is_answer(cp_route_board_answer(&work, &net), CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_ZONES, 0U),
          "zone: a request with the third pad");
}

/* ---- Unused copper that comes back ------------------------------------------------- */

#define UNUSED_AT(x, y, ends, net) PART(x " " y, \
    "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")" \
    " (remove_unused_layers yes) (keep_end_layers " ends ") (net \"" net "\"))")

/* A zone possibly connects a pad on a layer where its unused copper has no space. This is not the
 * work of the router, but the result is never complete then. */
static void test_ring_doubt(void)
{
    static const char body[] = PAIR
        UNUSED_AT("10", "25", "yes", "C") ZONE_FROM("C", "In1.Cu", "5", "9.7")
        TRACK("11.1 24", "11.1 26", "0.2", "In1.Cu", "B", UUID("01"));
    if (!open_board(PAIR)) {
        return;
    }
    check(run_net("A") == CP_ROUTE_COMPLETE && check_all() && is_complete("A"), "ring: complete");
    if (open_board(body)) {
        check(run_net("A") == CP_ROUTE_COMPLETE && check_all(), "ring: the check");
        check(work.facts.near_rings == 0U && is_complete("A"), "ring: the zone is far away");
    }
    if (open_board(PAIR UNUSED_AT("10", "19", "yes", "C") ZONE_FROM("C", "In1.Cu", "5", "12")
                   TRACK("11.1 18", "11.1 20", "0.2", "In1.Cu", "B", UUID("01")))) {
        check(run_net("A") == CP_ROUTE_COMPLETE && check_all() && work.facts.near_rings == 1U
              && is_answer(answer_of("A"), CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_RINGS, 0U),
              "ring: a zone at the pad");
    }
}

/* The layers on which the search keeps new tracks away from the pad 0 or the via 0. */
static uint32_t closed_layers(const char *name, CpBoardKind kind)
{
    const CpRouteBoardNet net = net_named(name);
    uint32_t layers = 0U;
    check(cp_route_board_net(&work, &net, &error), "ring: the scene");
    for (uint32_t i = work.board_items; i < work.scene.item_count; ++i) {
        const CpRouteItem *item = &work.items[i];
        const CpRouteObject object = cp_route_board_object(item->object);
        if (item->no_tracks) {
            layers |= item->layers;
            check(item->no_vias && object.kind == CP_ROUTE_ON_BOARD
                  && object.ref.kind == kind && object.ref.index == 0U
                  && item->shape.count == 4U && item->clearance > MM(0.1),
                  "ring: the area around the pad");
        }
    }
    return layers;
}

/* The layers on which the check refuses a short track in this hole, or has a doubt. The
 * layer In2.Cu is a plane, so the check refuses each track there. */
static uint32_t doubtful_layers(const char *name, CpBoardPoint middle)
{
    uint32_t layers = 0U;
    for (uint32_t layer = 0U; layer < 4U; layer += layer == 1U ? 2U : 1U) {
        const CpRouteTrack track = {middle, {middle.x + MM(0.1), middle.y}, MM(0.25), layer};
        cp_route_board_remove(&work, cp_board_net_find(&board_index, name));
        put_copper(name, &track, 1U, NULL, 0U);
        layers |= !check_all() || work.facts.near_rings > 0U ? 1U << layer : 0U;
    }
    return layers;
}

/* The search closes each layer where the check has a doubt. It closes more only for the unused copper
 * of two nets: the check knows that the other copper does not come back. Each board has other copper in
 * the place of the unused copper, at the limit of 0.2 mm and beyond it. The ring has a radius of
 * 1 mm at (10, 15). */
static void test_ring_places(void)
{
#define RING_BOARD(more) PART("10 15", \
        "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")" \
        " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))" SMD("2", "20 0", "1 1", "A")) more
    static const struct {
        const char *body;
        uint32_t closed;
        uint32_t doubtful;
        const char *label;
    } cases[] = {
        {RING_BOARD(""), 0U, 0U, "ring: nothing is near"},
        {RING_BOARD(TRACK("11.299 10", "11.299 20", "0.2", "In1.Cu", "B", UUID("01"))), 2U, 2U,
         "ring: a track"},
        {RING_BOARD(TRACK("11.301 10", "11.301 20", "0.2", "In1.Cu", "B", UUID("01"))), 0U, 0U,
         "ring: a track with its distance"},
        {RING_BOARD(TRACK("12.099 10", "12.099 20", "0.2", "In1.Cu", "HV", UUID("01"))), 2U, 2U,
         "ring: the clearance of the other net"},
        {RING_BOARD(TRACK("12.101 10", "12.101 20", "0.2", "In1.Cu", "HV", UUID("01"))), 0U, 0U,
         "ring: beyond the clearance of the other net"},
        {RING_BOARD("(via (at 11.5 15) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
                    " (net \"A\") (uuid \"" UUID("03") "\"))"), 0U, 0U, "ring: a via of the net"},
        {RING_BOARD("(gr_text \"T\" (at 12 15) (layer \"In1.Cu\") (uuid \"" UUID("04") "\")"
                    " (effects (font (size 1 1) (thickness 0.2))))"), 2U, 2U, "ring: a text"},
        {PART("10 15", "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")"
              " (clearance 0.6) (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))"
              SMD("2", "20 0", "1 1", "A"))
         "(gr_circle (center 12 15) (end 12.5 15) (stroke (width 0.2) (type solid))"
         " (fill yes) (layer \"In1.Cu\") (uuid \"" UUID("05") "\"))", 2U, 2U,
         "ring: a pad with its own clearance"},
        {RING_BOARD("(gr_circle (center 11.7 15) (end 12.2 15) (stroke (width 0.2) (type solid))"
                    " (fill yes) (layer \"In1.Cu\") (uuid \"" UUID("05") "\"))"), 2U, 2U,
         "ring: a drawn circle"},
        /* The drawing touches a track of HV, so it has that net. The job knows it too. */
        {RING_BOARD("(gr_line (start 11.7 10) (end 11.7 20) (stroke (width 0.2) (type solid))"
                    " (layer \"In1.Cu\") (uuid \"" UUID("05") "\"))"
                    TRACK("11.7 20", "11.7 25", "0.2", "In1.Cu", "HV", UUID("01"))), 2U, 2U,
         "ring: a drawing with the clearance of a net"},
        {RING_BOARD("(zone (net 0) (layers \"In1.Cu\") (uuid \"" UUID("f2") "\") (hatch edge 0.5)"
                    " (keepout (tracks allowed) (vias allowed) (pads not_allowed)"
                    " (copperpour allowed) (footprints allowed)) (polygon (pts (xy 10.5 10)"
                    " (xy 13 10) (xy 13 20) (xy 10.5 20))))"), 2U, 2U, "ring: an area without pads"},
        {RING_BOARD("(zone (net 0) (layers \"In1.Cu\") (uuid \"" UUID("f2") "\") (hatch edge 0.5)"
                    " (keepout (tracks allowed) (vias not_allowed) (pads allowed)"
                    " (copperpour allowed) (footprints allowed)) (polygon (pts (xy 10.5 10)"
                    " (xy 13 10) (xy 13 20) (xy 10.5 20))))"), 0U, 0U, "ring: an area without vias"},
        {RING_BOARD(ZONE_FROM("B", "In1.Cu", "10.6", "14")), 0U, 0U, "ring: KiCad fills a zone again"},
        {RING_BOARD("(gr_rect (start 11.2 14) (end 13 16) (stroke (width 0.1) (type solid))"
                    " (fill no) (layer \"Edge.Cuts\"))"), 6U, 2U, "ring: a hole in the board"},
        {RING_BOARD(UNUSED_AT("12.1", "15", "no", "B")), 6U, 0U, "ring: two pads without space"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        if (!open_board(cases[i].body)) {
            continue;
        }
        const uint32_t closed = closed_layers("A", CP_BOARD_KIND_PAD);
        const uint32_t doubtful = doubtful_layers("A", at(10.0, 15.0));
        const bool same = (bool)(closed == cases[i].closed && doubtful == cases[i].doubtful);
        check(same, cases[i].label);
        if (!same) {
            (void)printf("closed %u, doubtful %u\n", closed, doubtful);
        }
    }
#undef RING_BOARD
}

/* The line across the opening of an arc is an obstacle only for a distance that is larger than the opening.
 * The unused copper of the pad has a radius of 1 mm and needs 0.2 mm, thus the limit is 1.2 mm. */
static void test_ring_at_opening(void)
{
#define OPEN_ARC(start, mid, end, layer) "(gr_arc (start " start ") (mid " mid ") (end " end \
        ") (stroke (width 0.1) (type solid)) (layer \"" layer "\"))"
#define ARC_BOARD(form, size, arc) PART("10 15", "(pad \"1\" thru_hole " form " (at 0 0) (size " size \
        ") (drill 0.8) (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))" \
        SMD("2", "20 0", "1 1", "A")) arc
/* The complete circle would have its right side in the pad. */
#define AROUND(layer) OPEN_ARC("11.420937 13.4", "7 15", "11.420937 16.6", layer)
#define WIDE(layer) OPEN_ARC("11.2 14.375", "15.1 15", "11.2 15.625", layer)
#define SMALL(layer) OPEN_ARC("11.2 14.425", "15.116 15", "11.2 15.575", layer)
    static const struct {
        const char *body;
        uint32_t closed;
        const char *label;
    } cases[] = {
        {ARC_BOARD("circle", "2 2", AROUND("In1.Cu")), 0U, "opening: an arc around the pad"},
        {ARC_BOARD("circle", "2 2", WIDE("In1.Cu")), 0U, "opening: wider than the limit"},
        {ARC_BOARD("circle", "2 2", SMALL("In1.Cu")), 2U, "opening: smaller than the limit"},
        {ARC_BOARD("oval", "3 2", OPEN_ARC("11.7 14.375", "15.6 15", "11.7 15.625", "In1.Cu")), 0U,
         "opening: an oval pad, wider than the limit"},
        {ARC_BOARD("oval", "3 2", OPEN_ARC("11.7 14.425", "15.616 15", "11.7 15.575", "In1.Cu")), 2U,
         "opening: an oval pad, smaller than the limit"},
        {ARC_BOARD("circle", "2 2", AROUND("Margin")), 0U, "opening: an arc on Margin"},
        {ARC_BOARD("circle", "2 2", AROUND("In1.Cu") TRACK("11.25 14", "11.25 16", "0.2", "In1.Cu", "B",
         UUID("01"))), 2U, "opening: a track in the opening"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        if (!open_board(cases[i].body)) {
            continue;
        }
        const uint32_t closed = closed_layers("A", CP_BOARD_KIND_PAD);
        check(closed == cases[i].closed, cases[i].label);
        if (closed != cases[i].closed) {
            (void)printf("closed %u\n", closed);
        }
        if (cases[i].closed == 0U) {
            /* Only the layer with the arc: the net needs the copper that comes back there. */
            CpRouteBoardNet net = net_named("A");
            net.layers = 3U;
            check(run(&net) == CP_ROUTE_COMPLETE && check_all() && is_complete("A"), cases[i].label);
        }
    }
#undef SMALL
#undef WIDE
#undef AROUND
#undef ARC_BOARD
#undef OPEN_ARC
}

/* With all distances of the project at 0, KiCad still reports copper that touches. Each of these values
 * prevents it, also when a second one does the same. */
static void test_least_distances(void)
{
    static const char project[] = "{\"board\":{\"design_settings\":{\"rules\":{\"min_clearance\":0,"
        "\"min_track_width\":0.1,\"min_via_diameter\":0.4,\"min_through_hole_diameter\":0.2,"
        "\"min_via_annular_width\":0.05,\"min_copper_edge_clearance\":0,\"min_hole_clearance\":0,"
        "\"min_hole_to_hole\":0}}},\"net_settings\":{\"meta\":{\"version\":5},\"classes\":["
        "{\"name\":\"Default\",\"clearance\":0,\"track_width\":0.2,\"via_diameter\":0.6,\"via_drill\":0.3,"
        "\"priority\":2147483647}]}}";
    const CpRouteBoardNet net = {.net = 0U};
    uint32_t areas = 0U;
    check(cp_dsn_rules_read(&rules, project, sizeof project - 1U, &error), "least: the project");
    if (open_board(PAIR PART("20 15", "(pad \"\" np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers \"*.Cu\"))"
                             SMD("3", "0 5", "1 1", "B")))) {
        const int32_t least = (int32_t)CP_DSN_GRID_NM;
        check(work.job.edge_clearance == least && work.job.hole_clearance == least
              && work.job.hole_to_hole == least, "least: the distances of the project");
        for (uint32_t i = 0U; i < work.source.index->net_count; ++i) {
            check(cp_route_net_clearance(&work, i) == least, "least: the clearance of a net class");
        }
        check(cp_route_net_clearance(&work, CP_BOARD_NONE) == least, "least: copper without a net");
        for (uint32_t i = 0U; i < work.area_count; ++i) {
            const CpDsnKeepout *area = &work.job.keepouts[i];
            const bool tracks_closed = work.items[i].no_tracks;
            check(tracks_closed == area->tracks && work.items[i].no_vias == area->vias, "least: the area of a hole");
            areas += tracks_closed ? 1U : 0U;
        }
        check(areas == 1U && cp_route_board_net(&work, &net, &error), "least: one hole");
    }
    read_project();
}

/* A round board with one flat side, and two rows of pins near it and far from it. KiCad has no error
 * for the routes, also when only the inner layers are permitted. */
static void test_flat_side(void)
{
#define PIN(name, x, y, net, ends) "(pad \"" name "\" thru_hole circle (at " x " " y ") (size 1.7 1.7) (drill 1)" \
        " (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers " ends ") (net \"" net "\"))"
#define PINS(ends) PART("12 7.468932", PIN("1", "-3.81", "0", "B", ends) PIN("2", "-1.27", "0", "A", ends) \
        PIN("3", "1.27", "0", "C", ends) PIN("4", "3.81", "0", "D", ends) PIN("5", "-3.81", "8.46", "D", ends) \
        PIN("6", "-1.27", "8.46", "C", ends) PIN("7", "1.27", "8.46", "A", ends) PIN("8", "3.81", "8.46", "B", ends))
    static const char *const names[] = {"A", "B", "C", "D"};
    static const char *const bodies[] = {PINS("no"), PINS("yes")};
    outline_corner = "1 1) (stroke (width 0.1) (type solid)) (fill no) (layer \"F.SilkS\"))"
        "(gr_arc (start 19.071068 4.928932) (mid 12 22) (end 4.928932 4.928932) (stroke (width 0.1) (type solid))"
        " (layer \"Edge.Cuts\"))(gr_line (start 4.928932 4.928932) (end 19.071068 4.928932";
    for (uint32_t i = 0U; i < 3U; ++i) {
        if (!open_board(bodies[i == 0U ? 0U : 1U])) {
            break;
        }
        for (size_t k = 0U; k < sizeof names / sizeof names[0]; ++k) {
            CpRouteBoardNet net = net_named(names[k]);
            net.layers = i == 2U ? 2U : 0U;
            const bool good = run(&net) == CP_ROUTE_COMPLETE && check_all() && is_complete(names[k]);
            /* One inner layer has no space for all nets. */
            check(good || (i == 2U && k > 0U && result.reason != CP_ROUTE_END_CLOSED), "a round board with a flat side");
        }
    }
    outline_corner = NULL;
#undef PINS
#undef PIN
}

/* The same for a via. Areas without vias count, and areas without pads do not. */
static void test_ring_of_via(void)
{
#define VIA_BOARD(more) PAIR \
        "(via (at 10 20) (size 2) (drill 0.8) (layers \"F.Cu\" \"B.Cu\") (net \"A\")" \
        " (remove_unused_layers yes) (keep_end_layers yes) (uuid \"" UUID("03") "\"))" more
#define VIA_AREA(vias, pads) "(zone (net 0) (layers \"In1.Cu\") (uuid \"" UUID("f2") "\")" \
        " (hatch edge 0.5) (keepout (tracks allowed) (vias " vias ") (pads " pads ")" \
        " (copperpour allowed) (footprints allowed)) (polygon (pts (xy 10.5 18)" \
        " (xy 13 18) (xy 13 22) (xy 10.5 22))))"
    static const struct {
        const char *body;
        uint32_t layers;
        const char *label;
    } cases[] = {
        {VIA_BOARD(""), 0U, "ring of a via: nothing is near"},
        {VIA_BOARD(TRACK("11.299 18", "11.299 22", "0.2", "In1.Cu", "B", UUID("01"))), 2U,
         "ring of a via: a track"},
        {VIA_BOARD(VIA_AREA("not_allowed", "allowed")), 2U, "ring of a via: an area without vias"},
        {VIA_BOARD(VIA_AREA("allowed", "not_allowed")), 0U, "ring of a via: an area without pads"},
        /* The area for the hole of the pad 3 touches the ring, but its copper and its hole do not. */
        {VIA_BOARD(PART("12 20", "(pad \"3\" thru_hole circle (at 0 0) (size 0.9 0.9) (drill 0.5)"
                                 " (layers \"*.Cu\") (net \"B\"))")), 0U,
         "ring of a via: the hole of a pad"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        if (!open_board(cases[i].body)) {
            continue;
        }
        const uint32_t closed = closed_layers("A", CP_BOARD_KIND_VIA);
        const uint32_t doubtful = doubtful_layers("A", at(10.0, 20.0));
        check((bool)(closed == cases[i].layers && doubtful == cases[i].layers), cases[i].label);
        if (closed != cases[i].layers || doubtful != cases[i].layers) {
            (void)printf("closed %u, doubtful %u\n", closed, doubtful);
        }
    }
#undef VIA_BOARD
#undef VIA_AREA
}

/* KiCad possibly sees the copper of this pad in a different way, so the closed place is larger. */
static void test_ring_of_vague_pad(void)
{
    static const char body[] = PART("10 15",
        "(pad \"1\" thru_hole custom (at 0 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")"
        " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\") (options"
        " (clearance outline) (anchor circle)) (primitives (gr_circle (center 0.5 0) (end 1 0)"
        " (width 0.1) (fill no))))" SMD("2", "20 0", "1 1", "A"))
        TRACK("8.9 10", "8.9 20", "0.2", "In1.Cu", "B", UUID("01"));
    if (!open_board(body)) {
        return;
    }
    check(work.job.pads[0].vague && closed_layers("A", CP_BOARD_KIND_PAD) == 2U, "ring: vague");
    for (uint32_t i = work.board_items; i < work.scene.item_count; ++i) {
        const CpRouteItem *item = &work.items[i];
        check(!item->no_tracks || (item->shape.points[0].x < MM(7.2)
                                   && item->shape.points[2].x > MM(12.8)
                                   && item->shape.points[0].y < MM(12.2)
                                   && item->shape.points[2].y > MM(17.8)),
              "ring: the place of a vague pad");
    }
}

/* The corners of the closed places use the same memory for each net. */
static void test_ring_memory(void)
{
    const char *body = PART("10 15",
        "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")"
        " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))" SMD("2", "20 0", "1 1", "A"))
        TRACK("11.1 10", "11.1 20", "0.2", "In1.Cu", "B", UUID("01"));
    if (!open_board(body)) {
        return;
    }
    const CpRouteBoardNet net = net_named("A");
    const uint32_t before = work.point_count;
    for (uint32_t i = 0U; i < 3U; ++i) {
        check(cp_route_board_net(&work, &net, &error) && work.point_count == before + 4U,
              "ring: the memory of the corners");
    }
}

/* The route goes around the place of the unused copper, and each net is complete. */
static void test_ring_route(void)
{
    static const char body[] = PART("10 15",
        "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")"
        " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))"
        "(pad \"2\" smd rect (at 20 0) (size 1 1) (layers \"B.Cu\") (net \"A\"))")
        TRACK("11.1 10", "11.1 20", "0.2", "In1.Cu", "B", UUID("01"))
        TRACK("20 0.5", "20 29.5", "0.3", "F.Cu", "C", UUID("02"))
        TRACK("22 0.5", "22 29.5", "0.3", "B.Cu", "D", UUID("03"));
    CpRouteBoardNet net;
    if (!open_board(body)) {
        return;
    }
    net = net_named("A");
    net.layers = 9U;
    check(run(&net) == CP_ROUTE_COMPLETE && result.via_count >= 1U && check_all()
          && work.facts.near_rings == 0U && is_complete("A"), "ring: a route with a via");
    for (uint32_t i = 0U; i < result.via_count; ++i) {
        const double x = (double)result.vias[i].at.x - (double)MM(10.0);
        const double y = (double)result.vias[i].at.y - (double)MM(15.0);
        check(x * x + y * y > (double)MM(1.4) * (double)MM(1.4), "ring: no via at the pad");
    }
}

/* The work for the unused copper is a part of the work of the call. At the limit, nothing more is
 * examined, and no answer says that there is no way. */
static void test_ring_work(void)
{
    static const char body[] = PART("10 15",
        "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")"
        " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))" SMD("2", "20 0", "1 1", "A"))
        TRACK("11.1 10", "11.1 20", "0.2", "In1.Cu", "B", UUID("01"));
    if (!open_board(body)) {
        return;
    }
    const CpRouteBoardNet net = net_named("A");
    check(run(&net) == CP_ROUTE_COMPLETE && work.steps > (uint64_t)work.old_items
          && result.work > work.steps && result.work_limit == (uint64_t)CP_ROUTE_WORK,
          "ring: the work is counted");
    const uint64_t steps = work.steps;
    const uint64_t all = result.work;
    cp_route_board_remove(&work, net.net);
    check(route(&net) == CP_ROUTE_COMPLETE && all == steps + result.work,
          "ring: the work of the search and of the unused copper");
    /* The search gets only the steps that are left. The work grows in parts, so look for a limit
     * where these steps make a difference. */
    CpRouteResult part = {.tracks = tracks, .track_capacity = TRACKS, .vias = vias, .via_capacity = VIAS};
    uint64_t rest = result.work / 2U;
    uint64_t above = result.work;
    part.work_limit = rest;
    (void)cp_route_connect(&work.scene, &work.rule, &scratch, &part);
    const uint64_t searched = part.work;
    while (above - rest > 1U) {
        const uint64_t middle = rest + (above - rest) / 2U;
        part.work_limit = middle;
        (void)cp_route_connect(&work.scene, &work.rule, &scratch, &part);
        rest = part.work == searched ? middle : rest;
        above = part.work == searched ? above : middle;
    }
    part.work_limit = steps + rest;
    check(searched < result.work && cp_route_board_run(&work, &net, &scratch, &part, &error) == CP_ROUTE_PARTIAL
          && part.work == steps + searched, "ring: the rest of the limit");
    cp_route_board_remove(&work, net.net);
    /* The limit closes all layers without copper, not only the one without space. */
    work.step_limit = steps / 2U;
    check(closed_layers("A", CP_BOARD_KIND_PAD) == 6U && work.steps >= steps / 2U && work.steps < steps,
          "ring: the places after the limit");
    work.step_limit = 1U;
    /* The first pair of pieces of the net is a step. */
    check(closed_layers("A", CP_BOARD_KIND_PAD) == 6U && work.steps == 1U,
          "ring: nothing is measured after the limit");
    work.step_limit = (uint64_t)CP_ROUTE_WORK;
    check(closed_layers("A", CP_BOARD_KIND_PAD) == 2U && work.steps == steps, "ring: the usual limit");
    for (uint64_t limit = 1U; limit <= steps + 1U; limit += steps / 4U) {
        cp_route_board_remove(&work, net.net);
        CpRouteResult one = {.tracks = tracks, .track_capacity = TRACKS, .vias = vias,
                             .via_capacity = VIAS, .work_limit = limit};
        check(cp_route_board_run(&work, &net, &scratch, &one, &error) == CP_ROUTE_PARTIAL
              && one.reason == CP_ROUTE_WORK_LIMIT && one.work >= limit && one.work_limit == limit
              && one.track_count == 0U && work.steps <= steps && !one.blockers_known,
              "ring: the limit of the work");
    }
    /* The unused copper is one circle, and the track has two ends. A track that is far away is one step
     * less for each side: only its box is compared. */
    if (open_board(PART("10 15",
            "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")"
            " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))" SMD("2", "20 0", "1 1", "A"))
            TRACK("35 10", "35 20", "0.2", "In1.Cu", "B", UUID("01")))) {
        check(closed_layers("A", CP_BOARD_KIND_PAD) == 0U
              && work.steps + 2U * (uint64_t)CP_ROUTE_STEPS_PER_PAIR == steps, "ring: each side is counted");
    }
    /* No layer of 20 more tracks has unused copper, so only their layers are compared. */
    static char more[8192];
    size_t length = (size_t)snprintf(more, sizeof more, "%s", body);
    for (uint32_t i = 0U; i < 20U; ++i) {
        length += (size_t)snprintf(&more[length], sizeof more - length, "(segment (start 35 %u)"
            " (end 38 %u) (width 0.2) (layer \"B.Cu\") (net \"C\") (uuid \"" UUID("%02u") "\"))",
            i + 5U, i + 5U, i + 10U);
    }
    check(length < sizeof more && open_board(more) && closed_layers("A", CP_BOARD_KIND_PAD) == 2U
          && work.steps == steps + 20U, "ring: each item is a step");
    if (!open_board(body)) {
        return;
    }
    CpRouteResult last = {.tracks = tracks, .track_capacity = TRACKS, .vias = vias,
                          .via_capacity = VIAS, .work_limit = all + 1U};
    check(cp_route_board_run(&work, &net, &scratch, &last, &error) == CP_ROUTE_COMPLETE
          && last.work == all, "ring: a limit that is sufficient");
}

/* Two zones of A that are in each other, but do not touch. Each one has 4 teeth. */
#define TEETH(id, points) "(zone (net \"A\") (layer \"F.Cu\") (uuid \"" UUID(id) "\") (hatch edge 0.5)" \
    " (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5)" \
    " (thermal_bridge_width 0.5)) (polygon (pts " points ")) (filled_polygon (layer \"F.Cu\") (pts " \
    points ")))"
#define LEFT_TEETH TEETH("f1", "(xy 18 5) (xy 23 5) (xy 23 6) (xy 19 6) (xy 19 9) (xy 23 9) (xy 23 10)" \
    " (xy 19 10) (xy 19 13) (xy 23 13) (xy 23 14) (xy 18 14)")
#define RIGHT_TEETH TEETH("f2", "(xy 25 7) (xy 20 7) (xy 20 8) (xy 24 8) (xy 24 11) (xy 20 11) (xy 20 12)" \
    " (xy 25 12)")

/* The work to join the copper of a net is a part of the work of the call too. */
static void test_join_work(void)
{
    static const char apart[] = PAIR LEFT_TEETH TEETH("f2", "(xy 33 7) (xy 28 7) (xy 28 8) (xy 32 8)"
        " (xy 32 11) (xy 28 11) (xy 28 12) (xy 33 12)");
    static const uint64_t pair = (uint64_t)CP_ROUTE_STEPS_PER_PAIR;
    const CpRouteBoardNet net = {0};
    if (!open_board(apart)) {
        return;
    }
    CpRouteBoardNet wanted = net;
    wanted.net = cp_board_net_find(&board_index, "A");
    check(cp_route_board_net(&work, &wanted, &error) && work.steps == 6U && work.scene.end_count == 2U,
          "join: the boxes of 4 pieces");
    if (!open_board(PAIR LEFT_TEETH RIGHT_TEETH)) {
        return;
    }
    /* 6 pairs, 12 and 8 corners, 2 corners in the other box with 8 sides, and 4 with 12 sides. */
    check(cp_route_board_net(&work, &wanted, &error)
          && work.steps == 6U + 12U + 8U + pair * (2U * 8U + 4U * 12U), "join: each corner and side");
    const uint64_t steps = work.steps;
    for (uint64_t limit = 1U; limit < steps; limit += 5U) {
        CpRouteResult part = {.tracks = tracks, .track_capacity = TRACKS, .vias = vias,
                              .via_capacity = VIAS, .work_limit = limit};
        check(cp_route_board_run(&work, &wanted, &scratch, &part, &error) == CP_ROUTE_PARTIAL
              && part.reason == CP_ROUTE_WORK_LIMIT && part.track_count == 0U && work.copper_count == 0U
              && work.steps >= limit && work.steps < limit + 12U + pair * 12U, "join: the limit of the work");
    }
    /* A track and a zone. */
    if (open_board(PAIR LEFT_TEETH TRACK("20.5 7.5", "22 7.5", "0.2", "F.Cu", "A", UUID("01")))) {
        check(cp_route_board_net(&work, &wanted, &error) && work.steps == 6U + pair * 2U * 12U,
              "join: a track and a zone");
    }
    /* Each mask opening is compared with the copper of the net below it. This one has 8 corners. The second pad is far away. */
    if (open_board(PAIR "(gr_rect (start 8 13) (end 12 17) (stroke (width 0) (type solid)) (fill yes)"
                   " (layer \"F.Mask\"))")) {
        check(cp_route_board_net(&work, &wanted, &error) && work.steps == 1U + pair * 4U * 8U,
              "join: a mask opening");
    }
    /* This net has too many parts. When the work is at its limit before that is known, the reason is the
     * limit of the work. */
    static char many[16384];
    size_t length = 0U;
    for (uint32_t i = 0U; i < 80U; ++i) {
        length += (size_t)snprintf(&many[length], sizeof many - length, "(segment (start %u %u) (end %u.5 %u)"
            " (width 0.2) (layer \"F.Cu\") (net \"A\") (uuid \"" UUID("%02u") "\"))", 2U + 2U * (i % 16U),
            2U + 2U * (i / 16U), 2U + 2U * (i % 16U), 2U + 2U * (i / 16U), i + 10U);
    }
    char body[20000];
    (void)snprintf(body, sizeof body, "%s%s", PAIR, many);
    if (open_board(body)) {
        CpRouteResult part = {.tracks = tracks, .track_capacity = TRACKS, .vias = vias, .via_capacity = VIAS};
        check(cp_route_board_run(&work, &wanted, &scratch, &part, &error) == CP_ROUTE_REFUSED
              && cp_text_is(error.reason, "limit_exceeded"), "join: too many parts");
        part.work_limit = 100U;
        check(cp_route_board_run(&work, &wanted, &scratch, &part, &error) == CP_ROUTE_PARTIAL
              && part.reason == CP_ROUTE_WORK_LIMIT, "join: too many parts at the limit of the work");
    }
}

/* Each arc that is almost a circle needs one more item and two more points, and so does a mask opening. */
static void test_many_arcs(void)
{
    static char body[60000];
    for (uint32_t kind = 0U; kind < 3U; ++kind) {
        CpText out;
        cp_text_init(&out, body, sizeof body);
        cp_text_add(&out, PAIR);
        for (uint32_t i = 0U; i < 200U; ++i) {
            char arc[256];
            const double x = 2.0 + (double)(i % 50U) * 0.7;
            const double y = 20.0 + (double)(i / 50U) * 2.0;
            if (kind == 2U) {
                (void)snprintf(arc, sizeof arc, "(gr_line (start %.4f %.4f) (end %.4f %.4f) (stroke (width 0.1)"
                    " (type solid)) (layer \"B.Mask\"))", x, y, x + 0.1, y);
                cp_text_add(&out, arc);
                continue;
            }
            (void)snprintf(arc, sizeof arc, "(%s (start %.4f %.4f) (mid %.4f %.4f) (end %.4f %.4f) %s (layer \"F.Cu\")"
                " (net \"B\"))", kind == 0U ? "arc" : "gr_arc", x + 0.1, y - 0.1732, x - 0.2, y, x + 0.1, y + 0.1732,
                kind == 0U ? "(width 0.1)" : "(stroke (width 0.1) (type solid))");
            cp_text_add(&out, arc);
        }
        uint32_t openings = 0U;
        const bool opened = !out.failed && open_board(body);
        for (uint32_t i = 0U; opened && i < work.item_count; ++i) {
            openings += work.items[i].opening > 0 ? 1U : 0U;
        }
        check(opened && openings + work.mask_count == 200U && run_net("A") == CP_ROUTE_COMPLETE && check_all(), "many arcs");
    }
}

/* ---- Copper that the check refuses ---------------------------------------------------- */

static void test_refused_copper(void)
{
    static const char body[] = PAIR
        TRACK("20 0.5", "20 29.5", "0.3", "F.Cu", "B", UUID("01"));
    const CpRouteTrack good = {at(9.0, 15.0), at(10.0, 15.0), MM(0.25), 0U};
    const CpRouteTrack across = {at(10.0, 15.0), at(30.0, 15.0), MM(0.25), 0U};
    const CpRouteTrack both[2] = {good, across};
    const CpRouteVia near[2] = {{at(12.0, 20.0)}, {at(12.6, 20.0)}};
    const CpRouteVia far[2] = {{at(12.0, 20.0)}, {at(12.7, 20.0)}};
    uint32_t net;
    if (!open_board(body)) {
        return;
    }
    net = cp_board_net_find(&board_index, "A");
    put_copper("A", both, 2U, NULL, 0U);
    check(!check_all() && work.refused_copper == 1U
          && work.refused_net == cp_board_net_find(&board_index, "A")
          && is_unknown(answer_of("A"), CP_ROUTE_DOUBT_NO_CHECK) && has_no_edits(),
          "refused: a short circuit");
    cp_route_board_remove(&work, net);
    put_copper("A", &good, 1U, NULL, 0U);
    check(check_all() && work.refused_copper == CP_BOARD_NONE
          && work.refused_net == CP_BOARD_NONE, "refused: without the short circuit");
    cp_route_board_remove(&work, net);
    put_copper("A", NULL, 0U, near, 2U);
    check(check_all() && work.facts.near_vias > 0U && answer_of("A").doubt == CP_ROUTE_DOUBT_HOLES,
          "refused: two vias that are too near");
    cp_route_board_remove(&work, net);
    put_copper("A", NULL, 0U, far, 2U);
    check(check_all() && work.facts.near_vias == 0U && answer_of("A").doubt == CP_ROUTE_DOUBT_NONE,
          "refused: two vias with their distance");
}

/* A track on a plane is not used by the check, although the plane makes the same connection. */
static void test_track_in_plane(void)
{
    static const char body[] = PART("20 15", HOLE("1", "-10 0", "A") HOLE("2", "10 0", "A"))
        ZONE_FROM("A", "In2.Cu", "5", "35");
    const CpRouteTrack line = {at(10.0, 15.0), at(30.0, 15.0), MM(0.25), 2U};
    if (!open_board(body)) {
        return;
    }
    put_copper("A", &line, 1U, NULL, 0U);
    check(!check_all() && cp_text_is(error.reason, "not_checked")
          && is_unknown(answer_of("A"), CP_ROUTE_DOUBT_NO_CHECK), "plane: a track that is not used");
}

/* A net that has all its connections can still have a doubt. */
static void test_complete_with_doubt(void)
{
    static const char body[] = PAIR;
    const CpRouteTrack line = {at(10.0, 15.0), at(30.0, 15.0), MM(0.25), 0U};
    const CpRouteVia near[2] = {{at(12.0, 15.0)}, {at(12.6, 15.0)}};
    if (!open_board(body)) {
        return;
    }
    put_copper("A", &line, 1U, near, 2U);
    check(check_all() && is_answer(answer_of("A"), CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_HOLES, 0U),
          "doubt: a connected net with two near vias");
}

/* ---- The board before the route ---------------------------------------------------------- */

static void test_board_short(void)
{
    static const char over[] = PAIR
        TRACK("8 15", "9.6 15", "0.2", "F.Cu", "B", UUID("01"));
    static const char beside[] = PAIR
        TRACK("8 15", "9.39 15", "0.2", "F.Cu", "B", UUID("01"));
    const CpRouteBoardOptions options = usual_options();
    const CpRouteBoardSource source = board_source();
    cp_error_clear(&error);
    check(open_text(over) && !open_index(&options) && cp_text_is(error.reason, "board_short"),
          "short: a track on a pad of another net");
    cp_error_clear(&error);
    check(open_text(beside) && open_index(&options), "short: a track beside the pad");
    /* The job for the other router can leave out new copper beyond the outline. */
    board.job.drop_outside = true;
    check(cp_route_board_open(&work, &source, &options, &work_space, &scratch, &error)
          && !work.job.drop_outside && board.job.drop_outside, "short: all new copper counts");
}

/* Copper of the net A that touches other copper by less than 20 um, or that is up to 20 um away.
 * The check does not refuse such a board, but KiCad can report a short circuit after the route. */
static void test_contacts(void)
{
#define CONTACT(more) PART("20 15", SMD("1", "-10 0", "1 1", "A") SMD("2", "10 0", "1 1", "A") \
                                    SMD("3", "0 10", "1 1", "B") SMD("4", "10 10", "1 1", "B")) \
        PART("10 5", SMD("1", "0 0", "1 1", "C") SMD("2", "8 0", "1 1", "C")) more
    static const struct {
        const char *body;
        const char *first;
        const char *second;
        const char *label;
    } cases[] = {
        {CONTACT(""), "", "", "contact: none"},
        /* The pad 3 has its left side at x = 19.5. */
        {CONTACT(TRACK("15 25", "19.419 25", "0.2", "F.Cu", "A", UUID("01"))), "A", "B",
         "contact: an overlap of 19 um"},
        {CONTACT(TRACK("15 25", "19.381 25", "0.2", "F.Cu", "A", UUID("01"))), "A", "B",
         "contact: 19 um away"},
        {CONTACT(TRACK("15 24.381", "25 24.381", "0.2", "F.Cu", "A", UUID("01"))), "A", "B",
         "contact: 19 um above"},
        {CONTACT(TRACK("15 25.619", "25 25.619", "0.2", "F.Cu", "A", UUID("01"))), "A", "B",
         "contact: 19 um below"},
        {CONTACT("(gr_line (start 5 5) (end 10 5) (stroke (width 0.2) (type solid)) (layer \"F.Cu\")"
                 " (net \"C\") (uuid \"" UUID("a4") "\"))"), "", "", "contact: a drawing of the net"},
        {CONTACT(TRACK("15 25", "19.379 25", "0.2", "F.Cu", "A", UUID("01"))), "", "",
         "contact: 21 um away"},
        {CONTACT(TRACK("15 25", "19.419 25", "0.2", "B.Cu", "A", UUID("01"))), "", "",
         "contact: another layer"},
        {CONTACT(TRACK("19.419 25", "15 25", "0.2", "F.Cu", "X", UUID("01"))), "B", "",
         "contact: with a net that has no pads"},
        {CONTACT(TRACK("15 25", "19.419 25", "0.2", "F.Cu", "B", UUID("01"))), "", "",
         "contact: copper of one net"},
        {CONTACT(PART("29.5 5", SMD("1", "0 0", "1 1", "A"))
                 PART("30.49 5", SMD("1", "0 0", "1 1", "C"))), "A", "C", "contact: two pads"},
        /* A drawing without a net, and the hole of a pad without copper on this layer. */
        {CONTACT("(gr_line (start 5 28) (end 9.4 28) (stroke (width 0.2) (type solid))"
                 " (layer \"F.Cu\") (uuid \"" UUID("a4") "\"))"
                 TRACK("9.6 28", "15 28", "0.2", "F.Cu", "B", UUID("01"))), "B", "",
         "contact: a drawing"},
        {CONTACT("(gr_text \"TTT\" (at 20 20) (layer \"In1.Cu\") (uuid \"" UUID("04") "\")"
                 " (effects (font (size 1 1) (thickness 0.2))))"
                 TRACK("15 20", "25 20", "0.2", "In1.Cu", "A", UUID("01"))), "", "",
         "contact: a text"},
        {CONTACT(PART("20 20", "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8)"
                               " (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes)"
                               " (net \"C\"))")
                 TRACK("20.51 20", "25 20", "0.2", "In1.Cu", "A", UUID("01"))), "A", "C",
         "contact: a hole"},
        {CONTACT(PART("20 20", "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8)"
                               " (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes)"
                               " (net \"C\"))")
                 TRACK("20.8 20", "25 20", "0.2", "In1.Cu", "A", UUID("01"))), "", "",
         "contact: copper that KiCad removed"},
        {CONTACT("(via blind (at 20 20) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"In1.Cu\") (net \"B\")"
                 " (uuid \"" UUID("03") "\"))"
                 TRACK("15 20", "25 20", "0.2", "B.Cu", "A", UUID("01"))), "", "",
         "contact: a blind via that ends above the track"},
        {CONTACT("(via buried (at 20 20) (size 0.8) (drill 0.4) (layers \"In1.Cu\" \"In2.Cu\")"
                 " (net \"B\") (uuid \"" UUID("03") "\"))"
                 TRACK("20.41 20", "25 20", "0.02", "In1.Cu", "A", UUID("01"))), "A", "B",
         "contact: a buried via"},
        {CONTACT(FILLED("B", "In1.Cu", "") TRACK("15 15", "25 15", "0.2", "In1.Cu", "A", UUID("01"))),
         "", "", "contact: KiCad fills a zone again"},
        {CONTACT(FILLED("B", "In1.Cu", "(attr (teardrop (type padvia))) ")
                 TRACK("15 15", "18.01 15", "0.02", "In1.Cu", "A", UUID("01"))), "A", "B",
         "contact: a teardrop"}};
    static const char *const names[3] = {"A", "B", "C"};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const char *label = cases[i].label;
        if (!open_board(cases[i].body)) {
            check(false, label);
            continue;
        }
        for (uint32_t k = 0U; k < 3U; ++k) {
            const uint32_t net = cp_board_net_find(&board_index, names[k]);
            const bool expected = (bool)(strcmp(names[k], cases[i].first) == 0
                                         || strcmp(names[k], cases[i].second) == 0);
            check(work.nets[net].contact == expected, label);
        }
    }
    if (open_board(cases[1].body)) {
        check(run_net("A") == CP_ROUTE_COMPLETE && run_net("C") == CP_ROUTE_COMPLETE && check_all()
              && is_answer(answer_of("A"), CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_CONTACT, 0U)
              && is_answer(answer_of("B"), CP_ROUTE_NET_OPEN, CP_ROUTE_DOUBT_CONTACT, 1U)
              && is_complete("C"), "contact: the answers");
    }
#undef CONTACT
}

/* The largest distance that copper at this place asks for, or a negative value. */
static int32_t clearance_at(CpBoardPoint place, uint32_t layer)
{
    const CpGeomShape point = {&place, 1U, 0, false};
    int32_t most = -1;
    for (uint32_t i = 0U; i < work.item_count; ++i) {
        const CpRouteItem *item = &work.items[i];
        CpGeomGap gap = {0};
        if ((item->layers >> layer & 1U) != 0U && item->clearance > most
            && (item->kind == CP_ROUTE_COPPER || item->kind == CP_ROUTE_AREA)
            && cp_geom_distance(&point, &item->shape, &gap) == CP_GEOM_OK && gap.distance <= 0) {
            most = item->clearance;
        }
    }
    return most;
}

/* KiCad gives a drawing without a net, and a floating track, the net of the pad that they touch. So
 * other copper needs the clearance of that net. HV needs 1 mm, and the other nets need 0.2 mm. The pad
 * of HV has its right side at x = 10.5, and the place is near the end of the copper. */
static void test_clearance_of_group(void)
{
#define DRAWN(from, to, layer, id) "(gr_line (start " from ") (end " to ") (stroke (width 0.2)" \
        " (type solid)) (layer \"" layer "\") (uuid \"" UUID(id) "\"))"
#define HOLE_VIA(ends) "(via (at 13 15) (size 2) (drill 0.8) (layers \"F.Cu\" \"B.Cu\")" \
        " (remove_unused_layers yes) (keep_end_layers " ends ") (net \"HV\") (uuid \"" UUID("a7") "\"))"
#define DRILLED_VIA "(via (at 13 15) (size 2) (drill 0.4) (backdrill (size 1) (layers \"B.Cu\" \"In2.Cu\"))" \
        " (layers \"F.Cu\" \"B.Cu\") (net \"HV\") (uuid \"" UUID("a7") "\"))"
#define HOLE_PAD(ends) PART("13 15", "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.8)" \
        " (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers " ends ") (net \"HV\"))")
#define GROUP(more) PART("20 15", SMD("1", "-10 0", "1 1", "HV") SMD("2", "-10 10", "1 1", "HV") \
                         SMD("3", "-8 -10", "1 1", "A") SMD("4", "8 -10", "1 1", "A")) more
    static const struct {
        const char *body;
        double x;
        uint32_t layer;
        int32_t expected;
        const char *label;
    } cases[] = {
        {GROUP(DRAWN("12 15", "15 15", "F.Cu", "a4")), 14.0, 0U, MM(0.2), "group: a drawing alone"},
        {GROUP(DRAWN("10.4 15", "15 15", "F.Cu", "a4")), 14.0, 0U, MM(1.0), "group: a drawing"},
        {GROUP(DRAWN("10.619 15", "15 15", "F.Cu", "a4")), 14.0, 0U, MM(1.0),
         "group: a drawing 19 um away"},
        {GROUP(DRAWN("10.621 15", "15 15", "F.Cu", "a4")), 14.0, 0U, MM(0.2),
         "group: a drawing 21 um away"},
        {GROUP(DRAWN("10.4 15", "15 15", "B.Cu", "a4")), 14.0, 3U, MM(0.2),
         "group: a drawing on another layer"},
        {GROUP(DRAWN("13 15", "15 15", "F.Cu", "a4") DRAWN("12 15", "13 15", "F.Cu", "a5")
               DRAWN("10.4 15", "12 15", "F.Cu", "a6")), 14.5, 0U, MM(1.0), "group: three drawings"},
        {GROUP(DRAWN("10.4 15", "12 15", "F.Cu", "a4") DRAWN("12 15", "13 15", "F.Cu", "a5")
               DRAWN("13 15", "15 15", "F.Cu", "a6")), 14.5, 0U, MM(1.0),
         "group: three drawings from the pad"},
        {GROUP(TRACK("10.6 15", "15 15", "0.2", "F.Cu", "B", UUID("01"))), 14.0, 0U, MM(1.0),
         "group: a floating track"},
        {GROUP(TRACK("13 15", "15 15", "0.2", "F.Cu", "B", UUID("01"))
               TRACK("10.6 15", "13 15", "0.2", "F.Cu", "B", UUID("02"))), 14.5, 0U, MM(1.0),
         "group: two floating tracks"},
        {GROUP(DRAWN("12 15", "15 15", "F.Cu", "a4")
               TRACK("15 14", "15 16", "0.2", "F.Cu", "HV", UUID("01"))), 14.0, 0U, MM(1.0),
         "group: a drawing and a track"},
        {GROUP(DRAWN("10.4 15", "13 15", "F.Cu", "a4") DRAWN("13 15", "15 15", "B.Cu", "a5")
               PART("13 15", "(pad \"\" thru_hole circle (at 0 0) (size 1 1) (drill 0.5)"
                             " (layers \"*.Cu\"))")), 14.5, 3U, MM(1.0),
         "group: drawings on two layers and a pad without a net"},
        {GROUP(DRAWN("10.4 15", "13 15", "F.Cu", "a4") DRAWN("13 15", "15 15", "B.Cu", "a5")
               PART("13 15", "(pad \"\" thru_hole circle (at 0 0) (size 1 1) (drill 0.5)"
                             " (layers \"*.Cu\") (padstack (mode front_inner_back)"
                             " (layer \"Inner\" (shape circle) (size 0.8 0.8))"
                             " (layer \"B.Cu\" (shape rect) (size 1.2 1.2))))")), 14.5, 3U, MM(1.0),
         "group: a pad with other copper on each layer"},
        {GROUP(DRAWN("12 15", "15 15", "F.Cu", "a4")
               "(gr_line (start 15 14) (end 15 16) (stroke (width 0.2) (type solid))"
               " (layer \"F.Cu\") (net \"HV\") (uuid \"" UUID("a5") "\"))"), 14.0, 0U, MM(1.0),
         "group: a drawing of the net"},
        /* The hole of HV goes from x = 12.6 to 13.4, and its unused copper to 14. KiCad: a drawing on the
         * hole gets the net, and one on the unused copper does not. */
        {GROUP(DRAWN("13.2 15", "15 15", "F.Cu", "a4") HOLE_VIA("no")), 14.5, 0U, MM(1.0),
         "group: on the hole of a via, front"},
        {GROUP(DRAWN("13.2 15", "15 15", "In1.Cu", "a4") HOLE_VIA("no")), 14.5, 1U, MM(1.0),
         "group: on the hole of a via, inside"},
        {GROUP(DRAWN("13.2 15", "15 15", "In2.Cu", "a4") HOLE_VIA("yes")), 14.5, 2U, MM(1.0),
         "group: on the hole of a via, ends stay"},
        {GROUP(DRAWN("13.2 15", "15 15", "B.Cu", "a4") HOLE_VIA("no")), 14.5, 3U, MM(1.0),
         "group: on the hole of a via, back"},
        {GROUP(DRAWN("13.7 15", "15 15", "F.Cu", "a4") HOLE_VIA("no")), 14.5, 0U, MM(0.2),
         "group: on the unused copper of a via, front"},
        {GROUP(DRAWN("13.7 15", "15 15", "In1.Cu", "a4") HOLE_VIA("yes")), 14.5, 1U, MM(0.2),
         "group: on the unused copper of a via, inside"},
        {GROUP(DRAWN("13.2 15", "15 15", "F.Cu", "a4") HOLE_PAD("no")), 14.5, 0U, MM(1.0),
         "group: on the hole of a pad, front"},
        {GROUP(DRAWN("13.2 15", "15 15", "In1.Cu", "a4") HOLE_PAD("yes")), 14.5, 1U, MM(1.0),
         "group: on the hole of a pad, inside"},
        {GROUP(DRAWN("13.2 15", "15 15", "B.Cu", "a4") HOLE_PAD("no")), 14.5, 3U, MM(1.0),
         "group: on the hole of a pad, back"},
        {GROUP(DRAWN("13.7 15", "15 15", "In1.Cu", "a4") HOLE_PAD("yes")), 14.5, 1U, MM(0.2),
         "group: on the unused copper of a pad"},
        /* The hole of the back drill goes from x = 12.5 to 13.5. */
        {GROUP(DRAWN("13.55 15", "15 15", "B.Cu", "a4") DRILLED_VIA), 14.5, 3U, MM(1.0),
         "group: on the back drill of a via"},
        {GROUP(DRAWN("13.7 15", "15 15", "B.Cu", "a4") DRILLED_VIA), 14.5, 3U, MM(0.2),
         "group: beside the back drill of a via"},
        {GROUP(DRAWN("13.2 15", "15 15", "In1.Cu", "a4") PART("13 15", "(pad \"\" np_thru_hole circle"
               " (at 0 0) (size 0.8 0.8) (drill 0.8) (layers \"*.Cu\"))")), 14.5, 1U, MM(0.2),
         "group: on a hole without plating"},
        /* The pad is in the opening of this arc, but does not touch it. */
        {GROUP("(gr_arc (start 10 14.2) (mid 13.2 15) (end 10 15.8) (stroke (width 0.2) (type solid))"
               " (layer \"F.Cu\") (uuid \"" UUID("a4") "\"))"), 13.2, 0U, MM(0.2), "group: a pad in an opening"},
        {GROUP("(gr_text \"TTTTTTT\" (at 12 15) (layer \"F.Cu\") (uuid \"" UUID("04") "\")"
               " (effects (font (size 1 1) (thickness 0.2))))"), 12.0, 0U, MM(0.2), "group: a text"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        bool open = open_board(cases[i].body);
        const CpRouteBoardNet net = net_named("A");
        open = open && cp_route_board_net(&work, &net, &error);
        const int32_t found = open ? clearance_at(at(cases[i].x, 15.0), cases[i].layer) : -2;
        check(found == cases[i].expected, cases[i].label);
        if (found != cases[i].expected) {
            (void)printf("clearance %d %s\n", (int)found, open ? "" : error.reason);
        }
    }
    /* The straight way of A at y = 5 is 0.6 mm from the drawing. */
    if (open_board(GROUP(DRAWN("10.4 15", "20 5.8", "F.Cu", "a4")))) {
        const CpBoardPoint ends[2] = {at(10.4, 15.0), at(20.0, 5.8)};
        const CpGeomShape drawing = {ends, 2U, MM(0.1), false};
        bool far = run_net("A") == CP_ROUTE_COMPLETE && work.copper_count > 0U;
        for (uint32_t i = work.old_items; i < work.board_items; ++i) {
            CpGeomGap gap = {0};
            far = (bool)(far && ((work.items[i].layers & 1U) == 0U
                || (cp_geom_distance(&work.items[i].shape, &drawing, &gap) == CP_GEOM_OK
                    && gap.distance >= MM(1.0) - 1)));
        }
        check(far && check_all() && is_complete("A"), "group: a route beside the drawing");
    }
#undef GROUP
#undef HOLE_PAD
#undef DRILLED_VIA
#undef HOLE_VIA
#undef DRAWN
}

/* The check looks at the board without its unlocked tracks, so the job must keep all. */
static void test_unlocked_job(void)
{
    static const char track[] = PAIR TRACK("5 5", "8 5", "0.2", "F.Cu", "B", UUID("01"));
    static const char via[] = PAIR
        "(via (at 35 5) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"C\")"
        " (uuid \"" UUID("03") "\"))";
    const CpDsnBoardRequest request = {NULL, {{0U, 0U}}, false};
    const CpDsnMemory space = {scratch.bytes, scratch.size / 2U};
    const CpRouteMemory rest = {(unsigned char *)scratch.bytes + scratch.size / 2U,
                                scratch.size / 2U};
    const CpRouteBoardOptions options = usual_options();
    const CpRouteBoardSource source = board_source();
    for (int i = 0; i < 2; ++i) {
        cp_error_clear(&error);
        check(open_text(i == 0 ? track : via)
              && cp_dsn_board_job(&board_index, &rules, &request, &space, &board, &error)
              && !cp_route_board_open(&work, &source, &options, &work_space, &rest, &error)
              && cp_text_is(error.reason, "invalid_route_options"),
              "unlocked: the job does not keep all copper");
    }
}

/* ---- Custom rules --------------------------------------------------------------------------- */

static void test_custom_rules(void)
{
    static const char custom[] = "(version 1)\n(rule a (constraint clearance (min 2mm)))\n";
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "rules: a new project");
    if (open_board(PAIR)) {
        check(run_net("A") == CP_ROUTE_COMPLETE && check_all()
              && is_answer(answer_of("A"), CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_RULES, 0U),
              "rules: nobody looked for custom rules");
    }
    cp_dsn_rules_custom(&rules, custom, sizeof custom - 1U);
    if (open_board(PAIR)) {
        check(run_net("A") == CP_ROUTE_COMPLETE && check_all()
              && is_answer(answer_of("A"), CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_RULES, 0U),
              "rules: a custom rule");
    }
    read_project();
}

/* ---- Widths ---------------------------------------------------------------------------------- */

/* Two walls with an opening for a track of 0.2 mm, on the layer of the walls. The net class has
 * 0.25 mm, and the minimum of the board is 0.15 mm. */
#define GATE(layer) TRACK("20 0.5", "20 14.6", "0.2", layer, "B", UUID("01")) \
    TRACK("20 15.4", "20 29.5", "0.2", layer, "B", UUID("02"))

static void test_narrow_tracks(void)
{
    static const char *const bodies[3] = {PAIR GATE("F.Cu"), PAIR GATE("In1.Cu"), PAIR GATE("B.Cu")};
    static const uint32_t layers[3] = {0U, 1U, 3U};
    for (uint32_t i = 0U; i < 3U; ++i) {
        CpRouteBoardNet net;
        if (!open_board(bodies[i])) {
            continue;
        }
        net = net_named("A");
        net.layers = 1U << layers[i];
        net.via_in_pad = true;
        check(run(&net) == CP_ROUTE_PARTIAL, "width: no way with the width of the net class");
        net.min_width = MM(0.149);
        check(run(&net) == CP_ROUTE_REFUSED && cp_text_is(error.reason, "invalid_route_width")
              && work.copper_count == 0U, "width: below the minimum of the board");
        net.min_width = MM(0.15);
        check(run(&net) == CP_ROUTE_COMPLETE && check_all() && is_complete("A"),
              "width: between the minimum and the net class");
        int32_t least = INT32_MAX;
        for (uint32_t k = 0U; k < work.copper_count; ++k) {
            const CpRouteNew *copper = &work.copper[k];
            least = copper->drill == 0 && copper->size < least ? copper->size : least;
        }
        check(least == MM(0.15), "width: the track is narrow at the opening");
        /* The check has no such permission of its own. */
        work.nets[net.net].minimum = MM(0.151);
        check(!check_all() && cp_text_is(error.reason, "session_width"),
              "width: narrower than the request");
        work.nets[net.net].minimum = 0;
        check(!check_all() && cp_text_is(error.reason, "session_width"), "width: no request");
        cp_route_board_remove(&work, net.net);
        check(work.nets[net.net].minimum == 0 && check_all(), "width: the net is removed");
    }
}

/* The smallest width of all requests of a net is permitted. */
static void test_two_widths(void)
{
    static const char body[] =
        PART("20 15", SMD("1", "-10 0", "1 1", "A") SMD("2", "0 0", "1 1", "A")
                      SMD("3", "10 0", "1 1", "A"));
    static const uint32_t first[2] = {0U, 1U};
    static const uint32_t second[2] = {1U, 2U};
    CpRouteBoardNet net;
    if (!open_board(body)) {
        return;
    }
    net = net_named("A");
    net.pads = first;
    net.pad_count = 2U;
    net.width = MM(0.16);
    check(run(&net) == CP_ROUTE_COMPLETE && work.nets[net.net].minimum == MM(0.16),
          "widths: a narrow request");
    net.pads = second;
    net.width = 0;
    check(run(&net) == CP_ROUTE_COMPLETE && work.nets[net.net].minimum == MM(0.16) && check_all()
          && is_complete("A"), "widths: and then a usual one");
    /* Without the net, the permission is gone too. */
    cp_route_board_remove(&work, net.net);
    check(run_net("A") == CP_ROUTE_COMPLETE && work.nets[net.net].minimum == MM(0.25),
          "widths: a new start");
}

/* ---- The complete function ---------------------------------------------------------------------- */

/* When there is no space for the new copper, nothing is added, and this is not a success. */
static void test_no_space_for_copper(void)
{
    CpRouteBoardOptions options = usual_options();
    options.new_capacity = 1U;
    if (!open_with(PAIR TRACK("20 0.5", "20 29.5", "0.3", "F.Cu", "B", UUID("01")), &options)) {
        return;
    }
    check(run_net("A") == CP_ROUTE_REFUSED && cp_text_is(error.reason, "limit_exceeded")
          && result.missing == CP_BOARD_NONE && result.track_count == 0U && work.copper_count == 0U
          && work.nets[cp_board_net_find(&board_index, "A")].minimum == 0, "full: refused");
    check(check_all() && answer_of("A").state == CP_ROUTE_NET_OPEN, "full: the net is open");
}

/* A clearance above the limit of the router. The scene is refused by the router, not by the
 * board. */
static void test_refused_scene(void)
{
    if (!open_board(PAIR)) {
        return;
    }
    work.job.hole_to_hole = CP_ROUTE_MAX_SIZE_NM + 1;
    check(run_net("A") == CP_ROUTE_REFUSED && cp_text_is(error.reason, "limit_exceeded")
          && result.missing == CP_BOARD_NONE && work.copper_count == 0U, "scene: too large");
}

/* With more copper than ends, a missing way is no proof. The pad 1 is in a closed box, or in an
 * area without tracks. */
#define BOX(left, right, top, bottom) \
    TRACK(left " " top, right " " top, "0.2", "F.Cu", "B", UUID("01")) \
    TRACK(right " " top, right " " bottom, "0.2", "F.Cu", "B", UUID("02")) \
    TRACK(right " " bottom, left " " bottom, "0.2", "F.Cu", "B", UUID("03")) \
    TRACK(left " " bottom, left " " top, "0.2", "F.Cu", "B", UUID("04"))

static void test_many_ends(void)
{
    static char body[TEXT_CAP - 4096];
    static const char line[] = "(segment (start 32 5) (end 33 5) (width .2) (layer F.Cu) (net A))";
    static const char *const boxes[2] = {BOX("8", "12", "13", "17"), "(zone (net 0) (layer \"F.Cu\")"
        " (uuid \"" UUID("f2") "\") (hatch edge 0.5) (keepout (tracks not_allowed) (vias allowed)"
        " (pads allowed) (copperpour allowed) (footprints allowed)) (polygon (pts (xy 9 14)"
        " (xy 11 14) (xy 11 16) (xy 9 16))))"};
    for (uint32_t i = 0U; i < 4U; ++i) {
        const bool more = (bool)(i >= 2U);
        const uint32_t count = more ? (uint32_t)CP_ROUTE_MAX_ENDS + 8U : 8U;
        const CpRouteReason reason = i % 2U == 0U ? CP_ROUTE_NO_WAY : CP_ROUTE_END_CLOSED;
        CpText out;
        CpRouteBoardNet net;
        cp_text_init(&out, body, sizeof body);
        cp_text_add(&out, PAIR PART("35 20", SMD("1", "0 0", "1 1", "C") SMD("2", "0 6", "1 1", "C")));
        cp_text_add(&out, boxes[i % 2U]);
        for (uint32_t k = 0U; k < count; ++k) {
            cp_text_add(&out, line);
        }
        check(!out.failed, "ends: the text is complete");
        if (!open_board(body)) {
            continue;
        }
        net = net_named("A");
        net.no_vias = true;
        check(run(&net) == CP_ROUTE_PARTIAL && work.ends_left_out == more
              && result.reason == (more ? CP_ROUTE_WORK_LIMIT : reason)
              && (result.step == 0) == more && result.missing == 1U,
              more ? "ends: more than the limit" : "ends: some tracks");
        check(run_net("C") == CP_ROUTE_COMPLETE && !work.ends_left_out, "ends: another net");
    }
}

/* A net with more pieces than the limit is refused. */
static void test_many_pieces(void)
{
    if (!open_board(PAIR TRACK("5 5", "8 5", "0.2", "F.Cu", "A", UUID("01")))) {
        return;
    }
    work.piece_capacity = 3U;
    check(run_net("A") == CP_ROUTE_COMPLETE, "pieces: just sufficient");
    cp_route_board_remove(&work, cp_board_net_find(&board_index, "A"));
    work.piece_capacity = 2U;
    check(run_net("A") == CP_ROUTE_REFUSED && cp_text_is(error.reason, "limit_exceeded"),
          "pieces: too many");
    /* The new copper of the net needs a place too. */
    work.piece_capacity = 3U;
    check(run_net("A") == CP_ROUTE_COMPLETE && work.copper_count > 0U
          && run_net("A") == CP_ROUTE_REFUSED && cp_text_is(error.reason, "limit_exceeded"),
          "pieces: too many with the new copper");
}

/* A net with more separate parts than the limit needs the names of its pads. */
static void test_many_parts(void)
{
    enum { PADS = CP_ROUTE_MAX_GROUPS + 1 };
    static char body[TEXT_CAP / 8];
    static uint32_t pads[PADS];
    CpText out;
    cp_text_init(&out, body, sizeof body);
    cp_text_add(&out, "(footprint \"T:P\" (layer \"F.Cu\") (at 0 0)");
    for (uint32_t i = 0U; i < (uint32_t)PADS; ++i) {
        cp_text_add(&out, "(pad \"");
        cp_text_uint(&out, i + 1U);
        cp_text_add(&out, "\" smd rect (at ");
        cp_text_uint(&out, 3U + i % 12U * 3U);
        cp_text_char(&out, ' ');
        cp_text_uint(&out, 3U + i / 12U * 3U);
        cp_text_add(&out, ") (size 1 1) (layers \"F.Cu\") (net \"A\"))");
        pads[i] = i;
    }
    cp_text_char(&out, ')');
    if (out.failed || !open_board(body)) {
        check(false, "parts: the board");
        return;
    }
    check(run_net("A") == CP_ROUTE_REFUSED && cp_text_is(error.reason, "limit_exceeded")
          && work.copper_count == 0U, "parts: too many");
    CpRouteBoardNet net = net_named("A");
    net.pads = pads;
    net.pad_count = (uint32_t)PADS;
    check(run(&net) == CP_ROUTE_REFUSED && cp_text_is(error.reason, "invalid_route_pad"),
          "parts: too many pads");
    net.pad_count = 2U;
    check(run(&net) == CP_ROUTE_COMPLETE && result.connections == 1U, "parts: two of them");
}

/* An item that has no place in the array is not lost silently. */
static void test_full_items(void)
{
    if (!open_board(PAIR)) {
        return;
    }
    /* The areas against vias in the two pads need two more items. */
    work.item_capacity = work.board_items + 2U;
    check(route_net("A") == CP_ROUTE_COMPLETE && !work.full, "items: just sufficient");
    work.item_capacity = work.board_items + 1U;
    check(run_net("A") == CP_ROUTE_REFUSED && cp_text_is(error.reason, "limit_exceeded")
          && work.full, "items: one is missing");
}

void test_answers(void)
{
    test_not_checked();
    test_no_space_for_check();
    test_refused_nets();
    test_tuned_net();
    test_open_net();
    test_small_contact();
    test_joined_pads();
    test_zone_connection();
    test_joined_by_zone();
    test_ring_doubt();
    test_ring_places();
    test_ring_at_opening();
    test_flat_side();
    test_least_distances();
    test_ring_of_via();
    test_ring_of_vague_pad();
    test_ring_memory();
    test_ring_route();
    test_ring_work();
    test_join_work();
    test_many_arcs();
    test_refused_copper();
    test_track_in_plane();
    test_complete_with_doubt();
    test_board_short();
    test_contacts();
    test_clearance_of_group();
    test_unlocked_job();
    test_custom_rules();
    test_narrow_tracks();
    test_two_widths();
    test_no_space_for_copper();
    test_refused_scene();
    test_many_ends();
    test_many_pieces();
    test_many_parts();
    test_full_items();
}
