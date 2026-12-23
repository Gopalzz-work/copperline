#include "../src/board_batch.h"
#include "../src/board_workspace.h"
#include "../src/route_board.h"
#include "../src/route_board_move.h"
#include "../src/text.h"

#include <stdio.h>
#include <string.h>

/* The local router on small KiCad boards. The board has a size of 40 mm x 30 mm and
 * four copper layers. The net class Default has a clearance of 0.2 mm, tracks of 0.25 mm
 * and vias of 0.8 mm with a hole of 0.4 mm. The net HV has a clearance of 1 mm. */

#define MM(value) ((int32_t)((value) * 1000000.0 + ((value) < 0.0 ? -0.5 : 0.5)))
#define PART(at, inside) "(footprint \"T:P\" (layer \"F.Cu\") (at " at ") " inside ")"
#define SMD(name, at, size, net) "(pad \"" name "\" smd rect (at " at ") (size " size \
    ") (layers \"F.Cu\") (net \"" net "\"))"
#define HOLE(name, at, net) "(pad \"" name "\" thru_hole circle (at " at ") (size 1.6 1.6)" \
    " (drill 0.8) (layers \"*.Cu\") (net \"" net "\"))"
#define TRACK(from, to, width, layer, net, uuid) "(segment (start " from ") (end " to \
    ") (width " width ") (layer \"" layer "\") (net \"" net "\") (uuid \"" uuid "\"))"
#define UUID(end) "00000000-0000-4000-8000-0000000000" end
/* Two pads of the net A at (10, 15) and (30, 15). */
#define PAIR PART("20 15", SMD("1", "-10 0", "1 1", "A") SMD("2", "10 0", "1 1", "A"))
#define FILLED(net, layer, extra) "(zone (net \"" net "\") (layer \"" layer "\") (uuid \"" \
    UUID("f1") "\") (hatch edge 0.5) " extra "(connect_pads (clearance 0.2))" \
    " (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))" \
    " (polygon (pts (xy 18 0.5) (xy 22 0.5) (xy 22 29.5) (xy 18 29.5)))" \
    " (filled_polygon (layer \"" layer "\") (pts (xy 18 0.5) (xy 22 0.5) (xy 22 29.5) (xy 18 29.5))))"

enum {
    TEXT_CAP = 131072,
    INDEX_BYTES = 4194304,
    WORK_BYTES = 8388608,
    TRACKS = 256,
    VIAS = 64,
    NEW_COPPER = 256,
    NAME_BYTES = 1024
};

static union {
    double align;
    uint64_t number;
    unsigned char bytes[INDEX_BYTES];
} index_memory;
static union {
    uint64_t align;
    unsigned char bytes[WORK_BYTES];
} job_memory;
static union {
    uint64_t align;
    unsigned char bytes[WORK_BYTES];
} work_memory;
static union {
    uint64_t align;
    unsigned char bytes[CP_ROUTE_MEMORY];
} search_memory;
static char text[TEXT_CAP];
static char edit_memory[TEXT_CAP];
static CpBoardWorkspace workspace;
static CpBoardIndex board_index;
static CpDsnRules rules;
static CpDsnBoard board;
static CpRouteBoard work;
static CpRouteTrack tracks[TRACKS];
static CpRouteVia vias[VIAS];
static CpRouteResult result;
static CpError error;
static int failures;

static void check(bool ok, const char *label)
{
    if (!ok) {
        (void)printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
        ++failures;
    }
}

static void append(size_t *len, const char *part)
{
    const size_t count = strlen(part);
    if (*len + count < sizeof text) {
        (void)memcpy(&text[*len], part, count + 1U);
        *len += count;
    } else {
        check(false, "the text of the test is too long");
    }
}

static const char PROJECT[] = "{\"board\":{\"design_settings\":{\"rules\":{"
    "\"min_clearance\":0.1,\"min_track_width\":0.15,\"min_via_diameter\":0.5,"
    "\"min_through_hole_diameter\":0.3,\"min_via_annular_width\":0.1,"
    "\"min_copper_edge_clearance\":0.3,\"min_hole_clearance\":0.25,"
    "\"min_hole_to_hole\":0.25}}},\"net_settings\":{\"meta\":{\"version\":5},\"classes\":["
    "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.25,\"via_diameter\":0.8,"
    "\"via_drill\":0.4,\"priority\":2147483647},"
    "{\"name\":\"HV\",\"clearance\":1.0,\"track_width\":0.5,\"via_diameter\":0.8,"
    "\"via_drill\":0.4,\"priority\":0}],"
    "\"netclass_patterns\":[{\"netclass\":\"HV\",\"pattern\":\"HV\"}]}}";

static bool index_text(size_t len)
{
    workspace.data = text;
    workspace.capacity = sizeof text;
    workspace.len = len;
    workspace.index = index_memory.bytes;
    workspace.index_size = sizeof index_memory.bytes;
    workspace.hash = cp_board_hash_start();
    cp_hash_fnv1a_update(&workspace.hash, (const unsigned char *)text, len);
    return cp_board_index_build(&board_index, &workspace, &error);
}

static bool open_text(const char *body)
{
    size_t len = 0U;
    append(&len, "(kicad_pcb (version 20260206) (generator \"pcbnew\")"
                 " (generator_version \"10.0\") (general (thickness 1.6)) (paper \"A4\")"
                 " (layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" power)"
                 " (2 \"B.Cu\" signal) (1 \"F.Mask\" user) (3 \"B.Mask\" user)"
                 " (5 \"F.SilkS\" user) (25 \"Edge.Cuts\" user))\n(setup (pad_to_mask_clearance 0))"
                 "(gr_rect (start 0 0) (end 40 30) (stroke (width 0.1) (type solid))"
                 " (fill no) (layer \"Edge.Cuts\"))");
    append(&len, body);
    append(&len, ")\n");
    return index_text(len);
}

static CpRouteBoardOptions usual_options(void)
{
    CpRouteBoardOptions options = {0};
    options.new_capacity = (uint32_t)NEW_COPPER;
    options.minimums = rules.minimums;
    return options;
}

static bool open_index(const CpRouteBoardOptions *options)
{
    const CpDsnBoardRequest request = {NULL, {{0U, 0U}}, true};
    const CpDsnMemory space = {job_memory.bytes, sizeof job_memory.bytes};
    const CpRouteMemory memory = {work_memory.bytes, sizeof work_memory.bytes};
    return cp_dsn_board_job(&board_index, &rules, &request, &space, &board, &error)
        && cp_route_board_open(&work, &board_index, &rules, &board, options, &memory, &error);
}

static bool open_with(const char *body, const CpRouteBoardOptions *options)
{
    cp_error_clear(&error);
    const bool opened = open_text(body) && open_index(options);
    check(opened, "the test board does not open");
    return opened;
}

static bool open_board(const char *body)
{
    const CpRouteBoardOptions options = usual_options();
    return open_with(body, &options);
}

static CpRouteBoardNet net_named(const char *name)
{
    CpRouteBoardNet net = {0};
    net.net = cp_board_net_find(&board_index, name);
    return net;
}

static CpRouteOutcome route(const CpRouteBoardNet *net)
{
    const CpRouteMemory memory = {search_memory.bytes, sizeof search_memory.bytes};
    const CpRouteResult empty = {0};
    result = empty;
    result.tracks = tracks;
    result.track_capacity = (uint32_t)TRACKS;
    result.vias = vias;
    result.via_capacity = (uint32_t)VIAS;
    cp_error_clear(&error);
    if (!cp_route_board_net(&work, net, &error)) {
        return CP_ROUTE_REFUSED;
    }
    return cp_route_connect(&work.scene, &work.rule, &memory, &result);
}

static CpRouteOutcome route_net(const char *name)
{
    const CpRouteBoardNet net = net_named(name);
    return route(&net);
}

/* Route on the front only. This is much faster than a search on four layers. */
static bool route_in_front(const char *name)
{
    CpRouteBoardNet net = net_named(name);
    net.layers = 1U;
    net.no_vias = true;
    return (bool)(route(&net) == CP_ROUTE_COMPLETE);
}

static void expect_refusal(const CpRouteBoardNet *net, const char *reason, const char *label)
{
    cp_error_clear(&error);
    const bool made = cp_route_board_net(&work, net, &error);
    check((bool)(!made && cp_text_is(error.reason, reason)), label);
}

/* ---- Routes --------------------------------------------------------------- */

