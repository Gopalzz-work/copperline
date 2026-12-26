#include "measure_all.h"

/* The objects of each feature of the board in measure_all_board.c, and its edge. All of them are
 * in the lower half of the board, below the circuits. */

static void add_part(const char *name, const char *at)
{
    mt_add("(footprint \"T:%s\" (layer \"F.Cu\") (uuid %s) (at %s)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.Fab\") (uuid %s_r))\n"
           "(property \"Value\" \"%s\" (at 0 0) (layer \"F.Fab\") (uuid %s_v))\n",
           name, name, at, name, name, name, name);
}

static void add_unplated(void)
{
    add_part("H1", "40.6 74");
    mt_add("(pad \"\" np_thru_hole circle (at 0 0) (size 3.2 3.2) (drill 3.2)\n"
           " (layers \"*.Cu\" \"*.Mask\") (uuid H1_hole))\n"
           "(fp_circle (center 0 0) (end 2 0) (stroke (width 0.05) (type solid)) (fill no)\n"
           " (layer \"F.CrtYd\") (uuid H1_yard)))\n");
    add_part("H2", "36 60");
    mt_add("(pad \"\" np_thru_hole oval (at 0 0) (size 1.2 3.4) (drill oval 1.2 3.4)\n"
           " (layers \"*.Cu\" \"*.Mask\") (uuid H2_hole))\n"
           "(fp_rect (start -1 -2) (end 1 2) (stroke (width 0.05) (type solid)) (fill no)\n"
           " (layer \"F.CrtYd\") (uuid H2_yard)))\n");
}

/* The teardrops at the first via of the clock. */
static void add_teardrops(void)
{
    static const char *const layers[] = {"F.Cu", "B.Cu"};
    for (int i = 0; i < 2; ++i) {
        const char *shape = i == 0
            ? "(pts (xy 32 9.465) (xy 32.9 9.648) (xy 33.05 9.365) (xy 32.9 9.082) (xy 32 9.265))"
            : "(pts (xy 34 9.265) (xy 33.1 9.082) (xy 32.95 9.365) (xy 33.1 9.648) (xy 34 9.465))";
        mt_add("(zone (net \"CLK\") (layer \"%s\") (uuid drop%d) (name \"$teardrop_padvia$\")\n"
               "(hatch full 0.1) (priority %d) (attr (teardrop (type padvia)))\n"
               "(connect_pads yes (clearance 0)) (min_thickness 0.0254)\n"
               "(fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)\n"
               " (island_removal_mode 1) (island_area_min 10))\n"
               "(polygon %s) (filled_polygon (layer \"%s\") %s))\n", layers[i], i + 1, 30000 + i,
               shape, layers[i], shape);
    }
}

static void add_custom_pads(void)
{
    add_part("X1", "20 60");
    mt_add("(pad \"1\" smd custom (at -3 0) (size 0.6 0.6) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"CUST\") (options (clearance outline) (anchor circle)) (primitives\n"
           " (gr_poly (pts (xy -1 -1) (xy 1 -1) (xy 0.2 1) (xy -1 1)) (width 0) (fill yes)))\n"
           " (uuid X1_1))\n"
           "(pad \"2\" smd custom (at 0 0) (size 0.5 0.5) (layers \"F.Cu\" \"F.Mask\")\n"
           " (options (clearance outline) (anchor rect)) (primitives\n"
           " (gr_circle (center 0 0) (end 0.8 0) (width 0.2) (fill no))\n"
           " (gr_line (start 0 0) (end 0.8 0) (width 0.2))) (uuid X1_2))\n");
    mt_add("(pad \"3\" smd trapezoid (at 3 0) (size 1 1.4) (rect_delta 0 0.4)\n"
           " (layers \"F.Cu\" \"F.Mask\") (net \"TRAP\") (uuid X1_3))\n"
           "(pad \"4\" smd roundrect (at 5 0 30) (size 1 1.6) (layers \"F.Cu\" \"F.Mask\")\n"
           " (roundrect_rratio 0.2) (chamfer_ratio 0.2) (chamfer top_left bottom_right)\n"
           " (net \"CUT\") (uuid X1_4))\n");
    mt_add("(pad \"5\" thru_hole circle (at 1 5) (size 1.8 1.8) (drill 0.9)\n"
           " (layers \"*.Cu\" \"*.Mask\") (remove_unused_layers yes) (keep_end_layers yes)\n"
           " (net \"GND\") (uuid X1_5) (padstack (mode front_inner_back)\n"
           " (layer \"Inner\" (shape circle) (size 1.4 1.4))\n"
           " (layer \"B.Cu\" (shape rect) (size 1.8 1.8))))\n"
           "(fp_rect (start -4.5 -1.5) (end 6.5 6.5) (stroke (width 0.05) (type solid))\n"
           " (fill no) (layer \"F.CrtYd\") (uuid X1_yard)))\n");
}

