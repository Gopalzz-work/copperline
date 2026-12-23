/* Tests for the copper of a board: from the board file to shapes and measurements.
 * Usage: copperline-geom-board-tests <boards-directory> <work-directory> */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../src/cp_limits.h"
#include "geom_board_testing.h"

static char fixture_path[CP_PATH_CAP];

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
        const bool good = (bool)(gt_object_mesh(one->uuid, 0U) == CP_GEOM_OK
            && fabs((double)gt.meshes[0].area / 1e6 - one->area) <= error_um2
            && copper_at(&gt.meshes[0], one->in) && !copper_at(&gt.meshes[0], one->out));
        gt_check(good, one->uuid);
        if (!good) {
            printf("  area %.1f um2, expected %.1f\n", (double)gt.meshes[0].area / 1e6, one->area);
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
    if (!gt_open(body)) {
        gt_check(false, "open the board with pads");
        return;
    }
    check_outlines(cases, sizeof cases / sizeof cases[0]);
    gt_close();
}

/* KiCad 10.0.9 reads each of these pads as a rectangle with round corners. Those with a "2" have
 * no cut corner. The custom pad has no other shapes. The last pad stays a rectangle. */
static void test_cut_forms(void)
{
#define ROUND(form, y, more, name) \
        "(pad 1 smd " form " (at 0 " y ") (size 2 1.2) (rect_delta 0 0.4) (layers F.Cu)\n" \
        "  (chamfer_ratio 0.5) " more "(uuid " name "))\n"
#define CUT(form, y, name) ROUND(form, y, "(chamfer top_left) ", name)
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n" CUT("rect", "0", "rect")
        CUT("trapezoid", "5", "trap") CUT("oval", "10", "oval") CUT("circle", "15", "circle")
        CUT("roundrect", "20", "round")
        ROUND("custom", "25", "(chamfer top_left) (options (clearance outline) (anchor rect))"
              " (primitives (gr_line (start 0 0) (end 3 0) (width 0.2))) ", "custom")
        ROUND("rect", "30", "", "rect2") ROUND("circle", "35", "(chamfer) ", "circle2")
        ROUND("oval", "40", "", "oval2")
        "(pad 1 smd rect (at 0 45) (size 2 1.2) (layers F.Cu) (chamfer_ratio 0) (chamfer)\n"
        "  (uuid no_cut)))\n";
#undef CUT
#undef ROUND
    static const OutlineCase cases[] = {
        {"rect", 2162057.0, 1.5, {880000, 450000}, {-800000, -400000}},
        {"trap", 2162057.0, 1.5, {880000, 5450000}, {-800000, 4600000}},
        {"oval", 2162057.0, 1.5, {880000, 10450000}, {-800000, 9600000}},
        {"circle", 2162057.0, 1.5, {880000, 15450000}, {-800000, 14600000}},
        {"round", 2162057.0, 1.5, {880000, 20450000}, {-800000, 19600000}},
        {"custom", 2162057.0, 1.5, {880000, 25450000}, {1100000, 25000000}},
        {"rect2", 2322743.0, 1.9, {880000, 30450000}, {-950000, 29450000}},
        {"circle2", 2322743.0, 1.9, {880000, 35450000}, {-950000, 34450000}},
        {"oval2", 2322743.0, 1.9, {880000, 40450000}, {-950000, 39450000}},
        {"no_cut", 2400000.0, 0.0, {990000, 45590000}, {1010000, 45000000}}
    };
    if (!gt_open(body)) {
        gt_check(false, "open the board with cut pads");
        return;
    }
    check_outlines(cases, sizeof cases / sizeof cases[0]);
    gt_close();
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
    if (!gt_open(body)) {
        gt_check(false, "open the board with shapes");
        return;
    }
    check_outlines(cases, sizeof cases / sizeof cases[0]);
    gt_check((bool)(gt_object_mesh("hatch", 0U) == CP_GEOM_OK && gt.list.hatched == 1U
                 && gt.list.shape_count == 1U && gt.meshes[0].hole_count == 1U),
          "a hatched shape has only its line, and the list counts it");
    gt_check((bool)(gt_net_meshes("A") == CP_GEOM_OK && gt.meshes[0].hatched == 1U
                 && gt.meshes[1].hatched == 0U), "each mesh counts its hatched shapes");
    gt_check((bool)(gt_object_mesh("line", 1U) == CP_GEOM_OK && gt.list.shape_count == 0U),
          "no copper on another layer");
    gt_close();
}