/* The smallest distance of the new tracks to a shape. */
static int64_t distance_to_shape(const CpGeomShape *shape)
{
    int64_t best = INT64_MAX;
    for (uint32_t i = 0U; i < result.track_count; ++i) {
        const CpBoardPoint ends[2] = {result.tracks[i].from, result.tracks[i].to};
        const CpGeomShape one = {ends, 2U, result.tracks[i].width / 2, false};
        CpGeomGap gap = {0};
        if (cp_geom_distance(&one, shape, &gap) == CP_GEOM_OK && gap.distance < best) {
            best = gap.distance;
        }
    }
    return best;
}

/* The smallest distance of the new tracks to the middle line between two points. */
static int64_t distance_to(CpBoardPoint from, CpBoardPoint to)
{
    const CpBoardPoint line[2] = {from, to};
    const CpGeomShape wall = {line, 2U, 0, false};
    return distance_to_shape(&wall);
}

static CpBoardPoint at(double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBoardPoint point = {MM(x), MM(y)};
    return point;
}

static void test_plain(void)
{
    if (!open_board(PAIR)) {
        return;
    }
    check(route_net("A") == CP_ROUTE_COMPLETE && result.connections == 1U, "plain: complete");
    check(result.track_count == 1U && result.via_count == 0U
          && result.length == (int64_t)MM(20.0) && result.tracks[0].width == MM(0.25),
          "plain: one straight track with the width of the net class");
    /* One item for each side of the edge and each pad. */
    check(work.scene.item_count == 4U + 2U + 2U, "plain: the items");
}

/* The clearance of the net class of the other net is larger. */
static void test_class_clearance(void)
{
    static const char wall[] = PAIR
        TRACK("20 1", "20 20", "0.3", "F.Cu", "HV", UUID("01"))
        TRACK("20 1", "20 29", "0.3", "In1.Cu", "HV", UUID("02"))
        TRACK("20 1", "20 29", "0.3", "B.Cu", "HV", UUID("03"));
    if (!open_board(wall)) {
        return;
    }
    check(route_net("A") == CP_ROUTE_COMPLETE && result.via_count == 0U, "class: complete");
    const int64_t distance = distance_to(at(20.0, 1.0), at(20.0, 20.0)) - (int64_t)MM(0.15);
    check(distance >= (int64_t)MM(1.0) && distance <= (int64_t)MM(1.05),
          "class: the clearance of the other net");
}

/* The wide net keeps its own clearance to a net with a small one. */
static void test_own_clearance(void)
{
    static const char wall[] =
        PART("20 15", SMD("1", "-10 0", "1 1", "HV") SMD("2", "10 0", "1 1", "HV"))
        TRACK("20 1", "20 20", "0.3", "F.Cu", "A", UUID("01"));
    CpRouteBoardNet net;
    if (!open_board(wall)) {
        return;
    }
    net = net_named("HV");
    net.no_vias = true;
    check(route(&net) == CP_ROUTE_COMPLETE && result.tracks[0].width == MM(0.5),
          "own: complete with the width of the net class");
    const int64_t distance = distance_to(at(20.0, 1.0), at(20.0, 20.0)) - (int64_t)MM(0.15);
    check(distance >= (int64_t)MM(1.0) && distance <= (int64_t)MM(1.05), "own: the clearance");
}

/* The copper without a net has a small clearance. The net keeps its own one. */
static void test_area_clearance(void)
{
    static const char wall[] =
        PART("20 15", SMD("1", "-10 0", "1 1", "HV") SMD("2", "10 0", "1 1", "HV"))
        "(gr_line (start 20 1) (end 20 20) (stroke (width 1) (type solid)) (layer \"F.Cu\")"
        " (uuid \"" UUID("a4") "\"))";
    if (!open_board(wall)) {
        return;
    }
    check(route_in_front("HV"), "area: complete");
    const int64_t distance = distance_to(at(20.0, 1.0), at(20.0, 20.0)) - (int64_t)MM(0.5);
    check(distance >= (int64_t)MM(1.0) && distance <= (int64_t)MM(1.1), "area: the clearance");
}

/* The router stays 0.3 mm from the edge and from a hole in the board. */
#define SLOT(top, bottom) PAIR "(gr_rect (start 19 " top ") (end 21 " bottom \
    ") (stroke (width 0.1) (type solid)) (fill no) (layer \"Edge.Cuts\"))"

static void test_board_edge(void)
{
    if (open_board(SLOT("0.84", "29.16"))) {
        check(!route_in_front("A") && result.reason == CP_ROUTE_NO_WAY,
              "edge: 0.84 mm is not sufficient");
        check(result.blocker_count == 1U
              && cp_route_board_object(&work, result.blockers[0]).kind == CP_ROUTE_ON_EDGE,
              "edge: the edge is in the way");
    }
    if (open_board(SLOT("1.1", "29.9"))) {
        check(route_in_front("A"), "edge: 1.1 mm is sufficient");
    }
}

/* ---- Items ------------------------------------------------------------------- */

/* The item with this number of its kind and net, or an empty item. */
static CpRouteItem item_of(CpRouteKind kind, uint32_t net, uint32_t number)
{
    CpRouteItem item = {0};
    uint32_t place = 0U;
    for (uint32_t i = 0U; i < work.scene.item_count; ++i) {
        if (work.items[i].kind == kind && work.items[i].net == net) {
            item = place == number ? work.items[i] : item;
            place++;
        }
    }
    check(place > number, "items: the item is missing");
    return item;
}

static bool is_point(const CpRouteItem *item, uint32_t number, CpBoardPoint point)
{
    return (bool)(number < item->shape.count && item->shape.points[number].x == point.x
                  && item->shape.points[number].y == point.y);
}

/* The values of a pad with an oval hole, a pad with its own clearance, a track with an odd
 * width, a via and a zone. */
static void test_items(void)
{
    static const char body[] =
        PART("10 10 90", "(pad \"1\" thru_hole oval (at 0 0 90) (size 3 1.5) (drill oval 2 0.8)"
                         " (layers \"*.Cu\") (net \"A\"))"
                         "(pad \"2\" smd rect (at 0 -8 90) (size 1 1) (layers \"F.Cu\") (net \"A\")"
                         " (clearance 0.7))")
        PART("30 25", "(pad \"1\" smd circle (at 0 0) (size 1.000001 1.000001)"
                      " (layers \"F.Cu\") (net \"E\"))")
        TRACK("5 5", "8 5", "0.250001", "In1.Cu", "B", UUID("01"))
        "(via (at 35 5) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"C\")"
        " (uuid \"" UUID("03") "\"))"
        "(zone (net \"D\") (layer \"In2.Cu\") (uuid \"" UUID("f1") "\") (hatch edge 0.5)"
        " (connect_pads (clearance 0.9)) (min_thickness 0.25)"
        " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
        " (polygon (pts (xy 18 1) (xy 22 1) (xy 22 29))) (filled_polygon (layer \"In2.Cu\")"
        " (pts (xy 18 1) (xy 22 1) (xy 22 29))))";
    if (!open_board(body)) {
        return;
    }
    const uint32_t net = cp_board_net_find(&board_index, "A");
    const CpRouteItem hole = item_of(CP_ROUTE_HOLE, net, 0U);
    check(hole.shape.count == 2U && hole.shape.radius == MM(0.4) && hole.layers == 15U
          && hole.clearance == MM(0.25) && is_point(&hole, 0U, at(10.0, 10.6))
          && is_point(&hole, 1U, at(10.0, 9.4)), "items: an oval hole that is turned");
    check(item_of(CP_ROUTE_COPPER, net, 1U).clearance == MM(0.7), "items: the clearance of a pad");
    const CpRouteItem track = item_of(CP_ROUTE_COPPER, cp_board_net_find(&board_index, "B"), 0U);
    check(track.shape.radius == 125001 && track.layers == 2U && track.clearance == MM(0.2)
          && is_point(&track, 0U, at(5.0, 5.0)) && is_point(&track, 1U, at(8.0, 5.0)),
          "items: a track with an odd width");
    check(item_of(CP_ROUTE_COPPER, cp_board_net_find(&board_index, "E"), 0U).shape.radius
              == 500001, "items: a round pad with an odd size");
    const uint32_t other = cp_board_net_find(&board_index, "C");
    check(item_of(CP_ROUTE_COPPER, other, 0U).shape.radius == MM(0.4)
          && item_of(CP_ROUTE_COPPER, other, 0U).layers == 15U
          && item_of(CP_ROUTE_HOLE, other, 0U).shape.radius == MM(0.2), "items: a via");
    const CpRouteItem fill = item_of(CP_ROUTE_COPPER, cp_board_net_find(&board_index, "D"), 0U);
    check(fill.shape.filled && fill.shape.count == 3U && fill.layers == 4U
          && fill.clearance == MM(0.9), "items: the copper of a zone");
}

