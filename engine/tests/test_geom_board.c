/* Tests for the copper of a board: from the board file to shapes and measurements.
 * Usage: copperline-geom-board-tests <boards-directory> <work-directory> */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/board.h"
#include "../src/cp_limits.h"
#include "../src/geom_board.h"
#include "board_index_helpers.h"

enum {
    MM = 1000000,
    LAYERS = 4,
    TEXT_CAP = 16384,
    VERTICES = 20000,
    SHAPES = 256,
    LINKS = 16,
    PORTS = 256
};

static int failures = 0;
static char work_path[CP_PATH_CAP];
static char fixture_path[CP_PATH_CAP];
static char scratch[TEXT_CAP];
static CpError error;
static CpBoardInfo info;
static CpBoardWorkspace board;
static CpBoardIndex board_index;
static CpBoardPoint points[VERTICES];
static CpGeomShape shapes[SHAPES];
static CpGeomShapes list = {
    .shapes = shapes, .shape_capacity = SHAPES, .points = points, .point_capacity = VERTICES};
static CpGeomVertex vertices[VERTICES];
static CpGeomTriangle triangles[2 * VERTICES];
static CpGeomLine lines[2 * VERTICES];
static CpGeomStep steps[4 * VERTICES];
static CpGeomMesh meshes[LAYERS];
static CpGeomLink links[LINKS];
static CpGeomLinkState states[LINKS * LAYERS];
static CpGeomMemory memory = {
    .vertices = vertices, .vertex_capacity = VERTICES, .triangles = triangles,
    .triangle_capacity = 2 * VERTICES, .lines = lines, .line_capacity = 2 * VERTICES,
    .steps = steps, .step_capacity = 4 * VERTICES};
static const int64_t depth[LAYERS] = {0, 200000, 1300000, 1500000};
static CpGeomNet net;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
    }
}

static bool open_path(const char *path)
{
    if (!cp_board_workspace_open_indexed(&board, path, 0U, &error)) {
        return false;
    }
    if (!cp_board_read(board.data, board.len, NULL, &info, &error)
        || !cp_board_index_build(&board_index, &board, &error)) {
        cp_board_workspace_release(&board);
        return false;
    }
    return true;
}

/* Open a board with four copper layers and this content. */
static bool open_body(const char *body)
{
    int written = snprintf(scratch, sizeof scratch,
        "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
        "(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" power)\n"
        "(2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user))\n%s)\n", body);
    return (bool)(written > 0 && (size_t)written < sizeof scratch
                  && file_write(work_path, scratch, (size_t)written) && open_path(work_path));
}

static CpBoardRef object(const char *uuid)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    if (cp_board_uuid_find(&board_index, uuid, &ref) != 1U) {
        failures++;
        printf("FAIL object %s is not in the index one time\n", uuid);
    }
    return ref;
}

static uint32_t net_of(const char *name)
{
    uint32_t found = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < board_index.net_count; ++i) {
        if (cp_board_text_is(&board_index, board_index.nets[i].name, name)) {
            found = i;
        }
    }
    return found;
}

/* The mesh of all copper of one object. */
static CpGeomStatus object_mesh(const char *uuid, CpBoardLayer layer)
{
    cp_geom_memory_reset(&memory);
    cp_geom_shapes_clear(&list);
    CpGeomStatus status = cp_geom_board_shapes(&board_index, object(uuid), layer, &list);
    CpGeomStatus started = cp_geom_mesh_begin(&meshes[0], &memory);
    status = status == CP_GEOM_OK ? started : status;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < list.shape_count; ++i) {
        status = cp_geom_mesh_add(&meshes[0], &list.shapes[i]);
    }
    CpGeomStatus last = cp_geom_mesh_finish(&meshes[0]);
    return status == CP_GEOM_OK ? last : status;
}

/* The meshes and links of a net on all layers. */
static CpGeomStatus net_meshes(const char *name)
{
    const uint32_t number = net_of(name);
    CpGeomNet empty = {.layers = meshes, .depth = depth, .layer_count = LAYERS,
                       .links = links, .state = states, .state_capacity = LINKS * LAYERS};
    CpGeomStatus status = CP_GEOM_OK;
    cp_geom_memory_reset(&memory);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < (uint32_t)LAYERS; ++i) {
        status = cp_geom_board_mesh(&board_index, number, (CpBoardLayer)i, &list, &memory,
                                    &meshes[i]);
    }
    net = empty;
    if (status == CP_GEOM_OK) {
        status = cp_geom_board_links(&board_index, number, links, LINKS, &net.link_count);
    }
    return status == CP_GEOM_OK ? cp_geom_net_init(&net) : status;
}

/* ---- Outlines --------------------------------------------------------------- */

/* The copper of an object: its area in um2, one point in the copper and one point
 * outside, near an edge. curved is the length of the curved edges in mm. */
typedef struct {
    const char *uuid;
    double area;
    double curved;
    CpBoardPoint in;
    CpBoardPoint out;
} OutlineCase;

static bool copper_at(const CpGeomMesh *mesh, CpBoardPoint point)
{
    int32_t part = 0;
    return (bool)(cp_geom_part_at(mesh, point, &part) == CP_GEOM_OK && part > 0);
}

static void check_outlines(const OutlineCase *cases, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const OutlineCase *one = &cases[i];
        /* 1 um of each curved edge. */
        const double error_um2 = 1000.0 * one->curved + 1.0;
        const bool good = (bool)(object_mesh(one->uuid, 0U) == CP_GEOM_OK
            && fabs((double)meshes[0].area / 1e6 - one->area) <= error_um2
            && copper_at(&meshes[0], one->in) && !copper_at(&meshes[0], one->out));
        check(good, one->uuid);
        if (!good) {
            printf("  area %.1f um2, expected %.1f\n", (double)meshes[0].area / 1e6, one->area);
        }
    }
}

/* The footprint is at (10, 10) and rotated by 90 degrees: x of the footprint goes
 * up on the board, and y goes to the right. KiCad 10.0.9 gives the same areas and
 * the same corners. */
