#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "measure_all.h"

/* The board with 500 parts for the speed limits.
 *
 * The board has 50 equal cells of 20 mm x 30 mm. Each one has a chip with its capacitors, a
 * crystal, an inductor, and a connector with a protection part and a pair. In1.Cu is a ground
 * plane and In2.Cu is a plane of the supply. Each has the clearance holes of all other vias. */

enum {
    COLUMNS = 10,
    ROWS = MA_CELLS / COLUMNS,
    CELL_X = 20000,
    CELL_Y = 30000,
    VIAS_MAX = 1024,
    CIRCLE = 32
};

typedef struct {
    CpBoardPoint at;
    char net[16];
} Via;

static Via vias[VIAS_MAX];
static size_t via_count = 0U;
static CpBoardPoint origin = {0, 0};
static unsigned cell = 0U;
/* The part that is not at its first place. */
static MaMove moved = {"", 0U, {0, 0}};

/* A point in the cell, in micrometres. */
static CpBoardPoint at(int32_t x, int32_t y)
{
    const CpBoardPoint result = {(origin.x + x) * UM, (origin.y + y) * UM};
    return result;
}

/* The name of a net or a part of this cell. GND and VDD are nets of the board. */
static const char *own(const char *name, char out[16])
{
    if (strcmp(name, "GND") == 0 || strcmp(name, "VDD") == 0) {
        (void)snprintf(out, 16U, "%s", name);
    } else {
        (void)snprintf(out, 16U, "%s%u", name, cell);
    }
    return out;
}

static CpBoardPoint place_of(const char *name, int32_t x, int32_t y)
{
    CpBoardPoint result = at(x, y);
    if (strcmp(name, moved.part) == 0 && cell == moved.cell) {
        result.x += moved.by.x;
        result.y += moved.by.y;
    }
    return result;
}

static void two_pads(const char *name, const char *value, CpBoardPoint place, int angle,
                     const char *one, const char *two)
{
    char names[3][16];
    mt_two_pads(own(name, names[0]), value, place, angle, own(one, names[1]),
                own(two, names[2]));
}

static void track(const char *layer, CpBoardPoint from, CpBoardPoint to, const char *net)
{
    char name[16];
    mt_track(layer, from, to, 200 * UM, own(net, name));
}

static void via(CpBoardPoint place, const char *net)
{
    char name[16];
    if (via_count < (size_t)VIAS_MAX) {
        Via *next = &vias[via_count];
        next->at = place;
        (void)snprintf(next->net, sizeof next->net, "%s", own(net, name));
        via_count++;
        (void)snprintf(name, sizeof name, "v%zu", via_count);
        mt_via(name, place, next->net);
    }
}

/* ---- One cell ------------------------------------------------------------------------- */

typedef struct {
    const char *net;
    int32_t x;
    int32_t y;
} Pin;

static void part(const char *name, CpBoardPoint place, const Pin *pins, unsigned count,
                 CpBoardPoint size)
{
    char id[16];
    char net[16];
    double far[2] = {0.0, 0.0}; /* The corner of the courtyard. */
    own(name, id);
    mt_add("(footprint \"T:P\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(property \"Value\" \"P\" (at 0 0) (layer \"F.Fab\"))\n",
           id, place.x / 1e6, place.y / 1e6, id);
    for (unsigned i = 0U; i < count; ++i) {
        far[0] = fmax(far[0], fabs((double)pins[i].x) + size.x / 2.0 + 250.0);
        far[1] = fmax(far[1], fabs((double)pins[i].y) + size.y / 2.0 + 250.0);
        mt_add("(pad \"%u\" smd rect (at %.6f %.6f) (size %.6f %.6f) (layers \"F.Cu\" \"F.Mask\")"
               " (net \"%s\") (pintype \"%s\") (uuid %s_%u))\n",
               i + 1U, pins[i].x / 1e3, pins[i].y / 1e3, size.x / 1e3, size.y / 1e3,
               own(pins[i].net, net),
               strcmp(pins[i].net, "VDD") == 0 || strcmp(pins[i].net, "GND") == 0
                   ? "power_in" : "passive", id, i + 1U);
    }
    mt_add("(fp_rect (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0.05) (type solid))"
           " (fill no) (layer \"F.CrtYd\") (uuid %s_yard)))\n", -far[0] / 1e3, -far[1] / 1e3,
           far[0] / 1e3, far[1] / 1e3, id);
}