/* An area can forbid only tracks or only vias. */
#define KEEPOUT(tracks, vias, x) "(zone (net 0) (layer \"F.Cu\") (uuid \"" UUID("f2") \
    "\") (hatch edge 0.5) (keepout (tracks " tracks ") (vias " vias ") (pads allowed)" \
    " (copperpour allowed) (footprints allowed)) (polygon (pts (xy " x " 5) (xy " x "0 5)" \
    " (xy " x "0 9))))"

static void test_areas(void)
{
    if (!open_board(KEEPOUT("not_allowed", "allowed", "1")
                    KEEPOUT("allowed", "not_allowed", "2"))) {
        return;
    }
    const CpRouteItem tracks_only = item_of(CP_ROUTE_AREA, CP_BOARD_NONE, 0U);
    const CpRouteItem vias_only = item_of(CP_ROUTE_AREA, CP_BOARD_NONE, 1U);
    check(tracks_only.no_tracks && !tracks_only.no_vias && !vias_only.no_tracks
          && vias_only.no_vias, "areas: only tracks, or only vias");
    check(tracks_only.layers == 1U && tracks_only.shape.count == 3U, "areas: the shape");
}

/* Also without a clearance to the edge, no track goes through the edge. */
static void test_no_edge_clearance(void)
{
    const CpRouteBoardOptions options = usual_options();
    const CpRouteMemory memory = {work_memory.bytes, sizeof work_memory.bytes};
    if (!open_board(SLOT("0.05", "29.95"))) {
        return;
    }
    board.job.edge_clearance = 0;
    check(cp_route_board_open(&work, &board_index, &rules, &board, &options, &memory, &error)
          && !route_in_front("A"), "edge: no clearance");
}

/* ---- Openings of the solder mask --------------------------------------------- */

#define MASK_LINE(from, to, layer) "(gr_line (start " from ") (end " to \
    ") (stroke (width 1) (type solid)) (layer \"" layer "\") (uuid \"" UUID("a1") "\"))"
#define MASK_BOX(from, to) "(gr_rect (start " from ") (end " to \
    ") (stroke (width 0) (type solid)) (fill yes) (layer \"F.Mask\") (uuid \"" UUID("a2") "\"))"

/* The new tracks are so far from the line of an opening with a width of 1 mm. */
static bool is_beside_line(double least)
{
    const int64_t distance = distance_to(at(20.0, 1.0), at(20.0, 20.0)) - (int64_t)MM(0.5);
    return (bool)(distance >= (int64_t)MM(least) && distance <= (int64_t)MM(least + 0.1));
}

static void test_mask_line(void)
{
    CpRouteBoardOptions options = usual_options();
    if (open_board(PAIR MASK_LINE("20 1", "20 20", "F.Mask"))) {
        check(route_in_front("A") && is_beside_line(0.005), "mask: around an opening");
    }
    options.mask_clearance = MM(0.3);
    if (open_with(PAIR MASK_LINE("20 1", "20 20", "F.Mask"), &options)) {
        check(route_in_front("A") && is_beside_line(0.305), "mask: the distance of the board");
    }
    if (open_board(PAIR MASK_LINE("20 1", "20 20", "B.Mask"))) {
        CpRouteBoardNet net = net_named("A");
        check(route(&net) == CP_ROUTE_COMPLETE && result.track_count == 1U,
              "mask: an opening on the other side");
        net.layers = 1U << 3U;
        net.via_in_pad = true;
        check(route(&net) == CP_ROUTE_COMPLETE && result.via_count == 2U && is_beside_line(0.005),
              "mask: a track on the other side");
    }
    if (open_board(PAIR MASK_LINE("20 0", "20 30", "F.Mask"))) {
        check(!route_in_front("A") && result.reason == CP_ROUTE_NO_WAY, "mask: closed");
        const CpRouteObject object = cp_route_board_object(&work, result.blockers[0]);
        check(result.blocker_count == 1U && object.kind == CP_ROUTE_ON_BOARD
              && object.ref.kind == CP_BOARD_KIND_SHAPE
              && board_index.shapes[object.ref.index].layer
                  == cp_board_layer_find(&board_index, "F.Mask"), "mask: the opening is named");
        check(route_net("A") == CP_ROUTE_COMPLETE && result.via_count == 2U,
              "mask: below the opening");
    }
    if (open_board(PAIR MASK_LINE("100 1", "100 20", "F.Mask")
                   "(gr_line (start 20 1) (end 20 20) (stroke (width 1) (type solid))"
                   " (layer \"F.SilkS\") (uuid \"" UUID("a3") "\"))")) {
        check(work.mask_count == 0U, "mask: only openings on the board");
    }
}

/* The opening has copper of the net A. The net B cannot use it. */
static void test_mask_with_copper(void)
{
    static const char body[] = PAIR
        PART("20 14", SMD("1", "-15 0", "0.5 0.5", "B") SMD("2", "15 0", "0.5 0.5", "B"))
        MASK_BOX("8 13", "12 17");
    const CpBoardPoint corners[4] = {at(8.0, 13.0), at(12.0, 13.0), at(12.0, 17.0), at(8.0, 17.0)};
    const CpGeomShape opening = {corners, 4U, 0, true};
    if (!open_board(body)) {
        return;
    }
    check(route_net("A") == CP_ROUTE_COMPLETE && result.track_count == 1U,
          "mask: out of an opening with a pad of the net");
    check(route_in_front("B") && distance_to_shape(&opening) >= (int64_t)MM(0.005),
          "mask: around the opening of another net");
    check(route_net("A") == CP_ROUTE_COMPLETE && result.track_count == 1U,
          "mask: the opening is open again");
}

/* A pad and a zone without copper are openings too. */
static void test_mask_objects(void)
{
    static const char pad[] = PAIR PART("20 15", "(pad \"\" smd circle (at 0 0) (size 3 3)"
                                                 " (layers \"F.Mask\"))");
    const CpBoardPoint middle = at(20.0, 15.0);
    const CpGeomShape disc = {&middle, 1U, MM(1.5), false};
    if (open_board(pad)) {
        const int64_t distance = route_in_front("A") ? distance_to_shape(&disc) : 0;
        check(distance >= (int64_t)MM(0.005) && distance <= (int64_t)MM(0.105),
              "mask: around a pad without copper");
    }
    if (open_board(PAIR FILLED("", "F.Mask", ""))) {
        check(!route_in_front("A") && result.blocker_count == 1U
              && cp_route_board_object(&work, result.blockers[0]).ref.kind == CP_BOARD_KIND_ZONE,
              "mask: a zone");
    }
}

/* An opening beside a pad of the net is closed for tracks and vias, also when the boxes of
 * both overlap. A pad can have several openings. */
static void test_mask_beside(void)
{
    static const char pad[] = PAIR PART("20 15",
        "(pad \"\" smd custom (at 0 0) (size 1 1) (layers \"F.Mask\") (options"
        " (clearance outline) (anchor circle)) (primitives (gr_circle (center 0 3) (end 0.5 3)"
        " (width 0) (fill yes)) (gr_circle (center 0 6) (end 0.5 6) (width 0) (fill yes))))");
    if (open_board(PAIR MASK_LINE("9 20", "13 12", "F.Mask"))) {
        const CpRouteBoardNet net = net_named("A");
        check(cp_route_board_net(&work, &net, &error) && work.mask_count == 1U
              && work.items[work.mask_first].no_tracks && work.items[work.mask_first].no_vias,
              "mask: an opening beside a pad");
    }
    if (open_board(pad)) {
        check(work.mask_count == 3U, "mask: a pad with three openings");
    }
}

/* A pad with copper and a rule area are no openings. Copper on another layer does not open an
 * opening for the net. */
static void test_mask_others(void)
{
    static const char pads[] = PART("20 15",
        "(pad \"1\" smd rect (at -10 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"A\"))"
        "(pad \"2\" smd rect (at 10 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\") (net \"A\"))")
        "(zone (net 0) (layers \"F.Cu\" \"F.Mask\") (uuid \"" UUID("f2") "\") (hatch edge 0.5)"
        " (keepout (tracks allowed) (vias not_allowed) (pads allowed) (copperpour allowed)"
        " (footprints allowed)) (polygon (pts (xy 18 14) (xy 22 14) (xy 22 16) (xy 18 16))))";
    if (open_board(pads)) {
        check(work.mask_count == 0U && route_net("A") == CP_ROUTE_COMPLETE
              && result.track_count == 1U, "mask: no openings");
    }
    if (open_board(PAIR MASK_LINE("20 1", "20 20", "F.Mask")
                   TRACK("19 15", "21 15", "0.25", "B.Cu", "A", UUID("01")))) {
        check(route_in_front("A") && is_beside_line(0.005), "mask: copper on the other side");
    }
}