/* ---- Copper only at a connection -------------------------------------------- */

static void check_layers(const char *uuid, const char *expected)
{
    for (uint32_t i = 0U; i < (uint32_t)GT_LAYERS; ++i) {
        cp_geom_shapes_clear(&gt.list);
        const bool good = (bool)(cp_geom_board_shapes(&gt.index, gt_object(uuid),
                                                      (CpBoardLayer)i, &gt.list) == CP_GEOM_OK
            && (gt.list.shape_count > 0U) == (expected[i] == '+'));
        gt_check(good, uuid);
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
    if (!gt_open(body)) {
        gt_check(false, "open the board with unused layers");
        return;
    }
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        check_layers(expected[i][0], expected[i][1]);
    }
    gt_close();
}

/* A search for a connection adds the shapes of the other object to the list, and removes
 * them again with their count of hatched shapes. */
static void test_unused_hatched(void)
{
    static const char body[] =
        "(via (at 0 0) (size 0.8) (drill 0.4) (layers F.Cu B.Cu) (remove_unused_layers yes)\n"
        "  (keep_end_layers yes) (net A) (uuid via))\n"
        "(footprint f (layer F.Cu) (at 0.5 0) (pad 1 thru_hole custom (at 0 0) (size 1 1)\n"
        "  (drill 0.5) (layers *.Cu) (net A) (options (clearance outline) (anchor circle))\n"
        "  (primitives (gr_poly (pts (xy 0 0) (xy 3 0) (xy 3 3)) (width 0.1) (fill hatch)))\n"
        "  (uuid pad)))\n";
    if (!gt_open(body)) {
        gt_check(false, "open the board with a hatched pad");
        return;
    }
    gt_check((bool)(gt_object_mesh("pad", 1U) == CP_GEOM_OK && gt.list.hatched == 1U),
             "a pad with a hatched shape");
    gt_check((bool)(gt_object_mesh("via", 1U) == CP_GEOM_OK && gt.list.hatched == 0U
                    && gt.list.shape_count == 1U), "a via beside a hatched shape");
    gt_close();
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
    if (!gt_open(body)) {
        gt_check(false, "open the board with pairs");
        return;
    }
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        check_layers(expected[i][0], expected[i][1]);
    }
    gt_close();
}

typedef struct {
    const char *uuid;
    const char *layers;
} Kept;

/* Compare the layers with copper of each object of a board. */
static void check_board(const char *body, const Kept *kept, size_t count, const char *what)
{
    if (!gt_open(body)) {
        gt_check(false, what);
        return;
    }
    for (size_t i = 0U; i < count; ++i) {
        check_layers(kept[i].uuid, kept[i].layers);
    }
    gt_close();
}

#define VIA(x, y, size, more) \
    "(via (at " x " " y ") (size " size ") (drill 0.4) (layers F.Cu B.Cu) " more ")\n"
#define LOWER(x, y, more) \
    "(via blind (at " x " " y ") (size 1.2) (drill 0.4) (layers In2.Cu B.Cu) " more ")\n"
#define UPPER(x, y, more) \
    "(via blind (at " x " " y ") (size 1.2) (drill 0.4) (layers F.Cu In1.Cu) " more ")\n"
#define PART(x, y, kind, more) \
    "(footprint a (layer F.Cu) (at " x " " y ")\n" \
    "(pad 1 " kind " circle (at 0 0) (size 2 2) " more "))\n"