static void test_pad_outlines(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 10 10 90)\n"
        "(pad 1 smd circle (at 0 0 90) (size 2 2) (layers F.Cu) (uuid circle))\n"
        "(pad 2 smd oval (at 5 0 90) (size 3 2) (layers F.Cu) (uuid oval))\n"
        "(pad 3 smd rect (at 10 0 90) (size 3 2) (layers F.Cu) (uuid rect))\n"
        "(pad 4 smd roundrect (at 15 0 90) (size 3 2) (layers F.Cu) (roundrect_rratio 0.25)\n"
        "  (uuid round))\n"
        "(pad 5 smd roundrect (at 20 0 90) (size 3 2) (layers F.Cu) (roundrect_rratio 0)\n"
        "  (chamfer_ratio 0.25) (chamfer top_left) (uuid cut))\n"
        "(pad 6 smd roundrect (at 25 0 90) (size 3 2) (layers F.Cu) (roundrect_rratio 0.25)\n"
        "  (chamfer_ratio 0.5) (chamfer top_left bottom_right) (uuid both))\n"
        "(pad 7 smd trapezoid (at 30 0 90) (size 3 2) (rect_delta 1 0) (layers F.Cu)\n"
        "  (uuid trap))\n"
        "(pad 8 thru_hole rect (at 35 0 90) (size 3 2) (drill 1 (offset 0 1)) (layers *.Cu)\n"
        "  (uuid offset))\n"
        "(pad 9 smd custom (at 40 0 90) (size 1 1) (layers F.Cu)\n"
        "  (options (clearance outline) (anchor rect))\n"
        "  (primitives (gr_poly (pts (xy 0 0) (xy 2 0) (xy 2 2) (xy 0 2)) (width 0) (fill yes))\n"
        "  (gr_line (start 0 0) (end -3 0) (width 0.2))) (uuid custom))\n"
        "(pad 10 smd custom (at 45 0 90) (size 2 2) (layers F.Cu)\n"
        "  (options (clearance outline) (anchor circle))\n"
        "  (primitives (gr_line (start 0 0) (end 3 0) (width 0.2))) (uuid anchor)))\n";
    static const OutlineCase cases[] = {
        {"circle", 3141593.0, 6.3, {10800000, 10500000}, {10800000, 10800000}},
        {"oval", 5141593.0, 6.3, {10800000, 6000000}, {10900000, 3700000}},
        {"rect", 6000000.0, 0.0, {10990000, -1490000}, {11010000, 0}},
        {"round", 5785398.0, 3.2, {10800000, -6300000}, {10950000, -6450000}},
        {"cut", 5875000.0, 0.0, {9300000, -8750000}, {9200000, -8600000}},
        {"both", 4892699.0, 1.6, {10800000, -13700000}, {10900000, -16400000}},
        {"trap", 6000000.0, 0.0, {8600000, -18510000}, {9400000, -21490000}},
        {"offset", 6000000.0, 0.0, {11990000, -26490000}, {9900000, -25000000}},
        {"custom", 5265708.0, 0.4, {11990000, -31990000}, {9900000, -31000000}},
        {"anchor", 3557634.0, 6.6, {10700000, -34300000}, {10900000, -34100000}}
    };
    if (!open_body(body)) {
        check(false, "open the board with pads");
        return;
    }
    check_outlines(cases, sizeof cases / sizeof cases[0]);
    cp_board_workspace_release(&board);
}

/* KiCad 10.0.9 gives the same areas. */
static void test_graphic_outlines(void)
{
    static const char body[] =
        "(gr_line (start 0 0) (end 3 4) (stroke (width 1) (type solid)) (layer F.Cu)\n"
        "  (uuid line))\n"
        "(gr_arc (start 10 0) (mid 15 5) (end 20 0) (stroke (width 1) (type solid))\n"
        "  (layer F.Cu) (uuid arc))\n"
        "(gr_circle (center 30 0) (end 33 4) (stroke (width 1) (type solid)) (fill yes)\n"
        "  (layer F.Cu) (uuid disc))\n"
        "(gr_circle (center 45 0) (end 48 4) (stroke (width 1) (type solid)) (fill no)\n"
        "  (layer F.Cu) (uuid ring))\n"
        "(gr_rect (start 60 0) (end 70 -6) (stroke (width 1) (type solid)) (fill yes)\n"
        "  (radius 2) (layer F.Cu) (uuid rect))\n"
        "(gr_rect (start 80 0) (end 90 -6) (stroke (width 1) (type solid)) (fill no)\n"
        "  (layer F.Cu) (uuid frame))\n"
        "(gr_poly (pts (xy 100 0) (xy 110 0) (arc (start 110 0) (mid 115 5) (end 110 10))\n"
        "  (xy 100 10)) (stroke (width 0) (type solid)) (fill yes) (layer F.Cu) (uuid poly))\n"
        "(gr_curve (pts (xy 120 0) (xy 120 10) (xy 130 10) (xy 130 0))\n"
        "  (stroke (width 1) (type solid)) (layer F.Cu) (uuid curve))\n"
        "(arc (start 140 0) (mid 143 -1) (end 146 0) (width 0.5) (layer F.Cu) (uuid track))\n"
        "(gr_poly (pts (xy 160 0) (xy 170 0) (xy 170 10)) (stroke (width 0.1) (type solid))\n"
        "  (fill no) (layer F.Cu) (uuid empty))\n"
        "(gr_poly (pts (xy 180 0) (xy 190 0) (xy 190 10)) (stroke (width 0) (type solid))\n"
        "  (fill no) (layer F.Cu) (uuid thin))\n"
        "(gr_circle (center 200 0) (end 205 0) (stroke (width 1) (type solid)) (fill hatch)\n"
        "  (layer F.Cu) (net A) (uuid hatch))\n";
    static const OutlineCase cases[] = {
        {"line", 5785398.0, 3.2, {1500000, 2600000}, {600000, -400000}},
        {"arc", 16493361.0, 34.6, {15000000, 5400000}, {15000000, 4400000}},
        {"disc", 95033178.0, 34.6, {30000000, 5400000}, {30000000, 5600000}},
        {"ring", 31415927.0, 62.9, {45000000, 5400000}, {45000000, 4400000}},
        {"rect", 71634954.0, 15.8, {60400000, -200000}, {59700000, 300000}},
        {"frame", 31785398.0, 3.2, {80400000, -400000}, {80600000, -600000}},
        {"poly", 139269908.0, 15.8, {114900000, 5000000}, {113700000, 1300000}},
        {"curve", 20786500.0, 43.2, {125000000, 7900000}, {125000000, 6900000}},
        {"track", 3413600.0, 14.5, {143000000, -1200000}, {143000000, -700000}},
        {"empty", 3407600.0, 0.4, {165000000, 40000}, {168000000, 3000000}},
        /* KiCad draws a line without a width with 0.1 mm. */
        {"thin", 3407600.0, 0.4, {185000000, 40000}, {188000000, 3000000}}
    };
    if (!open_body(body)) {
        check(false, "open the board with shapes");
        return;
    }
    check_outlines(cases, sizeof cases / sizeof cases[0]);
    check((bool)(object_mesh("hatch", 0U) == CP_GEOM_OK && list.hatched == 1U
                 && list.shape_count == 1U && meshes[0].hole_count == 1U),
          "a hatched shape has only its line, and the list counts it");
    check((bool)(net_meshes("A") == CP_GEOM_OK && meshes[0].hatched == 1U
                 && meshes[1].hatched == 0U), "each mesh counts its hatched shapes");
    check((bool)(object_mesh("line", 1U) == CP_GEOM_OK && list.shape_count == 0U),
          "no copper on another layer");
    cp_board_workspace_release(&board);
}

/* ---- Copper only at a connection -------------------------------------------- */

static void check_layers(const char *uuid, const char *expected)
{
    for (uint32_t i = 0U; i < (uint32_t)LAYERS; ++i) {
        cp_geom_shapes_clear(&list);
        const bool good = (bool)(cp_geom_board_shapes(&board_index, object(uuid),
                                                      (CpBoardLayer)i, &list) == CP_GEOM_OK
            && (list.shape_count > 0U) == (expected[i] == '+'));
        check(good, uuid);
        if (!good) {
            printf("  copper on layer %u, expected %s\n", (unsigned)i, expected);
        }
    }
}

/* Each via or pad loses its copper on the inner layers without a connection. KiCad
 * 10.0.9 keeps the copper on the same layers. */