static void chip(void)
{
    static const Pin pins[9] = {
        {"VDD", -2700, -1905}, {"XI", -2700, -635}, {"XO", -2700, 635}, {"GND", -2700, 1905},
        {"DP", 2700, 1905},    {"DN", 2700, 635},   {"SW", 2700, -635}, {"VDD", 2700, -1905},
        {"VBUS", 500, 1905}};
    static const Pin plug[4] = {{"VBUS", -1500, 0}, {"DP", -250, 0}, {"DN", 250, 0},
                                {"GND", 1500, 0}};
    static const Pin coil[2] = {{"SW", 2000, 0}, {"OUT", -2000, 0}};
    const CpBoardPoint chip_pad = {1500, 600};
    const CpBoardPoint plug_pad = {300, 1000};
    const CpBoardPoint coil_pad = {1500, 2000};
    part("U", place_of("U", 10000, 10000), pins, 9U, chip_pad);
    part("J", place_of("J", 16250, 24000), plug, 4U, plug_pad);
    part("L", place_of("L", 10000, 17000), coil, 2U, coil_pad);
}

static void small_parts(void)
{
    two_pads("C1", "100n", place_of("C1", 7300, 6495), 0, "VDD", "GND");
    two_pads("C2", "100n", place_of("C2", 13500, 6495), 0, "VDD", "GND");
    two_pads("C3", "10u", place_of("C3", 10000, 3500), 0, "VDD", "GND");
    two_pads("Y", "25M", place_of("Y", 3500, 10000), 90, "XO", "XI");
    two_pads("C4", "10p", place_of("C4", 3500, 13500), 90, "GND", "XO");
    two_pads("R", "10k", place_of("R", 5000, 21000), 0, "OUT", "FB");
    two_pads("D", "TVS", place_of("D", 11500, 24000), 0, "GND", "VBUS");
}

static void supply(void)
{
    track("F.Cu", at(6500, 6495), at(6500, 8095), "VDD");
    track("F.Cu", at(6500, 8095), at(7300, 8095), "VDD");
    track("F.Cu", at(6500, 8095), at(5000, 8095), "VDD");
    via(at(5000, 8095), "VDD");
    track("F.Cu", at(12700, 6495), at(12700, 8095), "VDD");
    track("F.Cu", at(12700, 8095), at(14800, 8095), "VDD");
    via(at(14800, 8095), "VDD");
    track("F.Cu", at(9200, 3500), at(7800, 3500), "VDD");
    via(at(7800, 3500), "VDD");
    track("F.Cu", at(8100, 6495), at(9200, 6495), "GND");
    via(at(9200, 6495), "GND");
    track("F.Cu", at(14300, 6495), at(15400, 6495), "GND");
    via(at(15400, 6495), "GND");
    track("F.Cu", at(10800, 3500), at(12200, 3500), "GND");
    via(at(12200, 3500), "GND");
    track("F.Cu", at(7300, 11905), at(9000, 11905), "GND");
    via(at(9000, 11905), "GND");
    track("F.Cu", at(3500, 14300), at(3500, 15600), "GND");
    via(at(3500, 15600), "GND");
    track("F.Cu", at(17750, 24000), at(17750, 25500), "GND");
    via(at(17750, 25500), "GND");
    track("F.Cu", at(10700, 24000), at(9600, 24000), "GND");
    via(at(9600, 24000), "GND");
}

static void signals(void)
{
    track("F.Cu", at(3500, 9200), at(5500, 9365), "XI");
    track("F.Cu", at(5500, 9365), at(7300, 9365), "XI");
    track("F.Cu", at(3500, 10800), at(5500, 10635), "XO");
    track("F.Cu", at(5500, 10635), at(7300, 10635), "XO");
    track("F.Cu", at(3500, 10800), at(3500, 12700), "XO");
    track("F.Cu", at(12700, 11905), at(16000, 11905), "DP");
    track("F.Cu", at(16000, 11905), at(16000, 24000), "DP");
    track("F.Cu", at(12700, 10635), at(16500, 10635), "DN");
    track("F.Cu", at(16500, 10635), at(16500, 24000), "DN");
    track("F.Cu", at(12700, 9365), at(14400, 9365), "SW");
    via(at(14400, 9365), "SW");
    track("B.Cu", at(14400, 9365), at(14400, 17000), "SW");
    via(at(14400, 17000), "SW");
    track("F.Cu", at(14400, 17000), at(12000, 17000), "SW");
    track("F.Cu", at(8000, 17000), at(4200, 17000), "OUT");
    track("F.Cu", at(4200, 17000), at(4200, 21000), "OUT");
    track("F.Cu", at(12300, 24000), at(14750, 24000), "VBUS");
    via(at(13200, 24000), "VBUS");
    track("B.Cu", at(13200, 24000), at(13200, 13000), "VBUS");
    via(at(13200, 13000), "VBUS");
    track("F.Cu", at(13200, 13000), at(10500, 13000), "VBUS");
    track("F.Cu", at(10500, 13000), at(10500, 11905), "VBUS");
}