#define ALL "(remove_unused_layers yes) (keep_end_layers no) (net A)"
#define DRILL(size, last) "(backdrill (size " size ") (layers B.Cu " last "))"
#define THIRD(size) "(tertiary_drill (size " size ") (layers F.Cu In1.Cu))"

/* A back drill is the hole on its layers, but KiCad looks no farther than the copper
 * and the normal hole. A pad without a plated hole counts only for its first copper
 * layer. KiCad 10.0.9 keeps the copper on the same layers. The layers of a back drill have
 * no copper. */
static void test_unused_drills(void)
{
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
    static const Kept kept[] = {
        {"near1", "++++"}, {"near2", "++--"}, {"far1", "----"}, {"far2", "----"},
        {"large1", "----"}, {"large2", "----"}, {"lower1", "----"}, {"lower2", "++--"},
        {"ends1", "+---"}, {"ends2", "+--+"}, {"middle1", "-+--"}, {"middle2", "-+-+"},
        {"above1", "----"}, {"above2", "-+-+"}, {"bare1", "+---"}, {"bare2", "++++"},
        {"two1", "----"}, {"two2", "++++"}, {"one1", "+---"}, {"one2", "++++"}
    };
    check_board(body, kept, sizeof kept / sizeof kept[0], "open the board with back drills");
}

/* A tertiary drill has the size of the normal hole. */
static void test_unused_tertiary(void)
{
    static const char body[] =
        VIA("0", "50", "1.2", ALL "(uuid third1)")
        VIA("0.55", "50", "1.2", THIRD("0.9") ALL "(uuid third2)")
        VIA("0", "55", "1.2", ALL "(uuid small1)")
        VIA("0.35", "55", "1.2", THIRD("0.9") ALL "(uuid small2)")
        UPPER("0", "60", ALL "(uuid upper1)")
        VIA("0.7", "60", "1.2", THIRD("0.9") "(net A) (uuid upper2)");
    static const Kept kept[] = {
        {"third1", "----"}, {"third2", "----"}, {"small1", "++++"}, {"small2", "--++"},
        {"upper1", "----"}, {"upper2", "--++"}
    };
    check_board(body, kept, sizeof kept / sizeof kept[0], "open the board with tertiary drills");
}

/* A large back drill reaches the hole of a pad, but KiCad looks no farther than the copper of
 * the pad. For a turned pad with round or cut corners, this is the copper that it really has.
 * KiCad 10.0.9 keeps the copper on the same layers. */
static void test_unused_corners(void)
{
#define PAD(y, turn, form, offset, name) \
        "(footprint a (layer F.Cu) (at 0 " y " " turn ")\n" \
        "(pad 1 thru_hole " form " (at 0 0 " turn ") (size 1.2 1.2) (drill 0.5" offset ")\n" \
        " (layers *.Cu) " ALL " (uuid " name ")))\n"
#define SHIFTED(y, form, offset, name) PAD(y, "45", form, offset, name)
#define TURNED(y, form, name) SHIFTED(y, form, "", name)
#define CUT(name, corners) name ") (chamfer_ratio 0.5) (chamfer " corners
#define SHARP(name, corners) CUT(name ") (roundrect_rratio 0", corners)
#define ALL_CORNERS "top_left top_right bottom_left bottom_right"
#define BESIDE(x, y) VIA(x, y, "0.6", DRILL("2", "B.Cu") "(net A)")
    static const char body[] =
        TURNED("0", "rect", "rect1") BESIDE("1.1", "0")
        TURNED("5", "rect", "rect2") BESIDE("1.2", "5")
        TURNED("15", "roundrect", "round1) (roundrect_rratio 0.5") BESIDE("0.85", "15")
        TURNED("20", "roundrect", "round2) (roundrect_rratio 0.5") BESIDE("0.95", "20")
        TURNED("25", "roundrect", SHARP("cut1", ALL_CORNERS)) BESIDE("0.7", "25")
        TURNED("30", "roundrect", SHARP("cut2", ALL_CORNERS)) BESIDE("0.75", "30")
        TURNED("35", "rect", CUT("cut3", ALL_CORNERS)) BESIDE("0.7", "35")
        TURNED("40", "rect", CUT("cut4", ALL_CORNERS)) BESIDE("0.75", "40")
        PAD("45", "90", "rect", "", CUT("cut5", ALL_CORNERS)) BESIDE("0.85", "45.85");
    static const Kept kept[] = {
        {"rect1", "++++"}, {"rect2", "----"}, {"round1", "++++"}, {"round2", "----"},
        {"cut1", "++++"}, {"cut2", "----"}, {"cut3", "++++"}, {"cut4", "----"},
        {"cut5", "++++"}
    };
    check_board(body, kept, sizeof kept / sizeof kept[0], "open the board with turned pads");
}