static void add_blind_vias(void)
{
    mt_add("(via blind (at 57 47) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"In1.Cu\")\n"
           " (net \"BLIND\") (uuid blind))\n"
           "(via buried (at 58.5 50) (size 0.6) (drill 0.3) (layers \"In1.Cu\" \"In2.Cu\")\n"
           " (net \"GND\") (uuid buried))\n"
           "(via micro (at 58.5 53) (size 0.3) (drill 0.1) (layers \"F.Cu\" \"In1.Cu\")\n"
           " (net \"GND\") (uuid micro))\n");
}

static void add_fiducials(void)
{
    for (int i = 0; i < 2; ++i) {
        mt_add("(footprint \"T:FID\" (layer \"F.Cu\") (uuid fid%d) (at %d 70)\n"
               "(property \"Reference\" \"REF**\" (at 0 0) (layer \"F.Fab\") (uuid fid%d_r))\n"
               "(property \"Value\" \"Fiducial\" (at 0 0) (layer \"F.Fab\") (uuid fid%d_v))\n"
               "(attr smd exclude_from_pos_files exclude_from_bom)\n"
               "(pad \"\" smd circle (at 0 0) (size 1 1) (layers \"F.Cu\" \"F.Mask\")\n"
               " (solder_mask_margin 0.5) (clearance 0.5) (uuid fid%d_1)))\n",
               i, 60 + 6 * i, i, i, i);
    }
}

static void add_without_yards(void)
{
    add_part("M1", "8 60");
    mt_add("(fp_rect (start -2 -1) (end 2 1) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"F.SilkS\") (uuid M1_silk))\n"
           "(pad \"1\" smd rect (at -1 0) (size 0.8 0.8) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"M1A\") (uuid M1_1))\n"
           "(pad \"2\" smd rect (at 1 0) (size 0.8 0.8) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"M1B\") (uuid M1_2)))\n");
    add_part("M2", "8 65");
    mt_add("(pad \"1\" smd rect (at 0 0) (size 0.8 0.8) (layers \"F.Cu\" \"F.Mask\")\n"
           " (net \"M2A\") (uuid M2_1)))\n");
    add_part("M3", "8 70");
    mt_add("(fp_line (start -1 0) (end 1 0) (stroke (width 0.2) (type solid))\n"
           " (layer \"F.SilkS\") (uuid M3_silk)))\n");
    add_part("M4", "8 75");
    mt_add(")\n");
}

static void add_rule_areas(void)
{
    mt_add("(zone (net \"\") (layers \"F.Cu\" \"B.Cu\") (uuid keepout) (name \"Antenna\")\n"
           "(hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)\n"
           "(keepout (tracks not_allowed) (vias not_allowed) (pads not_allowed)\n"
           " (copperpour not_allowed) (footprints not_allowed))\n"
           "(fill (thermal_gap 0.5) (thermal_bridge_width 0.5))\n"
           "(polygon (pts (xy 70 55) (xy 76 55) (xy 76 65) (arc (start 76 65) (mid 73 68)"
           " (end 70 65)))))\n");
}

static void add_copper_text(void)
{
    mt_add("(gr_text \"TOP\" (at 66 42) (layer \"F.Cu\") (uuid text1)\n"
           " (effects (font (size 1.5 1.5) (thickness 0.3))))\n"
           "(gr_text \"BOTTOM\" (at 66 46) (layer \"B.Cu\") (uuid text2)\n"
           " (effects (font (size 1.5 1.5) (thickness 0.3)) (justify mirror)))\n");
    add_part("M5", "72 42");
    mt_add("(fp_text user \"A\" (at 0 0) (layer \"F.Cu\") (uuid M5_text)\n"
           " (effects (font (size 1.5 1.5) (thickness 0.3))))\n"
           "(fp_rect (start -1.5 -1.5) (end 1.5 1.5) (stroke (width 0.05) (type solid))\n"
           " (fill no) (layer \"F.CrtYd\") (uuid M5_yard)))\n");
}

