#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_testing.h"
#include "../src/measure_work.h"

/* The free places for new copper and for a part, and the check of a complete fix. All limits are
 * compared at the last place that is free and 1 um after it. */

static CpBoardPoint at_mm(double x, double y)
{
    const CpBoardPoint result = {(int32_t)lround(x * MM), (int32_t)lround(y * MM)};
    return result;
}

/* The state of the measurement for the open board, without a fix. R1 is on each board. */
static CpMeasure *open_work(void)
{
    mt_two_pads("R1", "10k", at_mm(10, 10), 0, "SIG", "GND");
    CHECK(mt_open(), "open the board");
    CpMeasure *m = mt_work(mt_obligation(CP_OBL_DECOUPLING_PIN_DISTANCE, "S:R1.1 V:R1.1", -1, MM));
    m->fix.count = 0U;
    return m;
}

/* ---- New copper -------------------------------------------------------------------------- */

enum {
    TRACK = CP_BOARD_KEEPOUT_TRACKS,
    VIA = CP_BOARD_KEEPOUT_VIAS
};

/* Round new copper of 0.6 mm at this place. */
static bool copper_fits(CpMeasure *m, CpBoardPoint at, const char *net, unsigned layers,
                        unsigned keepout)
{
    enum { NEAR = 3 * MM };
    const CpGeomShape shape = {&at, 1U, 300 * UM, false};
    const CpBoardBox box = {{at.x - NEAR, at.y - NEAR}, {at.x + NEAR, at.y + NEAR}};
    const CpMeasureNew copper = {&shape, cp_measure_layer_set(layers), mt_net(net), keepout};
    CHECK(cp_measure_room_read(m, box, CP_BOARD_NONE), "read the room");
    return cp_measure_room_copper(m, &copper);
}

typedef struct {
    double x;
    double y;
    const char *net;
    unsigned layers;
    unsigned keepout;
    bool free;
    const char *what;
} Copper;

/* A track with y = 40, a ground via, a hole without copper, a pad with a hole, and a rule area
 * without tracks. */
static void copper_board(void)
{
    mt_board();
    mt_track("F.Cu", at_mm(10, 40), at_mm(30, 40), 200 * UM, "SIG");
    mt_via("V1", at_mm(40, 40), "GND");
    mt_add("(footprint \"T:H\" (layer \"F.Cu\") (uuid H1) (at 50 40)\n"
           "(property \"Reference\" \"H1\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"\" np_thru_hole circle (at 0 0) (size 2 2) (drill 2) (layers \"*.Cu\")"
           " (uuid H1_1))\n"
           "(pad \"1\" thru_hole circle (at 0 20) (size 2 2) (drill 1.6) (layers \"*.Cu\")"
           " (net \"GND\") (uuid H1_2)))\n");
    mt_add("(zone (net 0) (net_name \"\") (layers \"*.Cu\") (uuid A1) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks not_allowed)\n"
           "(vias allowed) (pads allowed) (copperpour allowed) (footprints allowed))\n"
           "(fill (thermal_gap 0.5) (thermal_bridge_width 0.5))\n"
           "(polygon (pts (xy 60 35) (xy 70 35) (xy 70 45) (xy 60 45))))\n");
}

static void test_copper(void)
{
    static const Copper cases[] = {
        {20, 40.6, "GND", 1U, TRACK, true, "0.2 mm from a track"},
        {20, 40.599, "GND", 1U, TRACK, false, "nearer to a track"},
        {20, 40, "GND", 2U, TRACK, true, "below a track"},
        {20, 40, "SIG", 1U, TRACK, true, "on a track of the net"},
        {40.8, 40, "SIG", 2U, TRACK, true, "0.2 mm from a via"},
        {40.799, 40, "SIG", 2U, TRACK, false, "nearer to a via"},
        {40, 40, "GND", 2U, TRACK, true, "a track to a via of the net"},
        {40.8, 40, "GND", 15U, VIA, true, "two vias with 0.2 mm"},
        {40.799, 40, "GND", 15U, VIA, false, "two vias of one net are too near"},
        {51.5, 40, "GND", 4U, TRACK, true, "0.2 mm from a hole"},
        {51.499, 40, "GND", 4U, TRACK, false, "nearer to a hole"},
        {51.5, 60, "SIG", 1U, TRACK, true, "0.2 mm from a pad"},
        {51.499, 60, "SIG", 1U, TRACK, false, "nearer to a pad"},
        {50, 60, "GND", 15U, VIA, false, "a via in the hole of a pad of the net"},
        {50, 60, "GND", 1U, TRACK, true, "a track to a pad of the net"},
        {0.8, 20, "GND", 1U, TRACK, true, "0.5 mm from the edge"},
        {0.799, 20, "GND", 1U, TRACK, false, "nearer to the edge"},
        {-5, 20, "GND", 1U, TRACK, false, "not on the board"},
        {59.699, 40, "GND", 1U, TRACK, true, "beside the area without tracks"},
        {59.701, 40, "GND", 1U, TRACK, false, "a part of it is in the area"},
        {65, 40, "GND", 1U, TRACK, false, "in the area"},
        {65, 40, "GND", 15U, VIA, true, "the area permits vias"}};
    copper_board();
    CpMeasure *m = open_work();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const Copper *next = &cases[i];
        CHECK(copper_fits(m, at_mm(next->x, next->y), next->net, next->layers, next->keepout)
              == next->free, next->what);
    }
}