/* The same with only one cut corner, and with copper that is not in the middle of the hole. */
static void test_unused_one_corner(void)
{
    static const char body[] =
        SHIFTED("0", "roundrect", "", SHARP("one1", "top_left")) BESIDE("-0.75", "0")
        SHIFTED("5", "roundrect", "", SHARP("one2", "top_left")) BESIDE("0.75", "5")
        SHIFTED("15", "roundrect", " (offset 0.2 0)", SHARP("one3", "top_right"))
        BESIDE("0", "14.2")
        SHIFTED("20", "roundrect", " (offset 0.2 0)", SHARP("one4", "top_right"))
        BESIDE("0", "19.1")
        SHIFTED("25", "roundrect", " (offset 0.2 0)", SHARP("one5", "top_right"))
        BESIDE("0", "25.95")
        SHIFTED("30", "roundrect", " (offset 0.2 0)", SHARP("one6", "top_right"))
        BESIDE("0", "31.05")
        SHIFTED("35", "roundrect", "", SHARP("one7", "bottom_left")) BESIDE("0.75", "35")
        SHIFTED("40", "roundrect", "", SHARP("one8", "bottom_right")) BESIDE("0.75", "40");
#undef ALL_CORNERS
#undef SHARP
#undef CUT
#undef TURNED
#undef SHIFTED
#undef PAD
#undef BESIDE
    static const Kept kept[] = {
        {"one1", "----"}, {"one2", "++++"}, {"one3", "++++"}, {"one4", "----"},
        {"one5", "++++"}, {"one6", "----"}, {"one7", "++++"}, {"one8", "----"}
    };
    check_board(body, kept, sizeof kept / sizeof kept[0], "open the board with a cut corner");
}

#undef VIA
#undef LOWER
#undef UPPER
#undef PART
#undef ALL
#undef DRILL
#undef THIRD

/* A slot that is longer than the copper of its pad. The other pad touches only one end of
 * the slot, which turns with the pad. KiCad 10.0.9 keeps the copper on the same layers. */
static void test_unused_slots(void)
{
#define ALL "(remove_unused_layers yes) (keep_end_layers no) (net A)"
#define SLOT(place, turn, offset, more) \
        "(footprint a (layer F.Cu) (at 0 " place " " turn ")\n" \
        "(pad 1 thru_hole rect (at 0 0 " turn ") (size 1 1) (drill oval 3 1" offset ")\n" \
        " (layers *.Cu) " ALL more "))\n"
#define PART(place, more) \
        "(footprint b (layer F.Cu) (at " place ")\n" \
        "(pad 1 smd rect (at 0 0) (size 0.4 0.4) (layers F.Cu) (net A) " more "))\n"
    static const char body[] =
        SLOT("0", "0", "", "(uuid flat1)") PART("1.4 0", "(uuid flat2)")
        SLOT("5", "90", "", "(uuid up1)") PART("0 3.6", "(uuid up2)")
        SLOT("10", "30", "", "(uuid turned1)") PART("1.2 9.3", "(uuid turned2)")
        SLOT("15", "30", "", "(uuid below1)") PART("1.2 15.7", "(uuid below2)")
        SLOT("20", "0", "", "(uuid far1)") PART("1.75 20", "(uuid far2)")
        SLOT("25", "0", " (offset 1 0)", "(uuid moved1)") PART("-1.4 25", "(uuid moved2)");
#undef ALL
#undef SLOT
#undef PART
    static const char *const expected[][2] = {
        {"flat1", "+---"}, {"up1", "+---"}, {"turned1", "+---"}, {"below1", "----"},
        {"far1", "----"}, {"moved1", "+---"}, {"flat2", "+---"}, {"moved2", "+---"}
    };
    if (!gt_open(body)) {
        gt_check(false, "open the board with slots");
        return;
    }
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        check_layers(expected[i][0], expected[i][1]);
    }
    gt_close();
}