static void test_unused_copper(void)
{
#define VIA(x, y, more) \
        "(via (at " x " " y ") (size 0.8) (drill 0.4) (layers F.Cu B.Cu) " more ")\n"
#define UNUSED "(remove_unused_layers yes) (keep_end_layers yes) (net A)"
#define PAD(more) "(pad 1 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers *.Cu) " more ")\n"
    static const char body[] =
        VIA("0", "0", UNUSED "(uuid track)")
        "(segment (start 0 0) (end 3 0) (width 0.2) (layer In1.Cu) (net A))\n"
        VIA("0", "5", UNUSED "(uuid only_ring)")
        "(segment (start 0.3 5) (end 3 5) (width 0.1) (layer In1.Cu) (net A))\n"
        VIA("0", "10", UNUSED "(uuid beside)")
        VIA("0.5", "10", "(net A) (uuid full)")
        VIA("0", "15", UNUSED "(uuid both1)")
        VIA("0.5", "15", UNUSED "(uuid both2)")
        VIA("0", "20", "(remove_unused_layers yes) (keep_end_layers no) (net A) (uuid all)")
        "(footprint a (layer F.Cu) (at 0 25)\n" PAD(UNUSED "(uuid same1)")
        "(pad 2 thru_hole circle (at 1 0) (size 2 2) (drill 1) (layers *.Cu) (net A)))\n"
        "(footprint b (layer F.Cu) (at 0 30)\n" PAD(UNUSED "(uuid other1)") ")\n"
        "(footprint c (layer F.Cu) (at 1 30)\n" PAD("(net A)") ")\n"
        VIA("0", "35", UNUSED "(uuid other_net)")
        "(segment (start 0 35) (end 3 35) (width 0.2) (layer In1.Cu) (net B))\n"
        VIA("0", "40", UNUSED "(zone_layer_connections In2.Cu) (uuid zone)")
        "(gr_line (start 0 0) (end 9 9) (stroke (width 1) (type solid)) (layer F.Cu)\n"
        "  (net A) (uuid line))\n";
#undef VIA
#undef UNUSED
#undef PAD
    static const char *const expected[][2] = {
        {"track", "++-+"}, {"only_ring", "+--+"}, {"beside", "++++"}, {"full", "++++"},
        {"both1", "++++"}, {"both2", "++++"}, {"all", "----"}, {"same1", "+--+"},
        {"other1", "++++"}, {"other_net", "+--+"}, {"zone", "+-++"}
    };
    if (!open_body(body)) {
        check(false, "open the board with unused layers");
        return;
    }
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        check_layers(expected[i][0], expected[i][1]);
    }
    cp_board_workspace_release(&board);
}

/* Two objects that can both lose copper. Vias touch with their holes, or with the
 * ring of a layer that keeps its copper. Two pads never keep the copper of each
 * other, also not when their holes overlap. A layer with a zone does not change
 * this. KiCad 10.0.9 keeps the copper on the same layers. */
static void test_unused_pairs(void)
{
#define VIA(x, y, more) \
        "(via (at " x " " y ") (size 0.8) (drill 0.4) (layers F.Cu B.Cu) " more ")\n"
#define ALL "(remove_unused_layers yes) (keep_end_layers no) (net A)"
#define INNER "(remove_unused_layers yes) (keep_end_layers yes) (net A)"
#define PART(x, y, more) \
        "(footprint a (layer F.Cu) (at " x " " y ")\n" \
        "(pad 1 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers *.Cu) " more "))\n"
    static const char body[] =
        VIA("0", "0", ALL "(uuid rings1)") VIA("0.5", "0", ALL "(uuid rings2)")
        VIA("0", "5", ALL "(uuid holes1)") VIA("0.3", "5", ALL "(uuid holes2)")
        VIA("0", "10", ALL "(uuid beside1)") VIA("0.7", "10", "(net A) (uuid beside2)")
        VIA("0", "15", ALL "(uuid inside1)") VIA("0.55", "15", "(net A) (uuid inside2)")
        VIA("0", "20", INNER "(uuid edge1)") VIA("0.8", "20", INNER "(uuid edge2)")
        VIA("0", "25", INNER "(uuid over1)") VIA("0.79", "25", INNER "(uuid over2)")
        VIA("0", "30", ALL "(zone_layer_connections In1.Cu) (uuid zone1)")
        VIA("0.55", "30", ALL "(uuid zone2)")
        PART("0", "35", INNER "(uuid pad1)") PART("0.5", "35", INNER "(uuid pad2)")
        PART("0", "40", INNER "(uuid pad3)") VIA("0.5", "40", INNER "(uuid via3)")
        PART("0", "45", ALL "(uuid pad4)") PART("0.5", "45", "(net A) (uuid pad5)");
#undef VIA
#undef ALL
#undef INNER
#undef PART
    static const char *const expected[][2] = {
        {"rings1", "----"}, {"rings2", "----"}, {"holes1", "++++"}, {"holes2", "++++"},
        {"beside1", "----"}, {"beside2", "++++"}, {"inside1", "++++"}, {"inside2", "++++"},
        {"edge1", "+--+"}, {"edge2", "+--+"}, {"over1", "++++"}, {"over2", "++++"},
        {"zone1", "-+--"}, {"zone2", "----"}, {"pad1", "+--+"}, {"pad2", "+--+"},
        {"pad3", "++++"}, {"via3", "++++"}, {"pad4", "++++"}, {"pad5", "++++"}
    };
    if (!open_body(body)) {
        check(false, "open the board with pairs");
        return;
    }
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        check_layers(expected[i][0], expected[i][1]);
    }
    cp_board_workspace_release(&board);
}

/* A back drill is the hole on its layers, but KiCad looks no farther than the copper
 * and the normal hole. A pad without a plated hole counts only for its first copper
 * layer. KiCad 10.0.9 keeps the copper on the same layers. The layers of a back drill
 * have no copper. */