/* The points of an opening need memory. */
static void test_mask_memory(void)
{
    const CpRouteBoardOptions options = usual_options();
    if (!open_board(PAIR MASK_BOX("8 13", "12 17"))) {
        return;
    }
    const CpRouteMemory least = {work_memory.bytes, work.memory_used};
    const CpRouteMemory less = {work_memory.bytes, work.memory_used - sizeof(CpBoardPoint)};
    check(cp_route_board_open(&work, &board_index, &rules, &board, &options, &least, &error)
          && work.mask_count == 1U, "mask: sufficient memory");
    check(!cp_route_board_open(&work, &board_index, &rules, &board, &options, &less, &error)
          && cp_text_is(error.reason, "limit_exceeded"), "mask: not sufficient memory");
}

/* ---- Vias ------------------------------------------------------------------ */

static const char WALL[] =
    TRACK("20 0.5", "20 29.5", "0.3", "F.Cu", "B", UUID("01"));

static void test_vias(void)
{
    char body[4096];
    CpText out;
    cp_text_init(&out, body, sizeof body);
    cp_text_add(&out, PAIR);
    cp_text_add(&out, WALL);
    if (!open_board(body)) {
        return;
    }
    check(route_net("A") == CP_ROUTE_COMPLETE && result.via_count == 2U
          && work.rule.via_size == MM(0.8) && work.rule.via_drill == MM(0.4), "vias: two vias");
    CpRouteBoardNet net = net_named("A");
    net.via_size = MM(0.6);
    net.via_drill = MM(0.3);
    check(route(&net) == CP_ROUTE_COMPLETE && work.rule.via_size == MM(0.6)
          && work.rule.via_drill == MM(0.3), "vias: the via of the request");
    net.no_vias = true;
    check(route(&net) == CP_ROUTE_PARTIAL && result.reason == CP_ROUTE_NO_WAY, "vias: no vias");
    const CpRouteObject object = cp_route_board_object(&work, result.blockers[0]);
    check(result.blocker_count == 1U && object.kind == CP_ROUTE_ON_BOARD
          && object.ref.kind == CP_BOARD_KIND_TRACK && object.ref.index == 0U,
          "vias: the track is in the way");
}

/* A new via keeps the distance of the options to a pad without a hole of its net. */
static void test_via_beside_pad(void)
{
    static const char holes[] =
        PART("20 15", HOLE("1", "-10 0", "A") HOLE("2", "10 0", "A"));
    CpRouteBoardOptions options = usual_options();
    options.via_to_pad = MM(0.7);
    if (open_with(PAIR TRACK("20 0.5", "20 29.5", "0.3", "F.Cu", "B", UUID("01")), &options)) {
        check(route_net("A") == CP_ROUTE_COMPLETE && result.via_count == 2U, "pad: two vias");
        /* The pad has a half width of 0.5 mm, and the via a radius of 0.4 mm. */
        check(vias[0].at.x >= MM(11.6) && vias[1].at.x <= MM(28.4), "pad: the vias are beside it");
    }
    if (open_with(holes, &options)) {
        const uint32_t before = work.scene.item_count;
        const CpRouteBoardNet net = net_named("A");
        check(cp_route_board_net(&work, &net, &error) && work.scene.item_count == before,
              "pad: no distance to a pad with a hole");
    }
}

/* The only place for a via is in the pad. */
static void test_via_in_pad(void)
{
    static const char body[] =
        PART("20 15", SMD("1", "0 0", "1 1", "A") HOLE("2", "10 0", "A"))
        "(zone (net 0) (layer \"F.Cu\") (uuid \"" UUID("f2") "\") (hatch edge 0.5)"
        " (keepout (tracks not_allowed) (vias not_allowed) (pads allowed)"
        " (copperpour allowed) (footprints allowed)) (polygon (pts (xy 19.2 14.2)"
        " (xy 19.2 13) (xy 22 13) (xy 22 17) (xy 18 17) (xy 18 13) (xy 19.2 13)"
        " (xy 19.2 14.2) (xy 19.2 15.8) (xy 20.8 15.8) (xy 20.8 14.2))))";
    CpRouteBoardNet net;
    if (!open_board(body)) {
        return;
    }
    net = net_named("A");
    check(route(&net) == CP_ROUTE_PARTIAL, "pad: no via in the pad");
    net.via_in_pad = true;
    check(route(&net) == CP_ROUTE_COMPLETE && result.via_count == 1U, "pad: a via in the pad");
}

/* A via of the net itself, near the hole of a pad of another net and near one of its own:
 * the holes stay 0.25 mm from each other. */
static void test_hole_distance(void)
{
    static const char body[] =
        PART("20 15", SMD("1", "0 0", "0.4 0.4", "A") HOLE("2", "10 0", "A"))
        "(via (at 20 16.2) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"A\")"
        " (uuid \"" UUID("11") "\"))"
        TRACK("25 0.5", "25 29.5", "0.3", "F.Cu", "B", UUID("01"));
    bool far = true;
    if (!open_board(body)) {
        return;
    }
    check(route_net("A") == CP_ROUTE_COMPLETE, "holes: complete");
    for (uint32_t i = 0U; i < result.via_count; ++i) {
        const CpBoardPoint old = at(20.0, 16.2);
        const double x = (double)vias[i].at.x - (double)old.x;
        const double y = (double)vias[i].at.y - (double)old.y;
        far = (bool)(far && x * x + y * y >= (double)MM(0.65) * (double)MM(0.65));
    }
    check(far, "holes: the distance of two holes");
}

/* ---- Parts of a net --------------------------------------------------------- */

static uint32_t group_count(void)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < work.scene.end_count; ++i) {
        count = work.scene.ends[i].group >= count ? work.scene.ends[i].group + 1U : count;
    }
    return count;
}

static uint32_t groups_of(const char *body, const CpRouteBoardOptions *options)
{
    if (!open_with(body, options)) {
        return 0U;
    }
    const CpRouteBoardNet net = net_named("A");
    const bool made = cp_route_board_net(&work, &net, &error);
    check(made, "the net has a scene");
    return made ? group_count() : 0U;
}

static void test_parts(void)
{
    static const char joined[] = PAIR
        TRACK("10 15", "20 15", "0.25", "F.Cu", "A", UUID("01"))
        TRACK("20 15.2", "30 15", "0.25", "F.Cu", "A", UUID("02"));
    static const char apart[] = PAIR
        TRACK("10 15", "20 15", "0.25", "F.Cu", "A", UUID("01"))
        TRACK("20 15.3", "30 15.3", "0.25", "F.Cu", "A", UUID("02"));
    static const char layers[] = PAIR
        TRACK("10 15", "20 15", "0.25", "F.Cu", "A", UUID("01"))
        TRACK("20 15", "30 15", "0.25", "In1.Cu", "A", UUID("02"));
    static const char arc[] = PAIR
        "(arc (start 10 15) (mid 20 5) (end 30 15) (width 0.25) (layer \"F.Cu\") (net \"A\")"
        " (uuid \"" UUID("03") "\"))";
    const CpRouteBoardOptions options = usual_options();
    check(groups_of(joined, &options) == 1U, "parts: tracks that overlap");
    check(route_net("A") == CP_ROUTE_COMPLETE && result.connections == 0U
          && result.track_count == 0U, "parts: a complete net needs nothing");
    check(groups_of(apart, &options) == 2U, "parts: tracks beside each other");
    check(route_net("A") == CP_ROUTE_COMPLETE && result.length < (int64_t)MM(1.0),
          "parts: a short connection between two tracks");
    check(groups_of(layers, &options) == 2U, "parts: tracks on two layers");
    check(groups_of(arc, &options) == 1U, "parts: an arc");
}

/* A zone connects the pads that touch its copper. A teardrop also connects, but no track
 * ends in it. */
#define COPPER_ZONE(net, extra, from, to) "(zone (net \"" net "\") (layer \"F.Cu\") (uuid \"" \
    UUID("f1") "\") (hatch edge 0.5) " extra "(min_thickness 0.25)" \
    " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts (xy " from \
    " 10) (xy " to " 10) (xy " to " 20) (xy " from " 20))) (filled_polygon (layer \"F.Cu\")" \
    " (pts (xy " from " 10) (xy " to " 10) (xy " to " 20) (xy " from " 20))))"