/* An unplated pad keeps the copper of a via only when it has copper around its own hole.
 * KiCad 10.0.9 compares the sizes of a circle and an oval in the middle of the hole, and for
 * a circle only its width. */
static void test_unused_unplated(void)
{
#define PAIR(place, pad, name) \
        "(footprint a (layer F.Cu) (at 0 " place ")\n" \
        "(pad 1 np_thru_hole " pad " (layers *.Cu) (net A)))\n" \
        "(via (at 0.15 " place ".2) (size 1.2) (drill 0.4) (layers F.Cu B.Cu)\n" \
        " (remove_unused_layers yes) (keep_end_layers no) (net A) (uuid " name "))\n"
    static const char body[] =
        PAIR("0", "circle (at 0 0) (size 1.4 1.4) (drill 1.39)", "ring")
        PAIR("5", "circle (at 0 0) (size 1.4 1.4) (drill 1.4)", "no_ring")
        PAIR("10", "circle (at 0 0) (size 1.4 1.4) (drill oval 1.5 0.5)", "wide_slot")
        PAIR("15", "circle (at 0 0) (size 1.4 1.4) (drill oval 0.5 1.6)", "high_slot")
        PAIR("20", "circle (at 0 0) (size 1.4 1.4) (drill 1.6 (offset 0.1 0))", "moved")
        PAIR("25", "oval (at 0 0) (size 1 2) (drill oval 1 2)", "no_oval")
        PAIR("30", "oval (at 0 0) (size 1.2 2) (drill oval 1 2)", "wide_oval")
        PAIR("35", "oval (at 0 0) (size 1 2.2) (drill oval 1 2)", "high_oval")
        PAIR("40", "rect (at 0 0) (size 1.4 1.4) (drill 1.6)", "corners")
        PAIR("45", "circle (at 0 0) (size 1.4 1.4) (drill 1.4) (chamfer top_left)", "cut")
        PAIR("50", "oval (at 0 0) (size 1 2) (drill oval 1 2) (chamfer top_left)", "cut_oval");
#undef PAIR
    static const char *const expected[][2] = {
        {"ring", "+---"}, {"no_ring", "----"}, {"wide_slot", "----"}, {"high_slot", "+---"},
        {"moved", "+---"}, {"no_oval", "----"}, {"wide_oval", "+---"}, {"high_oval", "+---"},
        {"cut", "+---"}, {"cut_oval", "+---"},
        {"corners", "+---"}
    };
    if (!gt_open(body)) {
        gt_check(false, "open the board with unplated pads");
        return;
    }
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        check_layers(expected[i][0], expected[i][1]);
    }
    gt_close();
}

/* ---- Measurements on a board ------------------------------------------------ */

/* A pour of 20 x 10 mm between two pads, with a slot from the lower and one from
 * the upper edge. The first text is y of the lower corners of the slots. A via and
 * a track on the back are a second way. */
static bool open_pour(const char *low, const char *high, const char *second)
{
    static char body[GT_TEXT / 2];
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
    return (bool)(written > 0 && (size_t)written < sizeof body && gt_open(body));
}