static void test_unused_drills(void)
{
#define VIA(x, y, size, more) \
        "(via (at " x " " y ") (size " size ") (drill 0.4) (layers F.Cu B.Cu) " more ")\n"
#define LOWER(x, y, more) \
        "(via blind (at " x " " y ") (size 1.2) (drill 0.4) (layers In2.Cu B.Cu) " more ")\n"
#define ALL "(remove_unused_layers yes) (keep_end_layers no) (net A)"
#define DRILL(size, last) "(backdrill (size " size ") (layers B.Cu " last "))"
#define PART(x, y, kind, more) \
        "(footprint a (layer F.Cu) (at " x " " y ")\n" \
        "(pad 1 " kind " circle (at 0 0) (size 2 2) " more "))\n"
    static const char body[] =
        VIA("0", "0", "1.2", ALL "(uuid near1)")
        VIA("0.45", "0", "1.2", DRILL("0.6", "In2.Cu") ALL "(uuid near2)")
        VIA("0", "5", "1.2", ALL "(uuid far1)")
        VIA("0.55", "5", "1.2", DRILL("0.6", "In2.Cu") ALL "(uuid far2)")
        VIA("0", "10", "0.8", ALL "(uuid large1)")
        VIA("0.85", "10", "0.8", DRILL("1.4", "In2.Cu") ALL "(uuid large2)")
        LOWER("0", "15", ALL "(uuid lower1)")
        VIA("0.7", "15", "1.2", DRILL("0.6", "In2.Cu") "(net A) (uuid lower2)")
        VIA("0", "20", "1.2", ALL "(uuid ends1)")
        PART("0.5", "20", "smd", "(layers F.Cu B.Cu) (net A) (uuid ends2)")
        VIA("0", "25", "1.2", ALL "(uuid middle1)")
        PART("0.5", "25", "smd", "(layers In1.Cu B.Cu) (net A) (uuid middle2)")
        LOWER("0", "30", ALL "(uuid above1)")
        PART("0.5", "30", "smd", "(layers In1.Cu B.Cu) (net A) (uuid above2)")
        VIA("0", "35", "0.8", DRILL("1.4", "In1.Cu") ALL "(uuid bare1)")
        PART("1.3", "35", "np_thru_hole", "(drill 0.5) (layers *.Cu) (net A) (uuid bare2)")
        PART("0", "40", "thru_hole", "(drill 1) (layers *.Cu) " ALL "(uuid two1)")
        PART("1", "40", "np_thru_hole", "(drill 0.5) (layers *.Cu) " ALL "(uuid two2)")
        VIA("0", "45", "0.8", ALL "(uuid one1)")
        PART("1", "45", "np_thru_hole", "(drill 0.5) (layers *.Cu) " ALL "(uuid one2)");
#undef VIA
#undef LOWER
#undef ALL
#undef DRILL
#undef PART
    static const char *const expected[][2] = {
        {"near1", "++++"}, {"near2", "++--"}, {"far1", "----"}, {"far2", "----"},
        {"large1", "----"}, {"large2", "----"}, {"lower1", "----"}, {"lower2", "++--"},
        {"ends1", "+---"}, {"ends2", "+--+"}, {"middle1", "-+--"}, {"middle2", "-+-+"},
        {"above1", "----"}, {"above2", "-+-+"}, {"bare1", "+---"}, {"bare2", "++++"},
        {"two1", "----"}, {"two2", "++++"}, {"one1", "+---"}, {"one2", "++++"}
    };
    if (!open_body(body)) {
        check(false, "open the board with back drills");
        return;
    }
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        check_layers(expected[i][0], expected[i][1]);
    }
    cp_board_workspace_release(&board);
}

/* ---- Measurements on a board ------------------------------------------------ */

/* A pour of 20 x 10 mm between two pads, with a slot from the lower and one from
 * the upper edge. The first text is y of the lower corners of the slots. A via and
 * a track on the back are a second way. */
static bool open_pour(const char *low, const char *high, const char *second)
{
    static char body[TEXT_CAP / 2];
    const int written = snprintf(body, sizeof body,
        "(footprint a (layer F.Cu) (at 2 5) (pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu)\n"
        "  (net A) (uuid left)))\n"
        "(footprint b (layer F.Cu) (at 18 5) (pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu)\n"
        "  (net A) (uuid right)))\n"
        "(zone (net A) (layer F.Cu) (uuid pour)\n"
        "(polygon (pts (xy 0 0) (xy 20 0) (xy 20 10) (xy 0 10)))\n"
        "(filled_polygon (layer F.Cu) (pts (xy 0 0) (xy 9 0) (xy 9 %s) (xy 11 %s) (xy 11 0)\n"
        "(xy 20 0) (xy 20 10) (xy 11 10) (xy 11 %s) (xy 9 %s) (xy 9 10) (xy 0 10))))\n%s",
        low, low, high, high, second);
    return (bool)(written > 0 && (size_t)written < sizeof body && open_body(body));
}

typedef struct {
    CpGeomStatus path_status;
    CpGeomStatus neck_status;
    CpGeomPath path;
    CpGeomNeck neck;
} Result;

/* Measure the way between two pads of the net A. */
static Result measure(const char *from, const char *to)
{
    static CpGeomPort ports[2 * PORTS];
    static CpGeomStop stops[64];
    Result result = {.path_status = CP_GEOM_NOT_READY, .neck_status = CP_GEOM_NOT_READY};
    uint32_t first = 0U;
    uint32_t second = 0U;
    result.path.stops = stops;
    result.path.stop_capacity = 64U;
    if (net_meshes("A") != CP_GEOM_OK) {
        return result;
    }
    const CpBoardRef start = object(from);
    const CpBoardRef end = object(to);
    if (cp_geom_board_ports(&board_index, start, &list, ports, PORTS, &first) != CP_GEOM_OK
        || cp_geom_board_ports(&board_index, end, &list, ports + first, PORTS, &second)
            != CP_GEOM_OK) {
        return result;
    }
    const CpGeomEnds middles = {ports, first, ports + first, second};
    result.path_status = cp_geom_path(&net, &middles, &result.path);
    if (cp_geom_board_exits(&board_index, start, meshes, &list, ports, PORTS, &first)
            != CP_GEOM_OK
        || cp_geom_board_exits(&board_index, end, meshes, &list, ports + first, PORTS, &second)
            != CP_GEOM_OK) {
        return result;
    }
    const CpGeomEnds exits = {ports, first, ports + first, second};
    result.neck_status = cp_geom_neck(&net, &exits, &result.neck);
    return result;
}

/* The length and the width follow the copper that is really there. */
static void test_pour(void)
{
    static const char second[] =
        "(via (at 4 5) (size 0.8) (drill 0.4) (layers F.Cu B.Cu) (net A) (uuid v1))\n"
        "(via (at 16 5) (size 0.8) (drill 0.4) (layers F.Cu B.Cu) (net A) (uuid v2))\n"
        "(segment (start 4 5) (end 16 5) (width 0.3) (layer B.Cu) (net A))\n";
    check(open_pour("3", "7", ""), "open a pour");
    Result result = measure("left", "right");
    check((bool)(result.path_status == CP_GEOM_OK && result.path.length == 16 * MM
                 && result.neck_status == CP_GEOM_OK && result.neck.width == 4 * MM),
          "a pour with a wide bridge");
    cp_board_workspace_release(&board);
    check(open_pour("4.9", "5.1", ""), "open a narrowed pour");
    result = measure("left", "right");
    check((bool)(result.path_status == CP_GEOM_OK && result.path.length == 16 * MM
                 && result.neck.width == 200000 && result.neck.layer == 0U
                 && result.neck.from.x >= 9 * MM && result.neck.from.x <= 11 * MM),
          "a narrowed pour");
    cp_board_workspace_release(&board);
    /* The two slots go past each other, so the pour has two pieces. */
    check(open_pour("7", "7", ""), "open a cut pour");
    result = measure("left", "right");
    check((bool)(result.path_status == CP_GEOM_NOT_CONNECTED
                 && result.neck_status == CP_GEOM_NOT_CONNECTED), "a cut pour");
    cp_board_workspace_release(&board);
    check(open_pour("7", "7", second), "open a cut pour with a track on the back");
    result = measure("left", "right");
    check((bool)(result.path_status == CP_GEOM_OK && result.path.length == 16 * MM + 2 * 1500000
                 && result.path.link_count == 2U && result.neck_status == CP_GEOM_OK
                 && result.neck.width >= 299998 && result.neck.width <= 300002
                 && result.neck.layer == 3U), "the track on the back is the only way");
    cp_board_workspace_release(&board);
}