/* A zone that is less high. */
#define LOW_ZONE "(zone (net \"A\") (layer \"F.Cu\") (uuid \"" UUID("f2") "\") (hatch edge 0.5)" \
    " (connect_pads (clearance 0.2)) (min_thickness 0.25)" \
    " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))" \
    " (polygon (pts (xy 19 12) (xy 35 12) (xy 35 18) (xy 19 18)))" \
    " (filled_polygon (layer \"F.Cu\") (pts (xy 19 12) (xy 35 12) (xy 35 18) (xy 19 18))))"

static void test_zones(void)
{
    static const char joined[] =
        PAIR COPPER_ZONE("A", "(connect_pads (clearance 0.2)) ", "5", "35");
    static const char one_side[] =
        PAIR COPPER_ZONE("A", "(connect_pads (clearance 0.2)) ", "5", "25");
    static const char two_zones[] = PAIR
        COPPER_ZONE("A", "(connect_pads (clearance 0.2)) ", "5", "20")
        COPPER_ZONE("A", "(priority 1) (connect_pads (clearance 0.2)) ", "20", "35");
    static const char far_zones[] = PAIR
        COPPER_ZONE("A", "(connect_pads (clearance 0.2)) ", "5", "20")
        COPPER_ZONE("A", "(priority 1) (connect_pads (clearance 0.2)) ", "20.1", "35");
    static const char low_zone[] = PAIR LOW_ZONE
        COPPER_ZONE("A", "(connect_pads (clearance 0.2)) ", "5", "20");
    static const char high_zone[] = PAIR
        COPPER_ZONE("A", "(connect_pads (clearance 0.2)) ", "5", "20") LOW_ZONE;
    static const char no_zone[] =
        PART("20 15", "(pad \"1\" smd rect (at -10 0) (size 1 1) (layers \"F.Cu\")"
                      " (net \"A\") (zone_connect 0))" SMD("2", "10 0", "1 1", "A"))
        COPPER_ZONE("A", "(connect_pads (clearance 0.2)) ", "5", "35");
    static const char teardrop[] = PAIR
        COPPER_ZONE("A", "(attr (teardrop (type padvia))) (connect_pads yes (clearance 0)) ",
                    "9", "20");
    const CpRouteBoardOptions options = usual_options();
    check(groups_of(joined, &options) == 1U, "zones: a zone connects its pads");
    check(groups_of(two_zones, &options) == 1U, "zones: two zones that touch");
    check(groups_of(far_zones, &options) == 2U, "zones: two zones that do not touch");
    check(groups_of(low_zone, &options) == 1U && groups_of(high_zone, &options) == 1U,
          "zones: only one of them has a corner in the other");
    check(groups_of(one_side, &options) == 2U, "zones: a zone with one pad");
    check(route_net("A") == CP_ROUTE_COMPLETE && result.length < (int64_t)MM(5.5),
          "zones: the track ends in the zone");
    check(groups_of(no_zone, &options) == 2U, "zones: a pad that zones do not connect");
    check(groups_of(teardrop, &options) == 2U && work.scene.end_count == 2U,
          "zones: a teardrop is no end");
}

/* A zone of another net is an obstacle, except with through_zones. */
static void test_foreign_zone(void)
{
    static const char zone[] = PAIR FILLED("B", "F.Cu", "");
    static const char teardrop[] = PAIR FILLED("B", "F.Cu", "(attr (teardrop (type padvia))) ");
    CpRouteBoardOptions options = usual_options();
    CpRouteBoardNet net;
    for (int i = 0; i < 2; ++i) {
        options.through_zones = (bool)(i == 1);
        if (!open_with(zone, &options)) {
            return;
        }
        net = net_named("A");
        net.layers = 1U;
        check(route(&net) == (i == 1 ? CP_ROUTE_COMPLETE : CP_ROUTE_PARTIAL),
              "foreign zone: closed, or open with the option");
    }
    if (open_with(teardrop, &options)) {
        net = net_named("A");
        net.layers = 1U;
        check(route(&net) == CP_ROUTE_PARTIAL, "foreign zone: a teardrop is always closed");
        const CpRouteObject object = cp_route_board_object(&work, result.blockers[0]);
        check(object.kind == CP_ROUTE_ON_BOARD && object.ref.kind == CP_BOARD_KIND_ZONE,
              "foreign zone: the zone is in the way");
    }
}

/* Connect only the pads of the request. */
static void test_requested_pads(void)
{
    static const char body[] =
        PART("20 15", SMD("1", "-10 0", "1 1", "A") SMD("2", "10 0", "1 1", "A")
                      SMD("3", "0 10", "1 1", "A") SMD("4", "0 -10", "1 1", "B"));
    static const uint32_t two[2] = {0U, 2U};
    static const uint32_t foreign[2] = {0U, 3U};
    CpRouteBoardNet net;
    if (!open_board(body)) {
        return;
    }
    net = net_named("A");
    check(route(&net) == CP_ROUTE_COMPLETE && result.connections == 2U, "request: all pads");
    net.pads = two;
    net.pad_count = 2U;
    check(route(&net) == CP_ROUTE_COMPLETE && result.connections == 1U, "request: two pads");
    net.pads = foreign;
    expect_refusal(&net, "invalid_route_pad", "request: a pad of another net");
}

/* ---- Unused copper ----------------------------------------------------------- */

/* KiCad removes the copper of this pad from In1.Cu until a track touches the hole. Then the
 * copper is there again, and it must have its clearance too. */
#define UNUSED PART("20 15", \
    "(pad \"1\" thru_hole circle (at -10 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")" \
    " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))" \
    SMD("2", "10 0", "1 1", "A"))

static void test_unused_copper(void)
{
    static const char near[] = UNUSED
        TRACK("11.1 5", "11.1 25", "0.2", "In1.Cu", "B", UUID("01"));
    static const char far[] = UNUSED
        TRACK("11.4 5", "11.4 25", "0.2", "In1.Cu", "B", UUID("01"));
    const CpRouteBoardOptions options = usual_options();
    check(groups_of(near, &options) == 2U && (work.scene.ends[0].layers & 2U) == 0U,
          "unused copper: no space on In1.Cu");
    check(groups_of(far, &options) == 2U && (work.scene.ends[0].layers & 2U) == 2U,
          "unused copper: space on In1.Cu");
}

/* A track ends at the middle of the copper. When the hole is not there, the track does not
 * touch it. */
#define ASIDE(ends) PART("20 15", \
    "(pad \"1\" thru_hole circle (at -10 0) (size 2 2) (drill 0.8 (offset 1.6 0))" \
    " (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers " ends ") (net \"A\"))" \
    SMD("2", "10 0", "1 1", "A"))

static void test_hole_aside(void)
{
    const CpRouteBoardOptions options = usual_options();
    check(groups_of(ASIDE("yes"), &options) == 2U && work.scene.ends[0].layers == 9U,
          "unused copper: the hole is beside the copper");
    if (open_board(ASIDE("no"))) {
        const CpRouteBoardNet net = net_named("A");
        expect_refusal(&net, "invalid_route_pad", "unused copper: no layer for a track");
    }
}

/* The copper of a pad on the front is smaller than on the other layers. */
static void test_pad_layers(void)
{
    static const char body[] = PART("20 15",
        "(pad \"1\" thru_hole circle (at -10 0) (size 1.2 1.2) (drill 0.8) (layers \"*.Cu\")"
        " (net \"A\") (padstack (mode front_inner_back) (layer \"Inner\" (shape circle)"
        " (size 1 1)) (layer \"B.Cu\" (shape circle) (size 2 2))))"
        SMD("2", "10 0", "1 1", "A"));
    const CpRouteBoardOptions options = usual_options();
    check(groups_of(body, &options) == 2U && work.scene.ends[0].layers == 15U
          && work.scene.ends[0].shape.radius == MM(0.5), "a pad with other sizes on its layers");
}

/* On a layer without the copper of the pad, a track is connected only when it touches the
 * hole. */
static void test_unused_connection(void)
{
#define INSIDE(from) PART("20 15", \
        "(pad \"1\" thru_hole circle (at -10 0) (size 2 2) (drill 0.8) (layers \"*.Cu\")" \
        " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\"))" HOLE("2", "10 0", "A")) \
        TRACK(from, "30 15", "0.2", "In1.Cu", "A", UUID("01"))
    const CpRouteBoardOptions options = usual_options();
    check(groups_of(INSIDE("10.8 15"), &options) == 2U, "unused copper: beside the hole");
    check(groups_of(INSIDE("10.4 15"), &options) == 1U, "unused copper: in the hole");
#undef INSIDE
}

/* ---- Refusals ----------------------------------------------------------------- */