/* A round area without vias, with a middle at (50, 40) and a radius of 5 mm. It has four arcs, and
 * another one is a line with only one arc. The line between the points of an arc is no edge. */
static void test_round_area(void)
{
    enum { STEPS = 48 };
    const double turn = 2.0 * acos(-1.0) / (double)STEPS;
    const double part = 5.0 * sqrt(0.5);
    mt_board();
    mt_add("(zone (net 0) (net_name \"\") (layers \"*.Cu\") (uuid A1) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks allowed)\n"
           "(vias not_allowed) (pads allowed) (copperpour allowed) (footprints allowed))\n"
           "(fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts\n");
    mt_add("(arc (start 55 40) (mid %.6f %.6f) (end 50 45))"
           "(arc (start 50 45) (mid %.6f %.6f) (end 45 40))\n", 50 + part, 40 + part, 50 - part,
           40 + part);
    mt_add("(arc (start 45 40) (mid %.6f %.6f) (end 55 40)))))\n", 50.0, 35.0);
    CpMeasure *m = open_work();
    for (int i = 0; i < (int)STEPS; ++i) {
        const double x = cos(turn * i);
        const double y = sin(turn * i);
        CHECK(!copper_fits(m, at_mm(50 + 5.298 * x, 40 + 5.298 * y), "GND", 15U, VIA),
              "a part of the via is in the area");
        CHECK(copper_fits(m, at_mm(50 + 5.31 * x, 40 + 5.31 * y), "GND", 15U, VIA),
              "the via is beside the area");
        CHECK(copper_fits(m, at_mm(50 + 5.298 * x, 40 + 5.298 * y), "GND", 1U, TRACK),
              "the area permits tracks");
    }
}

/* ---- A part --------------------------------------------------------------------------------- */

/* A part with a pad at -2 mm, a hole of 1 mm without copper at 2 mm, and a courtyard to 3 mm on
 * each side. */