/* The length and the width follow the copper that is really there. */
static void test_pour(void)
{
    static const char second[] =
        "(via (at 4 5) (size 0.8) (drill 0.4) (layers F.Cu B.Cu) (net A) (uuid v1))\n"
        "(via (at 16 5) (size 0.8) (drill 0.4) (layers F.Cu B.Cu) (net A) (uuid v2))\n"
        "(segment (start 4 5) (end 16 5) (width 0.3) (layer B.Cu) (net A))\n";
    gt_check(open_pour("3", "7", ""), "open a pour");
    GtResult result = gt_measure("left", "right");
    gt_check((bool)(result.path_status == CP_GEOM_OK && result.path.length == 16 * GT_MM
                 && result.neck_status == CP_GEOM_OK && result.neck.width == 4 * GT_MM),
          "a pour with a wide bridge");
    gt_close();
    gt_check(open_pour("4.9", "5.1", ""), "open a narrowed pour");
    result = gt_measure("left", "right");
    gt_check((bool)(result.path_status == CP_GEOM_OK && result.path.length == 16 * GT_MM
                 && result.neck.width == 200000 && result.neck.layer == 0U
                 && result.neck.from.x >= 9 * GT_MM && result.neck.from.x <= 11 * GT_MM),
          "a narrowed pour");
    gt_close();
    /* The two slots go past each other, so the pour has two pieces. */
    gt_check(open_pour("7", "7", ""), "open a cut pour");
    result = gt_measure("left", "right");
    gt_check((bool)(result.path_status == CP_GEOM_NOT_CONNECTED
                 && result.neck_status == CP_GEOM_NOT_CONNECTED), "a cut pour");
    gt_close();
    gt_check(open_pour("7", "7", second), "open a cut pour with a track on the back");
    result = gt_measure("left", "right");
    gt_check((bool)(result.path_status == CP_GEOM_OK
                 && result.path.length == 16 * GT_MM + 2 * 1500000
                 && result.path.link_count == 2U && result.neck_status == CP_GEOM_OK
                 && result.neck.width >= 299998 && result.neck.width <= 300002
                 && result.neck.layer == 3U), "the track on the back is the only way");
    gt_close();
}

static const char link_objects[] =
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

static void test_links(void)
{
    uint32_t count = 0U;
    if (!gt_open(link_objects)) {
        gt_check(false, "open the board with links");
        return;
    }
    const uint32_t number = gt_net("A");
    gt_check((bool)(cp_geom_board_links(&gt.index, number, gt.links, GT_LINKS, &count)
                    == CP_GEOM_OK && count == 3U), "a via and a plated pad are links");
    for (uint32_t i = 0U; i < count; ++i) {
        /* A blind via, and a via with a back drill on the two lower layers. */
        const CpGeomLink *link = &gt.links[i];
        const bool upper = (bool)(link->at.x == 5 * GT_MM || link->at.x == 7 * GT_MM);
        /* The circumference: pi * 0.3 mm, and pi * 1 mm + 2 * 1 mm. */
        gt_check((bool)(link->layers == (upper ? 3U : 15U)
                        && link->width == (upper ? 942478 : 5141593)), "the hole of a link");
    }
    gt_check((bool)(cp_geom_board_links(&gt.index, number, gt.links, 1U, &count) == CP_GEOM_CUT
                    && count == 3U), "a list that is too short for the links");
    gt_check((bool)(cp_geom_board_links(&gt.index, CP_BOARD_NONE, gt.links, GT_LINKS, &count)
                    == CP_GEOM_BAD_INPUT && count == 0U), "the links of no net");
    gt_close();
}

static CpGeomStatus ports_of(const char *uuid, CpGeomPort *ports, uint32_t capacity,
                             uint32_t *count)
{
    return cp_geom_board_ports(&gt.index, gt_object(uuid), &gt.list, ports, capacity, count);
}