static void test_refusals(void)
{
    static const char body[] = PAIR
        "(gr_line (start 5 5) (end 8 5) (stroke (width 0.2) (type solid)) (layer \"F.Cu\")"
        " (net \"D\"))" PART("5 5", SMD("1", "0 0", "1 1", "D") SMD("2", "0 9", "1 1", "D"));
    CpRouteBoardNet net;
    if (!open_board(body)) {
        return;
    }
    net = net_named("D");
    expect_refusal(&net, "invalid_route_net", "refusal: a net with a drawn line");
    net.net = CP_BOARD_NONE;
    expect_refusal(&net, "invalid_route_net", "refusal: no net");
    net = net_named("A");
    net.min_width = MM(0.149);
    expect_refusal(&net, "invalid_route_width", "refusal: below the minimum of the board");
    net.min_width = MM(0.3);
    expect_refusal(&net, "invalid_route_width", "refusal: min_width above the width");
    net.min_width = MM(0.15);
    check(cp_route_board_net(&work, &net, &error), "refusal: the minimum is permitted");
    net.via_size = MM(0.5);
    net.via_drill = MM(0.3);
    check(cp_route_board_net(&work, &net, &error), "refusal: the smallest via is permitted");
    net.via_drill = MM(0.31);
    expect_refusal(&net, "invalid_route_via", "refusal: a ring that is too narrow");
    net.via_drill = MM(0.29);
    expect_refusal(&net, "invalid_route_via", "refusal: a hole that is too small");
    work.options.minimums.via_ring = 0;
    net.via_drill = MM(0.3);
    net.via_size = MM(0.49);
    expect_refusal(&net, "invalid_route_via", "refusal: a via that is too small");
}

static void test_limits(void)
{
    const CpRouteMemory small = {work_memory.bytes, 4096U};
    CpRouteBoardOptions options = usual_options();
    if (!open_board(PAIR)) {
        return;
    }
    check(!cp_route_board_open(&work, &board_index, &rules, &board, &options, &small, &error)
          && cp_text_is(error.reason, "limit_exceeded"), "limits: the memory is too small");
    options.via_to_pad = -1;
    check(!open_index(&options) && cp_text_is(error.reason, "invalid_route_options"),
          "limits: a negative distance");
    options.via_to_pad = 0;
    options.mask_clearance = -1;
    check(!open_index(&options) && cp_text_is(error.reason, "invalid_route_options"),
          "limits: a negative distance to the solder mask");
    options.mask_clearance = CP_ROUTE_MAX_SIZE_NM + 1;
    check(!open_index(&options) && cp_text_is(error.reason, "invalid_route_options"),
          "limits: a distance to the solder mask above the limit");
}

/* The local router has a limit for each distance. */
static void test_far_clearance(void)
{
    static const char body[] =
        PART("20 15", SMD("1", "-10 0", "1 1", "A")
                      "(pad \"2\" smd rect (at 10 0) (size 1 1) (layers \"F.Cu\") (net \"A\")"
                      " (clearance 20.000001))");
    const CpRouteBoardOptions options = usual_options();
    cp_error_clear(&error);
    check(open_text(body) && !open_index(&options) && cp_text_is(error.reason, "limit_exceeded")
          && work.item_count > 0U, "limits: a clearance above the limit");
}

/* ---- New copper ---------------------------------------------------------------- */

static CpBoardBatch batch;
static CpBoardOp ops[NEW_COPPER];
static CpObjectSpec specs[NEW_COPPER];
static char names[NAME_BYTES];

static bool save_copper(void)
{
    static CpBoardInfo info;
    CpRouteBoardEdits edits = {ops, specs, (uint32_t)NEW_COPPER, names, sizeof names, 0U};
    CpBatchRequest request = {0};
    if (!cp_route_board_edits(&work, &edits, &error)
        || !cp_board_read(text, workspace.len, NULL, &info, &error)) {
        return false;
    }
    request.board = &workspace;
    request.base = workspace.hash;
    request.info = &info;
    request.edits = ops;
    request.edit_count = edits.count;
    cp_board_batch_init(&batch, edit_memory, sizeof edit_memory);
    return cp_board_batch_plan(&batch, &request, &error)
        && cp_board_batch_apply(&batch, &workspace, &info, &error)
        && index_text(workspace.len);
}

/* Route two nets that cross. The second one goes around the first one, and both are on
 * the board after the edits. */
static void test_new_copper(void)
{
    static const char body[] = PAIR
        PART("20 15", SMD("1", "0 -10", "1 1", "B") SMD("2", "0 10", "1 1", "B"));
    const CpRouteBoardOptions options = usual_options();
    if (!open_board(body)) {
        return;
    }
    check(route_net("A") == CP_ROUTE_COMPLETE && cp_route_board_keep(&work, &result, &error)
          && work.copper_count == 1U, "new copper: the first net");
    CpRouteBoardNet net = net_named("B");
    net.layers = 1U;
    net.no_vias = true;
    check(route(&net) == CP_ROUTE_COMPLETE && result.track_count > 1U,
          "new copper: around the first net");
    net.layers = 0U;
    net.no_vias = false;
    check(route(&net) == CP_ROUTE_COMPLETE && cp_route_board_keep(&work, &result, &error),
          "new copper: the second net");
    check(route_net("A") == CP_ROUTE_COMPLETE && result.connections == 0U,
          "new copper: the first net is complete");
    const uint32_t count = work.copper_count;
    check(save_copper() && board_index.counts.tracks + board_index.counts.vias == count,
          "new copper: the edits");
    check(open_index(&options) && route_net("A") == CP_ROUTE_COMPLETE
          && result.connections == 0U && route_net("B") == CP_ROUTE_COMPLETE
          && result.connections == 0U, "new copper: both nets are complete on the board");
}

/* A via of the new copper has a net, a size and a hole on the board. */
static void test_new_via(void)
{
    if (!open_board(PAIR TRACK("20 0.5", "20 29.5", "0.3", "F.Cu", "B", UUID("01")))) {
        return;
    }
    check(route_net("A") == CP_ROUTE_COMPLETE && cp_route_board_keep(&work, &result, &error)
          && save_copper() && board_index.counts.vias == 2U, "new via: on the board");
    const CpBoardVia *via = &board_index.vias[0];
    check(via->net == cp_board_net_find(&board_index, "A") && via->size == MM(0.8)
          && via->drill == MM(0.4), "new via: its values");
}

/* The new copper is an obstacle with the values of its net. */
static void test_new_items(void)
{
    static const char body[] =
        PART("20 15", SMD("1", "-10 0", "1 1", "HV") SMD("2", "10 0", "1 1", "HV"))
        TRACK("20 0.5", "20 29.5", "0.3", "F.Cu", "B", UUID("01"));
    if (!open_board(body)) {
        return;
    }
    const uint32_t before = work.scene.item_count;
    check(route_net("HV") == CP_ROUTE_COMPLETE && result.via_count == 2U
          && cp_route_board_keep(&work, &result, &error), "new items: complete");
    check(work.scene.item_count == before + result.track_count + 2U * result.via_count,
          "new items: one for each track, and two for each via");
    const uint32_t net = cp_board_net_find(&board_index, "HV");
    const CpRouteItem track = item_of(CP_ROUTE_COPPER, net, 2U);
    const CpRouteItem via = item_of(CP_ROUTE_COPPER, net, 2U + result.track_count);
    const CpRouteItem hole = item_of(CP_ROUTE_HOLE, net, 1U);
    check(track.clearance == MM(1.0) && track.shape.radius == MM(0.25) && track.shape.count == 2U
          && track.layers == 1U << result.tracks[0].layer, "new items: a track");
    check(via.clearance == MM(1.0) && via.shape.radius == MM(0.4) && via.layers == 15U,
          "new items: the copper of a via");
    check(hole.clearance == MM(0.25) && hole.shape.radius == MM(0.2) && hole.layers == 15U
          && is_point(&hole, 0U, result.vias[1].at), "new items: the hole of a via");
    check(route_net("HV") == CP_ROUTE_COMPLETE && result.connections == 0U,
          "new items: the vias connect the layers");
}

/* There is space for the first net, and none for the second one. */
static void test_full_later(void)
{
    static const char body[] = PAIR
        PART("20 25", SMD("1", "-10 0", "1 1", "B") SMD("2", "10 0", "1 1", "B"));
    CpRouteBoardOptions options = usual_options();
    options.new_capacity = 1U;
    if (!open_with(body, &options)) {
        return;
    }
    check(route_net("A") == CP_ROUTE_COMPLETE && cp_route_board_keep(&work, &result, &error)
          && route_net("B") == CP_ROUTE_COMPLETE && result.track_count == 1U
          && !cp_route_board_keep(&work, &result, &error)
          && cp_text_is(error.reason, "limit_exceeded") && work.copper_count == 1U,
          "full: no space for the second net");
}