static void hole_part(const char *name, CpBoardPoint at)
{
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(fp_rect (start -3 -3) (end 3 3) (stroke (width 0.05) (type solid)) (fill no)\n"
           " (layer \"F.CrtYd\") (uuid %s_yard))\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name, name);
    mt_add("(pad \"1\" smd rect (at -2 0) (size 1 1) (layers \"F.Cu\") (net \"SIG\")"
           " (uuid %s_1))\n"
           "(pad \"\" np_thru_hole circle (at 2 0) (size 1 1) (drill 1) (layers \"*.Cu\")"
           " (uuid %s_2)))\n", name, name);
}

typedef struct {
    double x;
    double y;
    bool free;
    const char *what;
} Place;

/* The part can go to this place. */
static bool part_fits(CpMeasure *m, const char *name, CpBoardPoint to)
{
    char uuid[CP_OBL_UUID_CAP];
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    uint32_t used = 0U;
    mt_uuid(name, strlen(name), uuid);
    CHECK(cp_board_uuid_find(m->index, uuid, &ref) == 1U, "find the part");
    const CpMeasurePut put = {.places = &to, .count = 1U, .part = ref.index};
    m->fix.count = 0U;
    return cp_measure_fix_put(m, &put, &used);
}

static void test_part(void)
{
    static const Place places[] = {
        {50, 60, true, "a free place"},
        {31, 40.799, false, "the pad is too near to a track"},
        {31, 40.8, true, "the pad has 0.2 mm to a track"},
        {15, 40.799, false, "the hole is too near to a track of the same side"},
        {58, 40.799, false, "the hole is too near to a track of an inner layer"},
        {58, 40.8, true, "the hole has 0.2 mm to a track of an inner layer"},
        {50, 2.9, false, "the area is not on the board"},
        {50, 3.1, true, "the area is on the board"},
        {80, 14.1, false, "the area touches a part"},
        {80, 13.9, true, "the area is beside a part"},
        {80, 60, true, "the other part is on the other side"},
        {80, 69, false, "a pin of the part on the other side is below the part"},
        {80, 69.4, true, "beside this pin"},
        {77.5, 62, false, "the hole of the part goes through the other part"},
        {77.5, 61.4, true, "the hole is beside the other part"},
        {42.9, 20, false, "in the area without parts"},
        {43.1, 20, true, "beside the area without parts"},
        {60, 20, true, "the area permits parts"}};
    mt_board();
    hole_part("P1", at_mm(20, 60));
    hole_part("P2", at_mm(80, 20));
    /* The pin of P3 comes out at (80, 66). The hole of P1 is not in the area of P3 if P1 is at
     * (80, 60). */
    mt_add("(footprint \"T:B\" (layer \"B.Cu\") (uuid P3) (at 80 60)\n"
           "(property \"Reference\" \"P3\" (at 0 0) (layer \"B.SilkS\"))\n"
           "(fp_rect (start -1 2) (end 5 7) (stroke (width 0.05) (type solid)) (fill no)\n"
           " (layer \"B.CrtYd\") (uuid P3_yard))\n"
           "(pad \"1\" thru_hole circle (at 0 6) (size 1 1) (drill 0.6) (layers \"*.Cu\")"
           " (net \"SIG\") (uuid P3_1)))\n");
    mt_track("F.Cu", at_mm(10, 40), at_mm(30, 40), 200 * UM, "GND");
    mt_track("In2.Cu", at_mm(55, 40), at_mm(65, 40), 200 * UM, "GND");
    for (int i = 0; i < 2; ++i) {
        mt_add("(zone (net 0) (net_name \"\") (layers \"*.Cu\") (uuid A%d) (hatch edge 0.5)\n"
               "(connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks not_allowed)\n"
               "(vias not_allowed) (pads allowed) (copperpour allowed) (footprints %s))\n"
               "(fill (thermal_gap 0.5) (thermal_bridge_width 0.5))\n"
               "(polygon (pts (xy %d 15) (xy %d 15) (xy %d 25) (xy %d 25))))\n",
               i, i == 0 ? "not_allowed" : "allowed", 30 + 25 * i, 40 + 25 * i, 40 + 25 * i,
               30 + 25 * i);
    }
    CpMeasure *m = open_work();
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        CHECK(part_fits(m, "P1", at_mm(places[i].x, places[i].y)) == places[i].free,
              places[i].what);
    }
}

/* ---- The complete fix -------------------------------------------------------------------- */

typedef struct {
    CpMeasureEditKind kind;
    const char *name; /* Of the net for new copper, or of the object. */
    const char *layer;
    double x;
    double y;
    double end; /* A new track goes to this x. */
    double width;
} Edit;

static void set_edits(CpMeasure *m, const Edit *edits, uint32_t count)
{
    m->fix.count = 0U;
    for (uint32_t i = 0U; i < count && edits[i].kind != 0; ++i) {
        const CpMeasureEdit next = {.kind = edits[i].kind, .at = at_mm(edits[i].x, edits[i].y),
                                    .end = at_mm(edits[i].end, edits[i].y),
                                    .width = (int32_t)lround(edits[i].width * MM),
                                    .drill = 300 * UM};
        CpMeasureEdit *place = &m->fix.edits[i];
        *place = next;
        if (next.kind == CP_MEASURE_EDIT_VIA || next.kind == CP_MEASURE_EDIT_TRACK) {
            (void)snprintf(place->net, sizeof place->net, "%s", edits[i].name);
            (void)snprintf(place->layer, sizeof place->layer, "%s", edits[i].layer);
        } else {
            mt_uuid(edits[i].name, strlen(edits[i].name), place->uuid);
        }
        m->fix.count++;
    }
}

typedef struct {
    Edit edits[3];
    bool good;
    const char *what;
} Fix;

/* The track track1 is at y = 40, track2 at y = 41.2 and track3, 0.1 mm from it, at y = 41.4. V1 is
 * at (40, 40). V2, track4 and the part P2 are locked. */