static void add_bottom_parts(void)
{
    static const char *const mirror =
        "(effects (font (size 1 1) (thickness 0.15)) (justify mirror))";
    mt_add("(footprint \"T:R9\" (layer \"B.Cu\") (uuid R9) (at 28 55)\n"
           "(property \"Reference\" \"R9\" (at 0 0) (layer \"B.Fab\") (uuid R9_r) %s)\n"
           "(property \"Value\" \"1k\" (at 0 0) (layer \"B.Fab\") (uuid R9_v) %s)\n"
           "(fp_rect (start -1.5 -0.75) (end 1.5 0.75) (stroke (width 0.05) (type solid))\n"
           " (fill no) (layer \"B.CrtYd\") (uuid R9_yard))\n"
           "(pad \"1\" smd rect (at -0.8 0) (size 0.8 0.9) (layers \"B.Cu\" \"B.Mask\")\n"
           " (net \"BOT1\") (uuid R9_1))\n"
           "(pad \"2\" smd rect (at 0.8 0) (size 0.8 0.9) (layers \"B.Cu\" \"B.Mask\")\n"
           " (net \"BOT2\") (uuid R9_2)))\n", mirror, mirror);
}

static void add_large_zone(bool filled)
{
    const char *shape = "(pts (xy 46 57) (xy 54 57) (xy 54 77) (xy 46 77))";
    mt_add("(zone (net \"GND\") (layers \"F.Cu\" \"B.Cu\") (uuid large) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.25)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3)) (polygon %s)\n", shape);
    if (filled) {
        mt_add("(filled_polygon (layer \"F.Cu\") %s)\n(filled_polygon (layer \"B.Cu\") %s)", shape,
               shape);
    }
    mt_add(")\n");
}

/* The corners of the board are round with MA_ARCS. */
static void add_edge(bool round)
{
    static const char *const lines[] = {
        "gr_line (start 1 0) (end 99 0)",
        "gr_arc (start 99 0) (mid 99.707107 0.292893) (end 100 1)",
        "gr_line (start 100 1) (end 100 79)",
        "gr_arc (start 100 79) (mid 99.707107 79.707107) (end 99 80)",
        "gr_line (start 99 80) (end 1 80)",
        "gr_arc (start 1 80) (mid 0.292893 79.707107) (end 0 79)",
        "gr_line (start 0 79) (end 0 1)", "gr_arc (start 0 1) (mid 0.292893 0.292893) (end 1 0)"};
    if (!round) {
        mt_add("(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
               " (layer \"Edge.Cuts\") (uuid edge))\n");
        return;
    }
    for (size_t i = 0U; i < sizeof lines / sizeof lines[0]; ++i) {
        mt_add("(%s (stroke (width 0.1) (type solid)) (layer \"Edge.Cuts\") (uuid edge%zu))\n",
               lines[i], i);
    }
}

static void add_arc(void)
{
    mt_add("(arc (start 25 70) (mid 28 73) (end 31 70) (width 0.2) (layer \"F.Cu\")\n"
           " (net \"ARC\") (uuid arc))\n");
}

static void add_cutout(void)
{
    mt_add("(gr_circle (center 24 76) (end 25 76) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid cutout))\n");
}

/* The objects that have only pads and shapes. */
static void add_shapes(unsigned features)
{
    if ((features & (unsigned)MA_UNPLATED) != 0U) {
        add_unplated();
    }
    if ((features & (unsigned)MA_CUSTOM_PADS) != 0U) {
        add_custom_pads();
    }
    if ((features & (unsigned)MA_NO_NET_PADS) != 0U) {
        add_fiducials();
    }
    if ((features & (unsigned)MA_NO_YARDS) != 0U) {
        add_without_yards();
    }
    if ((features & (unsigned)MA_RULE_AREAS) != 0U) {
        add_rule_areas();
    }
    if ((features & (unsigned)MA_COPPER_TEXT) != 0U) {
        add_copper_text();
    }
    if ((features & (unsigned)MA_BOTTOM_PARTS) != 0U) {
        add_bottom_parts();
    }
    if ((features & (unsigned)MA_CUTOUTS) != 0U) {
        add_cutout();
    }
}

void ma_features(const MaBoard *wanted)
{
    const unsigned features = wanted->features;
    if (!wanted->no_edge) {
        add_edge((bool)((features & (unsigned)MA_ARCS) != 0U));
    }
    add_shapes(features);
    if (wanted->no_copper) {
        return;
    }
    if ((features & (unsigned)MA_ARCS) != 0U) {
        add_arc();
    }
    if ((features & (unsigned)MA_BLIND_VIAS) != 0U) {
        add_blind_vias();
    }
    if ((features & (unsigned)MA_TEARDROPS) != 0U && !wanted->no_zones) {
        add_teardrops();
    }
    if ((features & (unsigned)MA_LARGE_ZONE) != 0U && !wanted->no_zones) {
        add_large_zone((bool)!wanted->no_fill);
    }
}