/* All new copper of a net is kept, or nothing. */
static void test_full(void)
{
    CpRouteBoardOptions options = usual_options();
    CpRouteBoardEdits edits = {ops, specs, 0U, names, sizeof names, 0U};
    options.new_capacity = 1U;
    if (!open_with(PAIR TRACK("20 0.5", "20 29.5", "0.3", "F.Cu", "B", UUID("01")), &options)) {
        return;
    }
    check(route_net("A") == CP_ROUTE_COMPLETE && !cp_route_board_keep(&work, &result, &error)
          && cp_text_is(error.reason, "limit_exceeded") && work.copper_count == 0U,
          "full: nothing is kept");
    options.new_capacity = 8U;
    check(open_index(&options) && route_net("A") == CP_ROUTE_COMPLETE
          && cp_route_board_keep(&work, &result, &error)
          && !cp_route_board_edits(&work, &edits, &error)
          && cp_text_is(error.reason, "limit_exceeded"), "full: no space for the edits");
    edits.capacity = (uint32_t)NEW_COPPER;
    edits.text_capacity = 6U;
    check(!cp_route_board_edits(&work, &edits, &error)
          && cp_text_is(error.reason, "limit_exceeded"), "full: no space for the names");
}

/* A partial route is not on the board. */
static void test_partial(void)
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
    check(route(&net) == CP_ROUTE_PARTIAL && result.missing == 1U
          && result.track_count > result.partial_track, "partial: one connection is missing");
    check(cp_route_board_keep(&work, &result, &error)
          && work.copper_count == result.partial_track, "partial: only the complete one is kept");
}

/* ---- Names of objects ------------------------------------------------------------ */

/* The object of the item with this number of its kind. After the last one, it is the last
 * item. */
static CpRouteObject object_of(CpRouteKind kind, uint32_t number)
{
    CpRouteObject object = {CP_ROUTE_ON_OTHER, {CP_BOARD_KIND_NONE, 0U}, {0, 0}};
    uint32_t place = 0U;
    for (uint32_t i = 0U; i < work.scene.item_count && place <= number; ++i) {
        if (work.items[i].kind == kind) {
            object = cp_route_board_object(&work, work.items[i].object);
            place++;
        }
    }
    return object;
}

static bool is_object(CpRouteObject object, CpBoardKind kind, uint32_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(object.kind == CP_ROUTE_ON_BOARD && object.ref.kind == kind
                  && object.ref.index == index);
}

static void test_names(void)
{
    static const char body[] = PAIR
        TRACK("5 5", "8 5", "0.2", "F.Cu", "B", UUID("01"))
        "(arc (start 5 8) (mid 6 7) (end 7 8) (width 0.2) (layer \"F.Cu\") (net \"B\")"
        " (uuid \"" UUID("02") "\"))"
        "(via (at 35 5) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"B\")"
        " (uuid \"" UUID("03") "\"))"
        "(gr_text \"T\" (at 30 25) (layer \"F.Cu\") (uuid \"" UUID("04") "\")"
        " (effects (font (size 1 1) (thickness 0.2))))"
        "(gr_circle (center 10 25) (end 11 25) (stroke (width 0.2) (type solid)) (fill no)"
        " (layer \"F.Cu\") (uuid \"" UUID("05") "\"))";
    if (!open_board(body)) {
        return;
    }
    check(is_object(object_of(CP_ROUTE_COPPER, 0U), CP_BOARD_KIND_PAD, 0U), "names: a pad");
    check(is_object(object_of(CP_ROUTE_COPPER, 2U), CP_BOARD_KIND_TRACK, 0U), "names: a track");
    check(is_object(object_of(CP_ROUTE_COPPER, 3U), CP_BOARD_KIND_TRACK, 1U), "names: an arc");
    check(is_object(object_of(CP_ROUTE_HOLE, 0U), CP_BOARD_KIND_VIA, 0U), "names: a via");
    const CpRouteObject letters = object_of(CP_ROUTE_AREA, UINT32_MAX);
    check(is_object(object_of(CP_ROUTE_AREA, 0U), CP_BOARD_KIND_SHAPE, 1U)
          && letters.kind == CP_ROUTE_ON_OTHER && letters.at.x > MM(25.0),
          "names: a circle, and a text without a record");
}

/* ---- Several nets ----------------------------------------------------------------- */

enum { TASKS = 16 };

static size_t search_size = sizeof search_memory.bytes;
static CpRouteTask tasks[TASKS];
static CpRouteNew saved[NEW_COPPER];

/* Route these nets, on the front only. */
static uint32_t route_all(const char *const *nets, uint32_t count, uint32_t space)
{
    const CpRouteMemory memory = {search_memory.bytes, search_size};
    const CpRouteTask no_task = {0};
    const CpRouteResult empty = {0};
    const CpRouteTasks all = {tasks, count, &memory, &result, saved, space};
    result = empty;
    result.tracks = tracks;
    result.track_capacity = (uint32_t)TRACKS;
    result.vias = vias;
    result.via_capacity = (uint32_t)VIAS;
    for (uint32_t i = 0U; i < count; ++i) {
        tasks[i] = no_task;
        tasks[i].net = net_named(nets[i]);
        tasks[i].net.no_vias = true;
        tasks[i].net.layers = 1U;
    }
    return cp_route_board_nets(&work, &all);
}

/* The new copper in one number. */
static uint64_t copper_hash(void)
{
    uint64_t hash = cp_board_hash_start();
    for (uint32_t i = 0U; i < work.copper_count; ++i) {
        const CpRouteNew *one = &work.copper[i];
        const int32_t values[7] = {one->points[0].x, one->points[0].y, one->points[1].x,
                                   one->points[1].y, (int32_t)one->net, one->size, one->drill};
        cp_hash_fnv1a_update(&hash, (const unsigned char *)values, sizeof values);
    }
    return hash;
}

/* The net A goes straight on between the two pads of the net B. Walls around B and
 * behind the pads of A close each way around A. bottom is the lower end of the walls: the
 * net A has another way below them when there is space. */
#define CROSSING(bottom) PAIR \
    PART("20 15", SMD("1", "0 -5", "1 1", "B") SMD("2", "0 5", "1 1", "B")) \
    TRACK("18 0.5", "18 13", "0.3", "F.Cu", "C", UUID("21")) \
    TRACK("22 0.5", "22 13", "0.3", "F.Cu", "C", UUID("22")) \
    TRACK("18 17", "18 " bottom, "0.3", "F.Cu", "C", UUID("23")) \
    TRACK("22 17", "22 " bottom, "0.3", "F.Cu", "C", UUID("24")) \
    TRACK("0.5 15", "9 15", "0.3", "F.Cu", "C", UUID("26")) \
    TRACK("31 15", "39.5 15", "0.3", "F.Cu", "C", UUID("27")) \
    TRACK("18 9", "22 9", "0.3", "F.Cu", "C", UUID("28")) \
    TRACK("18 21", "22 21", "0.3", "F.Cu", "C", UUID("29"))

static void test_moved_net(void)
{
    static const char *const nets[2] = {"A", "B"};
    if (!open_board(CROSSING("26"))) {
        return;
    }
    check(route_all(nets, 2U, (uint32_t)NEW_COPPER) == 0U, "move: both nets are complete");
    check(tasks[0].outcome == CP_ROUTE_COMPLETE && tasks[0].moved == 1U
          && tasks[1].outcome == CP_ROUTE_COMPLETE && tasks[1].moved == 0U,
          "move: the first net has another way");
    const uint64_t hash = copper_hash();
    if (open_board(CROSSING("26"))) {
        check(route_all(nets, 2U, (uint32_t)NEW_COPPER) == 0U && copper_hash() == hash,
              "move: the same input gives the same copper");
    }
    if (open_board(CROSSING("26"))) {
        check(route_all(nets, 2U, 0U) == 1U && tasks[0].moved == 0U
              && tasks[1].outcome == CP_ROUTE_PARTIAL, "move: no space for the old copper");
    }
}

/* Beside the pads of the net HV, only a narrow track of the board is in the way of the net B.
 * But the wide copper of the net HV can move. */