static void test_links_and_ports(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 thru_hole oval (at 0 0) (size 3 2) (drill oval 2 1) (layers *.Cu) (net A)\n"
        " (uuid slot))\n"
        "(pad 2 np_thru_hole circle (at 9 0) (size 3 3) (drill 2) (layers *.Cu) (net A)\n"
        " (uuid npth))\n"
        "(pad 3 smd rect (at 0 9) (size 1 1) (layers F.Cu) (net A) (uuid smd)))\n"
        "(via blind (at 5 5) (size 0.6) (drill 0.3) (layers F.Cu In1.Cu) (net A) (uuid blind))\n"
        "(via (at 7 5) (size 0.6) (drill 0.3) (backdrill (size 0.5) (layers B.Cu In2.Cu))\n"
        " (layers F.Cu B.Cu) (net A) (uuid drilled))\n"
        "(zone (net A) (layers F.Cu B.Cu) (uuid empty)\n"
        " (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9))))\n"
        "(zone (net A) (layer F.Cu) (uuid keepout) (keepout (tracks not_allowed) (vias allowed)\n"
        "  (pads allowed) (copperpour allowed) (footprints allowed))\n"
        "  (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9))))\n";
    CpGeomPort ports[LAYERS];
    uint32_t count = 0U;
    if (!open_body(body)) {
        check(false, "open the board with links");
        return;
    }
    const uint32_t number = net_of("A");
    check((bool)(cp_geom_board_links(&board_index, number, links, LINKS, &count) == CP_GEOM_OK
                 && count == 3U), "a via and a plated pad are links");
    for (uint32_t i = 0U; i < count; ++i) {
        /* A blind via, and a via with a back drill on the two lower layers. */
        const bool upper = (bool)(links[i].at.x == 5 * MM || links[i].at.x == 7 * MM);
        /* The circumference: pi * 0.3 mm, and pi * 1 mm + 2 * 1 mm. */
        check((bool)(links[i].layers == (upper ? 3U : 15U)
                     && links[i].width == (upper ? 942478 : 5141593)), "the hole of a link");
    }
    check((bool)(cp_geom_board_links(&board_index, number, links, 1U, &count) == CP_GEOM_CUT
                 && count == 3U), "a list that is too short for the links");
    check((bool)(cp_geom_board_links(&board_index, CP_BOARD_NONE, links, LINKS, &count)
                 == CP_GEOM_BAD_INPUT && count == 0U), "the links of no net");
    cp_geom_shapes_clear(&list);
    check((bool)(cp_geom_board_ports(&board_index, object("slot"), &list, ports, LAYERS, &count)
                 == CP_GEOM_OK && count == 4U && ports[3].layer == 3U),
          "a pad with a hole has a port on each layer");
    check((bool)(cp_geom_board_ports(&board_index, object("slot"), &list, ports, 2U, &count)
                 == CP_GEOM_FULL), "a list that is too short for the ports");
    check((bool)(cp_geom_board_ports(&board_index, object("smd"), &list, ports, LAYERS, &count)
                 == CP_GEOM_OK && count == 1U && ports[0].at.y == 9 * MM), "a pad on one layer");
    check((bool)(cp_geom_board_ports(&board_index, object("empty"), &list, ports, LAYERS, &count)
                 == CP_GEOM_BAD_INPUT && count == 0U), "a zone has no port");
    cp_geom_shapes_clear(&list);
    check((bool)(cp_geom_board_shapes(&board_index, object("keepout"), 0U, &list) == CP_GEOM_OK
                 && list.shape_count == 0U && list.unfilled == 0U),
          "a rule area has no copper and no missing fill");
    /* The zone without a fill is on the first and on the last layer. */
    check((bool)(net_meshes("A") == CP_GEOM_OK && meshes[0].unfilled == 1U
                 && meshes[1].unfilled == 0U && meshes[2].unfilled == 0U
                 && meshes[3].unfilled == 1U), "each mesh counts its zones without a fill");
    const CpBoardRef part = {CP_BOARD_KIND_FOOTPRINT, 0U};
    check((bool)(cp_geom_board_shapes(&board_index, part, 0U, &list) == CP_GEOM_BAD_INPUT
                 && cp_geom_board_shapes(&board_index, object("smd"), 9U, &list)
                    == CP_GEOM_BAD_INPUT), "a part has no shape, and a board has no layer 9");
    check((bool)(cp_geom_board_mesh(&board_index, number, 9U, &list, &memory, &meshes[1])
                 == CP_GEOM_BAD_INPUT && meshes[1].status == CP_GEOM_BAD_INPUT),
          "a layer that is not on the board");
    cp_board_workspace_release(&board);
}

/* ---- Exits of a pad ------------------------------------------------------- */

/* The distance from a point to the copper of the pad in the list. */
static double pad_distance(CpBoardPoint point)
{
    const CpGeomShape one = {&point, 1U, 0, false};
    double least = 1e30;
    for (uint32_t i = 0U; i < list.shape_count; ++i) {
        CpGeomGap gap;
        if (cp_geom_distance(&one, &list.shapes[i], &gap) == CP_GEOM_OK) {
            least = fmin(least, (double)gap.distance);
        }
    }
    return least;
}

/* A way of the width goes from the middle of the pad in 36 directions. At least one
 * exit is in each of them. */