/* ---- Planes --------------------------------------------------------------------------- */

static int compare_vias(const void *left, const void *right)
{
    const Via *one = left;
    const Via *two = right;
    if (one->at.y != two->at.y) {
        return one->at.y < two->at.y ? -1 : 1;
    }
    return (one->at.x > two->at.x) - (one->at.x < two->at.x);
}

/* Points of a clearance hole around a via, from its left or right side. */
static void half_circle(CpBoardPoint middle, bool back)
{
    static const double shape[CIRCLE / 2 + 1][2] = {
        {-1.0, 0.0},          {-0.980785, -0.195090}, {-0.923880, -0.382683},
        {-0.831470, -0.555570}, {-0.707107, -0.707107}, {-0.555570, -0.831470},
        {-0.382683, -0.923880}, {-0.195090, -0.980785}, {0.0, -1.0},
        {0.195090, -0.980785}, {0.382683, -0.923880}, {0.555570, -0.831470},
        {0.707107, -0.707107}, {0.831470, -0.555570}, {0.923880, -0.382683},
        {0.980785, -0.195090}, {1.0, 0.0}};
    const double sign = back ? 1.0 : -1.0;
    for (size_t i = 0U; i < sizeof shape / sizeof shape[0]; ++i) {
        mt_add("(xy %.6f %.6f)", middle.x / 1e6 - sign * 0.56 * shape[i][0],
               middle.y / 1e6 + sign * 0.56 * shape[i][1]);
    }
    mt_add("\n");
}

/* KiCad writes a zone with holes as one line around the copper. It goes to each hole and back
 * on the same way. Here, one row of holes after the other. */
static void plane(const char *layer, const char *net)
{
    const double x[2] = {0.5, COLUMNS * CELL_X / 1e3 - 0.5};
    const double y[2] = {0.5, ROWS * CELL_Y / 1e3 - 0.5};
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid zone%s)\n(hatch edge 0.5)"
           " (connect_pads yes (clearance 0.25)) (min_thickness 0.2) (fill yes)\n"
           "(polygon (pts (xy %f %f) (xy %f %f) (xy %f %f) (xy %f %f)))\n"
           "(filled_polygon (layer \"%s\") (pts\n",
           net, layer, net, x[0], y[0], x[1], y[0], x[1], y[1], x[0], y[1], layer);
    mt_add("(xy %f %f)(xy %f %f)(xy %f %f)(xy %f %f)\n", x[1], y[0], x[1], y[1], x[0], y[1],
           x[0], y[1]);
    for (size_t i = via_count; i > 0U;) {
        size_t first = i;
        while (first > 0U && vias[first - 1U].at.y == vias[i - 1U].at.y) {
            first--;
        }
        mt_add("(xy %f %f)", x[0], vias[first].at.y / 1e6);
        for (size_t k = first; k < i; ++k) {
            if (strcmp(vias[k].net, net) != 0) {
                half_circle(vias[k].at, false);
            }
        }
        for (size_t k = i; k > first; --k) {
            if (strcmp(vias[k - 1U].net, net) != 0) {
                half_circle(vias[k - 1U].at, true);
            }
        }
        mt_add("(xy %f %f)\n", x[0], vias[first].at.y / 1e6);
        i = first;
    }
    mt_add("(xy %f %f))))\n", x[0], y[0]);
}

void ma_cells(const MaMove *move)
{
    moved = *move;
    via_count = 0U;
    mt_again_without_edge();
    mt_add("(gr_rect (start 0 0) (end %d %d) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n", COLUMNS * CELL_X / 1000,
           ROWS * CELL_Y / 1000);
    mt_add("(zone (net \"\") (layers \"F.Cu\") (uuid area) (name \"Low\")\n"
           "(hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)\n"
           "(keepout (tracks allowed) (vias allowed) (pads allowed) (copperpour allowed)"
           " (footprints not_allowed))\n"
           "(fill (thermal_gap 0.5) (thermal_bridge_width 0.5))\n"
           "(polygon (pts (xy 1 26) (xy 5 26) (xy 5 29) (xy 1 29))))\n");
    for (cell = 0U; cell < (unsigned)MA_CELLS; ++cell) {
        origin.x = (int32_t)(cell % (unsigned)COLUMNS) * CELL_X;
        origin.y = (int32_t)(cell / (unsigned)COLUMNS) * CELL_Y;
        chip();
        small_parts();
        supply();
        signals();
    }
    qsort(vias, via_count, sizeof vias[0], compare_vias);
    plane("In1.Cu", "GND");
    plane("In2.Cu", "VDD");
}