static void test_movable_first(void)
{
    static const char body[] =
        PART("20 15", SMD("1", "-2 0", "1 1", "HV") SMD("2", "2 0", "1 1", "HV"))
        PART("20 15", SMD("1", "0 -5", "1 1", "B") SMD("2", "0 5", "1 1", "B"))
        TRACK("0.5 15", "16.5 15", "0.15", "F.Cu", "C", UUID("21"))
        TRACK("23.5 15", "39.5 15", "0.15", "F.Cu", "C", UUID("22"));
    static const char *const nets[2] = {"HV", "B"};
    if (!open_board(body)) {
        return;
    }
    check(route_all(nets, 2U, (uint32_t)NEW_COPPER) == 0U && tasks[0].moved == 1U,
          "move: a way through new copper is better");
}

/* Only the copper of this net is removed. */
static void test_remove(void)
{
    static const char body[] = PAIR
        PART("20 25", SMD("1", "-10 0", "1 1", "B") SMD("2", "10 0", "1 1", "B"));
    if (!open_board(body)) {
        return;
    }
    const uint32_t before = work.scene.item_count;
    check(route_net("A") == CP_ROUTE_COMPLETE && cp_route_board_keep(&work, &result, &error)
          && route_net("B") == CP_ROUTE_COMPLETE && cp_route_board_keep(&work, &result, &error)
          && work.copper_count == 2U, "remove: two nets");
    const uint32_t net = cp_board_net_find(&board_index, "B");
    cp_route_board_remove(&work, cp_board_net_find(&board_index, "A"));
    check(work.copper_count == 1U && work.copper[0].net == net
          && work.scene.item_count == before + 1U, "remove: the other net stays");
    const CpRouteItem track = item_of(CP_ROUTE_COPPER, net, 2U);
    check(is_point(&track, 0U, work.copper[0].points[0])
          && cp_route_board_object(&work, track.object).ref.index == 0U,
          "remove: the item of the other net");
}

/* There is no other way for the net A. */
static void test_no_better(void)
{
    static const char *const nets[2] = {"A", "B"};
    if (!open_board(CROSSING("29.5"))) {
        return;
    }
    check(route_all(nets, 1U, (uint32_t)NEW_COPPER) == 0U, "move: the first net alone");
    const uint64_t hash = copper_hash();
    if (open_board(CROSSING("29.5"))) {
        check(route_all(nets, 2U, (uint32_t)NEW_COPPER) == 1U && copper_hash() == hash
              && tasks[0].outcome == CP_ROUTE_COMPLETE && tasks[0].moved == 0U
              && tasks[1].reason == CP_ROUTE_NO_WAY && tasks[1].missing == 1U,
              "move: everything is as before");
    }
}

/* Copper that was on the board stays, and also new copper of a net without a request. */
static void test_not_moved(void)
{
    static const char *const nets[1] = {"B"};
    if (open_board(CROSSING("26") TRACK("10 15", "30 15", "0.25", "F.Cu", "A", UUID("25")))) {
        check(route_all(nets, 1U, (uint32_t)NEW_COPPER) == 1U && work.copper_count == 0U,
              "move: the copper of the board stays");
    }
    if (open_board(CROSSING("26"))) {
        const CpRouteBoardNet net = net_named("A");
        check(route(&net) == CP_ROUTE_COMPLETE && cp_route_board_keep(&work, &result, &error),
              "move: a net before the requests");
        const uint64_t hash = copper_hash();
        check(route_all(nets, 1U, (uint32_t)NEW_COPPER) == 1U && copper_hash() == hash,
              "move: the net without a request stays");
    }
}

/* A net that is refused does not stop the others. */
static void test_refused_net(void)
{
    static const char *const nets[4] = {"NONE", "A", "A", "B"};
    if (!open_board(CROSSING("26"))) {
        return;
    }
    check(route_all(nets, 4U, (uint32_t)NEW_COPPER) == 0U, "move: the other nets");
    check(tasks[0].outcome == CP_ROUTE_REFUSED
          && cp_text_is(tasks[0].error.reason, "invalid_route_net")
          && tasks[1].outcome == CP_ROUTE_COMPLETE && tasks[2].outcome == CP_ROUTE_REFUSED
          && cp_text_is(tasks[2].error.reason, "invalid_route_net")
          && tasks[3].outcome == CP_ROUTE_COMPLETE, "move: no net, and a net two times");
}

/* Parallel tracks with the smallest distance, between two walls. The net B needs the place of
 * the first one, which needs the place of the second one, and so on. */
static uint32_t route_stack(uint32_t count)
{
    static const char *const nets[TASKS] = {"A", "D", "E", "F", "G", "H", "I", "J",
                                            "K", "L", "M", "N", "O", "P", "Q", "B"};
    static char body[16384];
    const char *order[TASKS];
    size_t len = 0U;
    body[0] = '\0';
    for (uint32_t i = 0U; i < count; ++i) {
        const double y = i == 0U ? 27.5 : 26.05 - 0.45 * (double)i;
        const int size = snprintf(&body[len], sizeof body - len, PART("20 %.2f",
            SMD("1", "-10 0", "0.25 0.25", "%s") SMD("2", "10 0", "0.25 0.25", "%s")),
            y, nets[i], nets[i]);
        len += size > 0 ? (size_t)size : 0U;
        order[i] = nets[i];
    }
    order[count] = "B";
    (void)snprintf(&body[len], sizeof body - len, "%s",
        PART("20 27.5", SMD("1", "0 1.6", "0.5 0.5", "B") SMD("2", "0 -1", "0.5 0.5", "B"))
        TRACK("9.5 29.8", "9.5 10", "0.3", "F.Cu", "C", UUID("31"))
        TRACK("30.5 29.8", "30.5 10", "0.3", "F.Cu", "C", UUID("32")));
    return open_board(body) ? route_all(order, count + 1U, (uint32_t)NEW_COPPER) : UINT32_MAX;
}

static void test_stack(void)
{
    check(route_stack(5U) == 0U && tasks[0].moved == 1U && tasks[4].moved == 1U,
          "move: five nets, one after the other");
    check(route_stack(14U) == 1U && tasks[0].moved == 0U && work.copper_count == 14U
          && tasks[14].outcome == CP_ROUTE_PARTIAL, "move: too many nets");
}

/* There is a way for the second net, but no space for its copper. */
static void test_no_space(void)
{
    static const char body[] = PAIR
        PART("20 25", SMD("1", "-10 0", "1 1", "B") SMD("2", "10 0", "1 1", "B"));
    static const char *const nets[2] = {"A", "B"};
    CpRouteBoardOptions options = usual_options();
    options.new_capacity = 1U;
    if (open_with(body, &options)) {
        check(route_all(nets, 2U, (uint32_t)NEW_COPPER) == 1U && work.copper_count == 1U
              && tasks[1].outcome == CP_ROUTE_PARTIAL && tasks[1].reason == CP_ROUTE_WORK_LIMIT,
              "move: no space for the second net");
    }
}

/* The memory is too small for the router. */
static void test_refused_size(void)
{
    static const char *const nets[2] = {"A", "B"};
    if (!open_board(CROSSING("26"))) {
        return;
    }
    search_size = 1024U;
    check(route_all(nets, 2U, (uint32_t)NEW_COPPER) == 0U && work.copper_count == 0U
          && tasks[0].outcome == CP_ROUTE_REFUSED && tasks[1].outcome == CP_ROUTE_REFUSED
          && cp_text_is(tasks[0].error.reason, "limit_exceeded"), "move: too little memory");
    search_size = sizeof search_memory.bytes;
}

int main(void)
{
    if (!cp_dsn_rules_read(&rules, PROJECT, sizeof PROJECT - 1U, &error)) {
        check(false, "the project of the test is not readable");
    }
    test_plain();
    test_class_clearance();
    test_own_clearance();
    test_area_clearance();
    test_board_edge();
    test_items();
    test_areas();
    test_no_edge_clearance();
    test_mask_line();
    test_mask_with_copper();
    test_mask_objects();
    test_mask_beside();
    test_mask_others();
    test_mask_memory();
    test_vias();
    test_via_beside_pad();
    test_via_in_pad();
    test_hole_distance();
    test_parts();
    test_zones();
    test_foreign_zone();
    test_requested_pads();
    test_unused_copper();
    test_unused_connection();
    test_hole_aside();
    test_pad_layers();
    test_refusals();
    test_limits();
    test_far_clearance();
    test_new_copper();
    test_new_via();
    test_new_items();
    test_full_later();
    test_full();
    test_partial();
    test_names();
    test_moved_net();
    test_movable_first();
    test_remove();
    test_no_better();
    test_not_moved();
    test_refused_net();
    test_stack();
    test_no_space();
    test_refused_size();
    (void)printf("%s\n", failures == 0 ? "PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
}