static void test_ports(void)
{
    CpGeomPort ports[GT_LAYERS];
    uint32_t count = 0U;
    if (!gt_open(link_objects)) {
        gt_check(false, "open the board with ports");
        return;
    }
    gt_check((bool)(ports_of("slot", ports, GT_LAYERS, &count) == CP_GEOM_OK && count == 4U
                    && ports[3].layer == 3U), "a pad with a hole has a port on each layer");
    gt_check((bool)(ports_of("slot", ports, 2U, &count) == CP_GEOM_FULL),
             "a list that is too short for the ports");
    gt_check((bool)(ports_of("smd", ports, GT_LAYERS, &count) == CP_GEOM_OK && count == 1U
                    && ports[0].at.y == 9 * GT_MM), "a pad on one layer");
    gt_check((bool)(ports_of("empty", ports, GT_LAYERS, &count) == CP_GEOM_BAD_INPUT
                    && count == 0U), "a zone has no port");
    gt_close();
}

static void test_objects_without_copper(void)
{
    const CpBoardRef part = {CP_BOARD_KIND_FOOTPRINT, 0U};
    if (!gt_open(link_objects)) {
        gt_check(false, "open the board with a zone without a fill");
        return;
    }
    cp_geom_shapes_clear(&gt.list);
    gt_check((bool)(cp_geom_board_shapes(&gt.index, gt_object("keepout"), 0U, &gt.list)
                    == CP_GEOM_OK && gt.list.shape_count == 0U && gt.list.unfilled == 0U),
             "a rule area has no copper and no missing fill");
    /* The zone without a fill is on the first and on the last layer. */
    gt_check((bool)(gt_net_meshes("A") == CP_GEOM_OK && gt.meshes[0].unfilled == 1U
                    && gt.meshes[1].unfilled == 0U && gt.meshes[2].unfilled == 0U
                    && gt.meshes[3].unfilled == 1U),
             "each mesh counts its zones without a fill");
    gt_check((bool)(cp_geom_board_shapes(&gt.index, part, 0U, &gt.list) == CP_GEOM_BAD_INPUT
                    && cp_geom_board_shapes(&gt.index, gt_object("smd"), 9U, &gt.list)
                        == CP_GEOM_BAD_INPUT), "a part has no shape, and a board has no layer 9");
    gt_check((bool)(cp_geom_board_mesh(&gt.index, gt_net("A"), 9U, &gt.list, &gt.memory,
                                       &gt.meshes[1]) == CP_GEOM_BAD_INPUT
                    && gt.meshes[1].status == CP_GEOM_BAD_INPUT),
             "a layer that is not on the board");
    gt_close();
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
    if (!gt_open(body)) {
        gt_check(false, "open the board with far objects");
        return;
    }
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        gt_check((bool)(gt_object_mesh(names[i], 0U) == CP_GEOM_OUT_OF_RANGE), names[i]);
    }
    cp_geom_shapes_clear(&gt.list);
    gt_check((bool)(cp_geom_board_shapes(&gt.index, gt_object("rect"), 0U, &gt.list)
                 == CP_GEOM_OUT_OF_RANGE), "the shapes of a far rectangle");
    cp_geom_memory_reset(&gt.memory);
    gt_check((bool)(cp_geom_board_mesh(&gt.index, gt_net("A"), 0U, &gt.list, &gt.memory,
                                       &gt.meshes[0]) == CP_GEOM_OUT_OF_RANGE
                    && gt.meshes[0].status == CP_GEOM_OUT_OF_RANGE),
          "a net with far objects has no result");
    gt_close();
}