static void fix_board(void)
{
    mt_board();
    for (int i = 0; i < 4; ++i) {
        static const double y[] = {40, 41.2, 41.4, 50};
        mt_add("(segment (start 10 %.1f) (end 30 %.1f) (width 0.1) (layer \"F.Cu\") (net \"%s\")"
               " (uuid T%d)%s)\n", y[i], y[i], i == 1 ? "GND" : "SIG", i + 1,
               i == 3 ? " (locked yes)" : "");
    }
    mt_via("V1", at_mm(40, 40), "GND");
    mt_add("(via (at 40 50) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (net \"GND\")"
           " (uuid V2) (locked yes))\n");
    hole_part("P1", at_mm(60, 40));
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid P2) (at 60 60) (locked yes)\n"
           "(property \"Reference\" \"P2\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"SIG\")"
           " (uuid P2_1)))\n");
}

static void test_fix_edits(void)
{
#define NEW_VIA(net, x, y) {CP_MEASURE_EDIT_VIA, net, "", x, y, 0, 0.6}
#define NEW_TRACK(net, layer, y) {CP_MEASURE_EDIT_TRACK, net, layer, 10, y, 30, 1.0}
#define WIDE(name, width) {CP_MEASURE_EDIT_WIDTH, name, "", 0, 0, 0, width}
#define MOVED(name, x, y) {CP_MEASURE_EDIT_MOVE, name, "", x, y, 0, 0}
#define NO_EDIT {0, "", "", 0, 0, 0, 0}
    static const Fix fixes[] = {
        {{NEW_VIA("GND", 80, 40), NEW_VIA("SIG", 80.8, 40), NO_EDIT}, true, "two new vias"},
        {{NEW_VIA("GND", 80, 40), NEW_VIA("SIG", 80.799, 40), NO_EDIT}, false, "two near vias"},
        {{NEW_VIA("GND", 80, 40), NEW_VIA("GND", 80.799, 40), NO_EDIT}, false, "of one net"},
        {{NEW_TRACK("GND", "F.Cu", 60), NEW_TRACK("SIG", "F.Cu", 61.2), NO_EDIT}, true,
         "two new tracks"},
        {{NEW_TRACK("GND", "F.Cu", 60), NEW_TRACK("SIG", "F.Cu", 61.199), NO_EDIT}, false,
         "two near tracks"},
        {{NEW_TRACK("GND", "F.Cu", 60), NEW_TRACK("SIG", "B.Cu", 60), NO_EDIT}, true,
         "two layers"},
        {{NEW_TRACK("GND", "F.Cu", 60), NEW_TRACK("GND", "F.Cu", 60.5), NO_EDIT}, true,
         "two tracks of one net"},
        {{NEW_TRACK("GND", "F.Cu", 60), NEW_VIA("SIG", 20, 60.999), NO_EDIT}, false,
         "a track and a via"},
        {{WIDE("T1", 1.9), NO_EDIT, NO_EDIT}, true, "one track gets wide"},
        {{WIDE("T1", 1.902), NO_EDIT, NO_EDIT}, false, "too wide"},
        {{WIDE("T1", 1.9), WIDE("T2", 0.08), WIDE("T3", 0.08)}, true, "narrow tracks stay"},
        {{WIDE("T1", 1.9), WIDE("T2", 0.12), NO_EDIT}, false, "two wide tracks"},
        {{WIDE("T4", 0.5), NO_EDIT, NO_EDIT}, false, "a locked track"},
        {{MOVED("V1", 45, 40), NEW_VIA("SIG", 40, 40), NO_EDIT}, true, "a via that moved away"},
        {{MOVED("V1", 45, 40), NEW_VIA("SIG", 45.799, 40), NO_EDIT}, false, "at its new place"},
        {{MOVED("V2", 45, 50), NO_EDIT, NO_EDIT}, false, "a locked via"},
        {{{CP_MEASURE_EDIT_DELETE, "V1", "", 0, 0, 0, 0}, NEW_VIA("SIG", 40, 40), NO_EDIT}, true,
         "a via that is not there now"},
        {{MOVED("P1", 80, 40), NEW_VIA("GND", 82, 40.999), NO_EDIT}, false,
         "a via beside the hole of a part"},
        {{MOVED("P1", 80, 40), NEW_VIA("GND", 82, 41), NO_EDIT}, true, "0.2 mm from it"},
        {{MOVED("P1", 80, 40), NEW_VIA("GND", 77.001, 40), NO_EDIT}, false, "beside its pad"},
        {{MOVED("P1", 80, 40), NEW_VIA("GND", 77, 40), NO_EDIT}, true, "0.2 mm from the pad"},
        {{MOVED("P2", 80, 40), NO_EDIT, NO_EDIT}, false, "a locked part"},
        {{MOVED("P9", 80, 40), NO_EDIT, NO_EDIT}, false, "a part that is not there"},
        {{NEW_VIA("NONE", 80, 40), NO_EDIT, NO_EDIT}, false, "a net that is not there"},
        {{NEW_TRACK("GND", "F.Mask", 60), NO_EDIT, NO_EDIT}, false, "no copper layer"}};
    fix_board();
    CpMeasure *m = open_work();
    for (size_t i = 0U; i < sizeof fixes / sizeof fixes[0]; ++i) {
        set_edits(m, fixes[i].edits, 3U);
        CHECK(cp_measure_fix_fits(m) == fixes[i].good, fixes[i].what);
    }
}