static bool all_directions(const CpGeomPort *ports, uint32_t count, double width)
{
    static const double turn = 6.28318530717958647692;
    for (int i = 0; i < 36; ++i) {
        const double x = cos(turn * (double)i / 36.0);
        const double y = sin(turn * (double)i / 36.0);
        bool found = false;
        for (uint32_t j = 1U; j < count; ++j) {
            const double dx = (double)(ports[j].at.x - ports[0].at.x);
            const double dy = (double)(ports[j].at.y - ports[0].at.y);
            found = found || (dx * x + dy * y > 0.0 && fabs(dx * y - dy * x) <= 0.5 * width);
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

/* The exits go around each kind of pad, 2 um outside its edge. width is the smallest
 * width of the pad in nanometres. */
static void test_exits_in_pour(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 50 50 30)\n"
        "(pad 1 smd circle (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid round))\n"
        "(pad 2 smd oval (at 10 0 30) (size 3 0.5) (layers F.Cu) (net A) (uuid oval))\n"
        "(pad 3 smd rect (at 0 10 45) (size 2 0.25) (layers F.Cu) (net A) (uuid rect))\n"
        "(pad 4 smd roundrect (at 10 10) (size 1 2) (layers F.Cu) (roundrect_rratio 0.25)\n"
        "  (net A) (uuid soft))\n"
        "(pad 5 smd trapezoid (at -10 0) (size 2 2) (rect_delta 0 1) (layers F.Cu) (net A)\n"
        "  (uuid slope))\n"
        "(pad 6 smd custom (at -10 10) (size 0.5 0.5) (layers F.Cu) (net A)\n"
        "  (options (clearance outline) (anchor circle)) (primitives\n"
        "  (gr_line (start 0 0) (end 2 0) (width 0.4))\n"
        "  (gr_line (start 0 0) (end 0 2) (width 0.4)))\n"
        "  (uuid cross))\n"
        "(pad 8 smd custom (at 20 0) (size 0.2 0.2) (layers F.Cu) (net A)\n"
        "  (options (clearance outline) (anchor rect)) (primitives\n"
        "  (gr_poly (pts (xy -1 -1) (xy 1 -1) (xy 1 1) (xy -1 1)) (width 0) (fill yes)))\n"
        "  (uuid clockwise))\n"
        "(pad 9 smd custom (at 20 10) (size 0.2 0.2) (layers F.Cu) (net A)\n"
        "  (options (clearance outline) (anchor rect)) (primitives\n"
        "  (gr_poly (pts (xy -1 1) (xy 1 1) (xy 1 -1) (xy -1 -1)) (width 0) (fill yes)))\n"
        "  (uuid other_way))\n"
        "(pad 7 thru_hole circle (at 0 -10) (size 2 2) (drill 1) (layers *.Cu) (net A)\n"
        "  (uuid hole)))\n"
        "(zone (net A) (layer F.Cu) (uuid pour) (polygon (pts (xy 0 0) (xy 99 0) (xy 99 99)))\n"
        "(filled_polygon (layer F.Cu) (pts (xy 0 0) (xy 99 0) (xy 99 99) (xy 0 99))))\n";
    static const struct {
        const char *uuid;
        double width;
        uint32_t middles;
    } cases[] = {
        {"round", 1e6, 1U}, {"oval", 5e5, 1U}, {"rect", 2.5e5, 1U}, {"soft", 1e6, 1U},
        {"slope", 1.5e6, 1U}, {"cross", 5e5, 1U}, {"clockwise", 2e6, 1U},
        {"other_way", 2e6, 1U}, {"hole", 2e6, 4U}
    };
    static CpGeomPort ports[PORTS];
    if (!open_body(body) || net_meshes("A") != CP_GEOM_OK) {
        check(false, "open the board with pads in a pour");
        return;
    }
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpBoardRef ref = object(cases[i].uuid);
        uint32_t count = 0U;
        check((bool)(cp_geom_board_exits(&board_index, ref, meshes, &list, ports, PORTS, &count)
                     == CP_GEOM_OK && count >= cases[i].middles + 8U), cases[i].uuid);
        cp_geom_shapes_clear(&list);
        check((bool)(cp_geom_board_shapes(&board_index, ref, 0U, &list) == CP_GEOM_OK),
              cases[i].uuid);
        for (uint32_t j = 0U; j < count; ++j) {
            /* The lines of a round edge are up to 1 um inside it. */
            const double distance = pad_distance(ports[j].at);
            check((bool)(j < cases[i].middles ? distance <= 0.0
                                              : fabs(distance - 2000.0) <= 1002.0),
                  "the distance of an exit");
            check((bool)(j < cases[i].middles || ports[j].layer == 0U), "the layer of an exit");
            /* The lines around the parts of a cross go through each other. */
            check((bool)((ports[j].width > 0) == (j >= cases[i].middles
                                                  && strcmp(cases[i].uuid, "cross") == 0)),
                  "a contact all around has no limit");
        }
        check((bool)(cases[i].middles != 1U || all_directions(ports, count, cases[i].width)),
              "the directions of the exits");
        check((bool)(cp_geom_board_exits(&board_index, ref, meshes, &list, ports, count - 1U,
                                         &count) == CP_GEOM_FULL), "too few places for the exits");
    }
    cp_board_workspace_release(&board);
}

/* Exits are only where other copper leaves the pad. The distance between two
 * positions around this pad is less than 0.4 mm, so each of the tracks has one. */
static void test_exits_to_tracks(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 0.6) (layers F.Cu) (net A) (uuid from))\n"
        "(pad 2 smd rect (at 20 0) (size 1 0.6) (layers F.Cu) (net A) (uuid to))\n"
        "(pad 3 smd rect (at 0 9) (size 1 0.6) (layers F.Cu) (net B) (uuid alone)))\n"
        "(segment (start 0 0) (end 10 0) (width 0.6) (layer F.Cu) (net A))\n"
        "(segment (start 10 0) (end 20 0) (width 0.6) (layer F.Cu) (net A))\n"
        "(segment (start 0 0) (end 0 5) (width 0.4) (layer F.Cu) (net A))\n"
        "(footprint c (layer B.Cu) (at 40 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 0.6) (layers B.Cu) (net C) (uuid back)))\n"
        "(segment (start 40 0) (end 45 0) (width 0.6) (layer B.Cu) (net C))\n";
    static CpGeomPort ports[PORTS];
    uint32_t count = 0U;
    bool down = false;
    bool right = false;
    if (!open_body(body) || net_meshes("A") != CP_GEOM_OK) {
        check(false, "open the board with pads on tracks");
        return;
    }
    check((bool)(cp_geom_board_exits(&board_index, object("from"), meshes, &list, ports, PORTS,
                                     &count) == CP_GEOM_OK && count > 2U), "exits to tracks");
    for (uint32_t i = 1U; i < count; ++i) {
        const bool below = (bool)(ports[i].at.y == 302000 && abs(ports[i].at.x) <= 200000);
        const bool beside = (bool)(ports[i].at.x >= 500000 && ports[i].at.x <= 502000);
        check((bool)(below || beside), "an exit without copper");
        down = down || below;
        right = right || beside;
    }
    check((bool)(down && right), "an exit on each track");
    const Result result = measure("from", "to");
    check((bool)(result.neck_status == CP_GEOM_OK && result.neck.width >= 599990
                 && result.neck.width <= 600000), "the width of the wide track");
    check((bool)(net_meshes("B") == CP_GEOM_OK
                 && cp_geom_board_exits(&board_index, object("alone"), meshes, &list, ports, PORTS,
                                        &count) == CP_GEOM_OK && count == 1U),
          "a pad without a track has only its middle");
    check((bool)(net_meshes("C") == CP_GEOM_OK
                 && cp_geom_board_exits(&board_index, object("back"), meshes, &list, ports, PORTS,
                                        &count) == CP_GEOM_OK
                 && count > 1U && ports[0].layer == 3U && ports[1].layer == 3U),
          "a pad on the back has its exits there");
    cp_board_workspace_release(&board);
}

/* The round end of a track is only a little in the pad. The contact is then the
 * narrowest place, at each position along the edge and also at a round pad. */
static void test_thin_contact(void)
{
    static const double depths[] = {0.005, 0.02, 0.06};
    static const double width = 0.5;
    for (uint32_t i = 0U; i < 3U * 7U * 2U; ++i) {
        static char body[TEXT_CAP / 2];
        const double deep = depths[i % 3U];
        const double y = 0.05 * (double)(i / 3U % 7U);
        const bool round = (bool)(i / 21U == 1U);
        const double edge = round ? sqrt(0.25 - y * y) : 0.5;
        const int written = snprintf(body, sizeof body,
            "(footprint a (layer F.Cu) (at 0 0)\n"
            "(pad 1 smd %s (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid left)))\n"
            "(footprint b (layer F.Cu) (at 10 0)\n"
            "(pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid right)))\n"
            "(segment (start %.6f %.6f) (end 10 %.6f) (width %.1f) (layer F.Cu) (net A))\n",
            round ? "circle" : "rect",
            round ? (0.5 + 0.5 * width - deep) * edge * 2.0 : edge + 0.5 * width - deep,
            round ? (0.5 + 0.5 * width - deep) * y * 2.0 : y,
            round ? (0.5 + 0.5 * width - deep) * y * 2.0 : y, width);
        if (written <= 0 || (size_t)written >= sizeof body || !open_body(body)) {
            check(false, "open the board with a thin contact");
            return;
        }
        /* Half of the width of a circle with the radius r at the depth h is
         * sqrt(2 * r * h - h * h). Around a round pad, the depth of both circles
         * together is deep. The errors are those of three times the error of a curve. */
        const double radius = round ? 1.0 / (1.0 / (0.5 * width) + 1.0 / 0.5) : 0.5 * width;
        const double low = 1.98 * sqrt(2.0 * radius * (deep - 0.002) - deep * deep);
        const double high = 2.02 * sqrt(2.0 * radius * (deep + 0.003));
        const Result away = measure("left", "right");
        const Result back = measure("right", "left");
        check((bool)(away.neck_status == CP_GEOM_OK && back.neck_status == CP_GEOM_OK
                     && (double)away.neck.width >= low * (double)MM
                     && (double)away.neck.width <= high * (double)MM
                     && away.neck.width == back.neck.width), "the width of a thin contact");
        check((bool)(away.neck.from.x < MM && back.neck.from.x < MM), "the place of the contact");
        cp_board_workspace_release(&board);
    }
}