/* A mesh of a net that gives a problem uses no memory after that. */
static void test_failed_mesh(void)
{
    static CpGeomMesh mesh;
    const uint32_t net = gt_net("GND");
    const uint32_t shapes = gt.list.shape_capacity;
    cp_geom_memory_reset(&gt.memory);
    for (uint32_t i = 0U; i < 3U; ++i) {
        gt.list.shape_capacity = i == 0U ? 0U : shapes;
        const CpGeomStatus status = cp_geom_board_mesh(
            &gt.index, i == 1U ? gt.index.net_count : net,
            i == 2U ? (CpBoardLayer)gt.index.copper_count : 0U, &gt.list, &gt.memory, &mesh);
        gt_check((bool)(status == (i == 0U ? CP_GEOM_FULL : CP_GEOM_BAD_INPUT)
                        && mesh.status == status), "a mesh with a problem");
        gt_check((bool)(gt.memory.vertices_used == 0U && gt.memory.triangles_used == 0U
                        && !gt.memory.building), "the memory of a mesh with a problem");
    }
    gt.list.shape_capacity = shapes;
}

/* Each list that is too short gives CP_GEOM_FULL. */
static void test_full(void)
{
    static const char *const names[] = {
        "11111111-aaaa-4aaa-8aaa-000000000001", "c0b0a1d0-0000-4000-8000-00000000003d",
        "c0b0a1d0-0000-4000-8000-00000000003c", "c0b0a1d0-0000-4000-8000-000000000033"};
    if (!gt_open_path(fixture_path)) {
        gt_check(false, "open the fixture");
        return;
    }
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        const CpBoardRef ref = gt_object(names[i]);
        cp_geom_shapes_clear(&gt.list);
        gt_check((bool)(cp_geom_board_shapes(&gt.index, ref, 0U, &gt.list) == CP_GEOM_OK
                     && gt.list.shape_count > 0U), names[i]);
        const uint32_t need = gt.list.point_count;
        const uint32_t count = gt.list.shape_count;
        for (uint32_t room = 0U; room < need; ++room) {
            cp_geom_shapes_clear(&gt.list);
            gt.list.point_capacity = room;
            gt_check((bool)(cp_geom_board_shapes(&gt.index, ref, 0U, &gt.list) == CP_GEOM_FULL),
                  "too few points");
        }
        gt.list.point_capacity = GT_VERTICES;
        cp_geom_shapes_clear(&gt.list);
        gt.list.shape_capacity = count - 1U;
        gt_check((bool)(cp_geom_board_shapes(&gt.index, ref, 0U, &gt.list) == CP_GEOM_FULL),
              "too few shapes");
        gt.list.shape_capacity = GT_SHAPES;
    }
    test_failed_mesh();
    gt_close();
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
    if (!gt_open_path(fixture_path)) {
        gt_check(false, "open the fixture");
        return;
    }
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        cp_geom_memory_reset(&gt.memory);
        const CpGeomMesh *mesh = &gt.meshes[0];
        gt_check((bool)(cp_geom_board_mesh(&gt.index, gt_net(cases[i].net), cases[i].layer,
                                           &gt.list, &gt.memory, &gt.meshes[0]) == CP_GEOM_OK
                        && mesh->piece_count == cases[i].pieces && mesh->hole_count == 0U
                        && fabs((double)mesh->area / 1e6 - cases[i].area)
                            <= 1000.0 * cases[i].length), "the copper of a net in the fixture");
    }
    gt_close();
}

int main(int argc, char **argv)
{
    if (argc != 3
        || snprintf(fixture_path, sizeof fixture_path,
                    "%s/kicad-10/current/all-objects.kicad_pcb", argv[1]) <= 0) {
        return 2;
    }
    gt_init(argv[2]);
    test_pad_outlines();
    test_cut_forms();
    test_graphic_outlines();
    test_unused_copper();
    test_unused_hatched();
    test_unused_pairs();
    test_unused_drills();
    test_unused_tertiary();
    test_unused_corners();
    test_unused_one_corner();
    test_unused_slots();
    test_unused_unplated();
    test_pour();
    test_links();
    test_ports();
    test_objects_without_copper();
    test_geom_exits();
    test_geom_contacts();
    test_range();
    test_full();
    test_fixture();
    if (gt.failures != 0) {
        return 1;
    }
    return puts("PASS unit_geom_board") == EOF ? 1 : 0;
}