/* C1 and C2 have pads with only 0.1 mm between them. The text more is a part of C1. */
static void two_parts(const char *more)
{
    mt_board();
    for (int i = 0; i < 2; ++i) {
        mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C%d) (at %.1f 40)\n"
               "(property \"Reference\" \"C%d\" (at 0 0) (layer \"F.SilkS\"))\n%s"
               "(pad \"1\" smd rect (at -0.5 0) (size 0.6 0.6) (layers \"F.Cu\") (net \"SIG\")"
               " (uuid C%d_1))\n"
               "(pad \"2\" smd rect (at 0.5 0) (size 0.6 0.6) (layers \"F.Cu\") (net \"GND\")"
               " (uuid C%d_2)))\n", i + 1, 40.0 + 1.7 * i, i + 1, i == 0 ? more : "", i + 1,
               i + 1);
    }
}

/* Two parts can change their places also with this little space, but no part can go to a new place
 * with so little space. A part with more copper than its pads is compared at each place. */
static void test_exchange(void)
{
    static const struct {
        const char *more;
        bool good;
    } parts[] = {
        {"", true},
        {"(fp_line (start 0 5) (end 1 5) (stroke (width 0.2) (type solid)) (layer \"F.SilkS\")"
         " (uuid C1_l))\n", true},
        {"(fp_line (start 0 5) (end 1 5) (stroke (width 0.2) (type solid)) (layer \"B.Cu\")"
         " (uuid C1_l))\n", false},
        {"(fp_text user \"A\" (at 5 0) (layer \"B.Cu\") (uuid C1_t)\n"
         " (effects (font (size 1 1) (thickness 0.15))))\n", false},
        {"(zone (net \"GND\") (layer \"B.Cu\") (uuid C1_z) (hatch edge 0.5)\n"
         " (connect_pads (clearance 0.2)) (min_thickness 0.2)\n"
         " (fill yes (thermal_gap 0.2) (thermal_bridge_width 0.3))\n"
         " (polygon (pts (xy 50 50) (xy 52 50) (xy 52 52) (xy 50 52))))\n", false}};
    static const Edit edits[2] = {MOVED("C1", 41.7, 40), MOVED("C2", 40, 40)};
    static const Edit other[2] = {MOVED("C1", 43.4, 40), NO_EDIT};
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        two_parts(parts[i].more);
        CpMeasure *more = open_work();
        set_edits(more, edits, 2U);
        CHECK(cp_measure_fix_fits(more) == parts[i].good, parts[i].more);
    }
    two_parts("");
    CpMeasure *m = open_work();
    set_edits(m, other, 2U);
    CHECK(!cp_measure_fix_fits(m), "a new place with 0.1 mm to another part");
    set_edits(m, edits, 1U);
    CHECK(!cp_measure_fix_fits(m), "the place of a part that stays");
}

/* The place of a text of a part after its move is not known, so the part gets no move. */
static void test_part_with_text(void)
{
    static const Edit edits[1] = {MOVED("P1", 40, 40)};
    static const char *const layers[2] = {"F.SilkS", "F.Cu"};
    for (int i = 0; i < 2; ++i) {
        mt_board();
        mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid P1) (at 60 40)\n"
               "(property \"Reference\" \"P1\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(fp_text user \"A\" (at 5 0) (layer \"%s\") (uuid P1_t)\n"
               " (effects (font (size 1 1) (thickness 0.15))))\n"
               "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"SIG\")"
               " (uuid P1_1)))\n", layers[i]);
        CpMeasure *m = open_work();
        set_edits(m, edits, 1U);
        CHECK(cp_measure_fix_fits(m) == (i == 0), layers[i]);
    }
}