/* The end of a wide track around two corners of a pad. The largest distance in the
 * contact is not the one between its two ends. */
static void check_wide_tracks(double off)
{
    static const char *const names[] = {"right", "left", "up", "down"};
    static CpGeomPort ports[PORTS];
    static char body[TEXT_CAP / 2];
    const int written = snprintf(body, sizeof body,
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 0.6) (layers F.Cu) (net A) (uuid right))\n"
        "(pad 2 smd rect (at 0 9) (size 1 0.6) (layers F.Cu) (net A) (uuid left))\n"
        "(pad 3 smd rect (at 20 0) (size 0.6 1) (layers F.Cu) (net A) (uuid up))\n"
        "(pad 4 smd rect (at 20 9) (size 0.6 1) (layers F.Cu) (net A) (uuid down)))\n"
        "(segment (start 0.6 %.3f) (end 5 %.3f) (width 1) (layer F.Cu) (net A))\n"
        "(segment (start -0.6 %.3f) (end -5 %.3f) (width 1) (layer F.Cu) (net A))\n"
        "(segment (start %.3f -0.6) (end %.3f -5) (width 1) (layer F.Cu) (net A))\n"
        "(segment (start %.3f 9.6) (end %.3f 15) (width 1) (layer F.Cu) (net A))\n",
        off, off, 9.0 + off, 9.0 + off, 20.0 + off, 20.0 + off, 20.0 + off, 20.0 + off);
    if (written <= 0 || (size_t)written >= sizeof body || !open_body(body)
        || net_meshes("A") != CP_GEOM_OK) {
        check(false, "open the board with wide tracks");
        return;
    }
    /* The contact ends 0.302 mm from the middle of the pad, at 0.6 - sqrt(0.5^2 -
     * (0.302 - off)^2) in the other direction. The far corner is at 0.502 mm. */
    const double side = 0.302 - fabs(off);
    const double expected = hypot(0.604, 0.502 - 0.6 + sqrt(0.25 - side * side)) * (double)MM;
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        uint32_t count = 0U;
        check((bool)(cp_geom_board_exits(&board_index, object(names[i]), meshes, &list, ports,
                                         PORTS, &count) == CP_GEOM_OK && count > 2U), names[i]);
        for (uint32_t j = 1U; j < count; ++j) {
            check((bool)(fabs((double)ports[j].width - expected) <= 3000.0),
                  "the width of a contact around corners");
        }
    }
    cp_board_workspace_release(&board);
}

static void test_contact_around_corners(void)
{
    check_wide_tracks(0.0);
    check_wide_tracks(0.05);
    check_wide_tracks(-0.05);
}

/* The line around a large round pad has more than 100 sides. */
static void test_large_round_pad(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd circle (at 0 0) (size 40 40) (layers F.Cu) (net A) (uuid large)))\n"
        "(segment (start 0 0) (end 30 0) (width 0.5) (layer F.Cu) (net A))\n"
        "(segment (start 0 0) (end 0 30) (width 0.2) (layer F.Cu) (net A))\n";
    static CpGeomPort ports[PORTS];
    uint32_t count = 0U;
    if (!open_body(body) || net_meshes("A") != CP_GEOM_OK) {
        check(false, "open the board with a large round pad");
        return;
    }
    check((bool)(cp_geom_board_exits(&board_index, object("large"), meshes, &list, ports, PORTS,
                                     &count) == CP_GEOM_OK && count == 3U
                 && abs(ports[1].width - ports[2].width) >= 299990
                 && abs(ports[1].width - ports[2].width) <= 300010), "one exit for each track");
    cp_board_workspace_release(&board);
}

/* A track beside the pad with a gap of 1.5 um does not touch it. */
static void test_no_contact(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu) (net A) (uuid left)))\n"
        "(segment (start 0.6015 -3) (end 0.6015 3) (width 0.2) (layer F.Cu) (net A))\n"
        "(segment (start -0.6 -3) (end -0.6 3) (width 0.2) (layer F.Cu) (net A))\n";
    static CpGeomPort ports[PORTS];
    uint32_t count = 0U;
    if (!open_body(body) || net_meshes("A") != CP_GEOM_OK) {
        check(false, "open the board with a small gap");
        return;
    }
    check((bool)(cp_geom_board_exits(&board_index, object("left"), meshes, &list, ports, PORTS,
                                     &count) == CP_GEOM_OK && count > 1U), "exits to one track");
    for (uint32_t i = 1U; i < count; ++i) {
        check((bool)(ports[i].at.x < 0 && ports[i].width >= MM && ports[i].width <= MM + 10000),
              "the contact with the side of a track");
    }
    cp_board_workspace_release(&board);
}

/* An array that is too small gives a status, and never a part of the exits. count is
 * then not more than the capacity. */
static void test_small_lists(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd roundrect (at 0 0) (size 1 1) (layers F.Cu) (roundrect_rratio 0.25) (net A)\n"
        " (uuid soft)))\n"
        "(segment (start 0 0) (end 9 0) (width 0.4) (layer F.Cu) (net A))\n";
    static CpGeomPort ports[PORTS];
    const uint32_t complete = list.point_capacity;
    CpGeomStatus status = CP_GEOM_FULL;
    uint32_t count = 0U;
    if (!open_body(body) || net_meshes("A") != CP_GEOM_OK) {
        check(false, "open the board for small lists");
        return;
    }
    for (uint32_t i = 0U; status == CP_GEOM_FULL && i < 1000U; ++i) {
        list.point_capacity = i;
        status = cp_geom_board_exits(&board_index, object("soft"), meshes, &list, ports, PORTS,
                                     &count);
        check((bool)(status == CP_GEOM_OK || (status == CP_GEOM_FULL && count <= 1U)),
              "a list that is too small");
    }
    check((bool)(status == CP_GEOM_OK && count > 1U && list.point_capacity > 20U),
          "a list that is sufficient");
    list.point_capacity = complete;
    cp_board_workspace_release(&board);
}