/* ---- A rule with two new vias ---------------------------------------------------------------- */

static void small_part(const char *name, CpBoardPoint at, const char *pads)
{
    mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n%s)\n",
           name, (double)at.x / 1e6, (double)at.y / 1e6, name, pads);
}

/* The chip U1 with its vias, and a capacitor C1 with pads of 0.4 mm that are pitch apart. Its vias
 * are 5 mm away, and a trace on each side of it leaves only the places above and below. */
static void narrow_board(double pitch)
{
    const CpBoardBox all = {{1 * MM, 1 * MM}, {99 * MM, 79 * MM}};
    const double half = pitch / 2.0;
    char pads[400];
    mt_board();
    small_part("U1", at_mm(30, 30),
               "(pad \"1\" smd rect (at 1 -0.5) (size 1 0.4) (layers \"F.Cu\") (net \"VDD\")"
               " (uuid U1_1))\n"
               "(pad \"2\" smd rect (at 1 0.5) (size 1 0.4) (layers \"F.Cu\") (net \"GND\")"
               " (uuid U1_2))");
    mt_track("F.Cu", at_mm(31, 29.5), at_mm(30.1, 29.1), 400 * UM, "VDD");
    mt_track("F.Cu", at_mm(31, 30.5), at_mm(30.1, 30.9), 400 * UM, "GND");
    mt_via("vu1", at_mm(30.1, 29.1), "VDD");
    mt_via("vu2", at_mm(30.1, 30.9), "GND");
    mt_plane("GND", "In1.Cu", all, NULL, 0U);
    mt_plane("VDD", "In2.Cu", all, NULL, 0U);
    (void)snprintf(pads, sizeof pads,
                   "(pad \"1\" smd rect (at %.3f 0) (size 0.4 0.4) (layers \"F.Cu\")"
                   " (net \"GND\") (uuid C1_1))\n"
                   "(pad \"2\" smd rect (at %.3f 0) (size 0.4 0.4) (layers \"F.Cu\")"
                   " (net \"VDD\") (uuid C1_2))", -half, half);
    small_part("C1", at_mm(40, 30), pads);
    mt_track("F.Cu", at_mm(39.4 - half, 28), at_mm(39.4 - half, 32), 200 * UM, "SIG");
    mt_track("F.Cu", at_mm(40.6 + half, 28), at_mm(40.6 + half, 32), 200 * UM, "SIG");
    mt_track("F.Cu", at_mm(40 - half, 30), at_mm(40 - half, 35), 150 * UM, "GND");
    mt_track("F.Cu", at_mm(40 + half, 30), at_mm(40 + half, 25), 150 * UM, "VDD");
    mt_via("vc1", at_mm(40 - half, 35), "GND");
    mt_via("vc2", at_mm(40 + half, 25), "VDD");
}

/* The board after the correction has 0.2 mm between all its copper and its edits: the check of the
 * complete fix finds nothing, and the value is the one that the fix gives. */
static void test_two_vias(void)
{
    static const double pitches[] = {0.62, 0.64, 0.7, 0.78, 0.8, 0.9};
    for (size_t i = 0U; i < sizeof pitches / sizeof pitches[0]; ++i) {
        CpBoardPoint to[2] = {{0, 0}, {0, 0}};
        narrow_board(pitches[i]);
        CHECK(mt_open(), "open the board");
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_LOOP_INDUCTANCE,
                                            "S:C1.1 V:U1.1 R:=GND", -1, 3 * MM);
        CHECK(mt_judge(item)->state == CP_OBL_FAIL, "the vias are far away");
        CHECK(mt_fix_move(item, "vc1", &to[0]) && mt_fix_move(item, "vc2", &to[1]), "two moves");
        CHECK(hypot((double)to[0].x - to[1].x, (double)to[0].y - to[1].y) >= 0.8 * MM,
              "0.2 mm between the vias of two nets");
    }
}

void test_measure_room(void)
{
    test_copper();
    test_round_area();
    test_part();
    test_fix_edits();
    test_exchange();
    test_part_with_text();
    test_two_vias();
}