/* A pad in the middle of many tracks, with two contacts for each one. */
static CpGeomStatus exits_to_many(int tracks, uint32_t *count)
{
    static char body[TEXT_CAP / 2];
    static CpGeomPort ports[PORTS];
    int used = snprintf(body, sizeof body,
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd rect (at 0 0) (size 50 1) (layers F.Cu) (net A) (uuid comb)))\n");
    for (int i = 0; i < tracks && used > 0 && (size_t)used < sizeof body; ++i) {
        const double x = 0.5 * (double)(i - tracks / 2);
        used += snprintf(body + used, sizeof body - (size_t)used,
            "(segment (start %.1f -5) (end %.1f 5) (width 0.1) (layer F.Cu) (net A))\n", x, x);
    }
    if (used <= 0 || (size_t)used >= sizeof body || !open_body(body)
        || net_meshes("A") != CP_GEOM_OK) {
        return CP_GEOM_NOT_READY;
    }
    const CpGeomStatus status = cp_geom_board_exits(&board_index, object("comb"), meshes, &list,
                                                    ports, PORTS, count);
    cp_board_workspace_release(&board);
    return status;
}

static void test_many_contacts(void)
{
    uint32_t count = 0U;
    check((bool)(exits_to_many(64, &count) == CP_GEOM_OK && count == 1U + 2U * 64U),
          "each track has its positions");
    check((bool)(exits_to_many(65, &count) == CP_GEOM_FULL), "too many contacts");
}

/* ---- Limits ------------------------------------------------------------------ */

/* Objects outside of the range of the geometry must give a status and no overflow. */
static void test_range(void)
{
    static const char body[] =
        "(segment (start 0 0) (end 2000 0) (width 0.2) (layer F.Cu) (net A) (uuid track))\n"
        "(gr_circle (center -2000 -2000) (end 2000 2000) (stroke (width 1) (type solid))\n"
        "  (fill no) (layer F.Cu) (net A) (uuid circle))\n"
        "(gr_circle (center -900 -900) (end 900 900) (stroke (width 1) (type solid))\n"
        "  (fill no) (layer F.Cu) (net A) (uuid large))\n"
        "(gr_rect (start -2000 -2000) (end 2000 2000) (stroke (width 1) (type solid))\n"
        "  (fill no) (layer F.Cu) (net A) (uuid rect))\n"
        "(footprint a (layer F.Cu) (at 2000 2000 45)\n"
        "(pad 1 smd rect (at 0 0 45) (size 2000 2000) (layers F.Cu) (net A) (uuid pad)))\n"
        "(footprint b (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd trapezoid (at 0 0) (size 2147 2147) (rect_delta -2147 -2147) (layers F.Cu)\n"
        " (net A) (uuid less))\n"
        "(pad 2 smd trapezoid (at 0 0) (size 2147 2147) (rect_delta 2147 2147) (layers F.Cu)\n"
        " (net A) (uuid more)))\n"
        "(via (at 2100 0) (size 0.8) (drill 0.4) (layers F.Cu B.Cu) (net A) (uuid via))\n";
    static const char *const names[] = {
        "track", "circle", "large", "rect", "pad", "less", "more", "via"};
    if (!open_body(body)) {
        check(false, "open the board with far objects");
        return;
    }
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        check((bool)(object_mesh(names[i], 0U) == CP_GEOM_OUT_OF_RANGE), names[i]);
    }
    cp_geom_shapes_clear(&list);
    check((bool)(cp_geom_board_shapes(&board_index, object("rect"), 0U, &list)
                 == CP_GEOM_OUT_OF_RANGE), "the shapes of a far rectangle");
    cp_geom_memory_reset(&memory);
    check((bool)(cp_geom_board_mesh(&board_index, net_of("A"), 0U, &list, &memory, &meshes[0])
                 == CP_GEOM_OUT_OF_RANGE && meshes[0].status == CP_GEOM_OUT_OF_RANGE),
          "a net with far objects has no result");
    cp_board_workspace_release(&board);
}

/* Each list that is too short gives CP_GEOM_FULL. */
static void test_full(void)
{
    static const char *const names[] = {
        "11111111-aaaa-4aaa-8aaa-000000000001", "c0b0a1d0-0000-4000-8000-00000000003d",
        "c0b0a1d0-0000-4000-8000-00000000003c", "c0b0a1d0-0000-4000-8000-000000000033"};
    if (!open_path(fixture_path)) {
        check(false, "open the fixture");
        return;
    }
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        const CpBoardRef ref = object(names[i]);
        cp_geom_shapes_clear(&list);
        check((bool)(cp_geom_board_shapes(&board_index, ref, 0U, &list) == CP_GEOM_OK
                     && list.shape_count > 0U), names[i]);
        const uint32_t need = list.point_count;
        const uint32_t count = list.shape_count;
        for (uint32_t room = 0U; room < need; ++room) {
            cp_geom_shapes_clear(&list);
            list.point_capacity = room;
            check((bool)(cp_geom_board_shapes(&board_index, ref, 0U, &list) == CP_GEOM_FULL),
                  "too few points");
        }
        list.point_capacity = VERTICES;
        cp_geom_shapes_clear(&list);
        list.shape_capacity = count - 1U;
        check((bool)(cp_geom_board_shapes(&board_index, ref, 0U, &list) == CP_GEOM_FULL),
              "too few shapes");
        list.shape_capacity = SHAPES;
    }
    cp_board_workspace_release(&board);
}

/* ---- Fixture ----------------------------------------------------------------- */

/* The pieces, holes and areas in um2 that KiCad 10.0.9 gives for the fixture. Each
 * edge can be 1 um from the edge of KiCad. length is the length of all edges. */
static void test_fixture(void)
{
    static const struct {
        const char *net;
        CpBoardLayer layer;
        uint32_t pieces;
        double area;
        double length;
    } cases[] = {
        {"GND", 2U, 3U, 1325493.5, 7.1}, {"GND", 3U, 3U, 3276105.7, 10.7},
        {"VCC", 0U, 1U, 2007390.0, 5.1}, {"VCC", 3U, 2U, 3016933.7, 12.3}
    };
    if (!open_path(fixture_path)) {
        check(false, "open the fixture");
        return;
    }
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        cp_geom_memory_reset(&memory);
        check((bool)(cp_geom_board_mesh(&board_index, net_of(cases[i].net), cases[i].layer, &list,
                                        &memory, &meshes[0]) == CP_GEOM_OK
                     && meshes[0].piece_count == cases[i].pieces && meshes[0].hole_count == 0U
                     && fabs((double)meshes[0].area / 1e6 - cases[i].area)
                         <= 1000.0 * cases[i].length), "the copper of a net in the fixture");
    }
    cp_board_workspace_release(&board);
}

int main(int argc, char **argv)
{
    cp_error_clear(&error);
    if (argc != 3
        || snprintf(fixture_path, sizeof fixture_path,
                    "%s/kicad-10/current/all-objects.kicad_pcb", argv[1]) <= 0
        || snprintf(work_path, sizeof work_path, "%s/geom.kicad_pcb", argv[2]) <= 0) {
        return 2;
    }
    test_pad_outlines();
    test_graphic_outlines();
    test_unused_copper();
    test_unused_pairs();
    test_unused_drills();
    test_pour();
    test_links_and_ports();
    test_exits_in_pour();
    test_exits_to_tracks();
    test_thin_contact();
    test_no_contact();
    test_large_round_pad();
    test_contact_around_corners();
    test_small_lists();
    test_many_contacts();
    test_range();
    test_full();
    test_fixture();
    if (failures != 0) {
        return 1;
    }
    return puts("PASS unit_geom_board") == EOF ? 1 : 0;
}
